#include "pa_analyzer/core/HotSwapUpdater.hpp"
#include "pa_analyzer/core/Version.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <vector>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")

namespace pa::core {

namespace {

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (n <= 1) return {};
    std::wstring w(static_cast<std::size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    return w;
}

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string s(static_cast<std::size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), n, nullptr, nullptr);
    return s;
}

std::string toLowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::string bytesToHex(const unsigned char* data, std::size_t len) {
    std::ostringstream oss;
    oss << std::hex << std::setfill('0');
    for (std::size_t i = 0; i < len; ++i) {
        oss << std::setw(2) << static_cast<unsigned>(data[i]);
    }
    return oss.str();
}

// Lightweight JSON string extractor (handles simple escaped quotes/backslashes)
std::string extractJsonString(const std::string& json, const std::string& key, std::size_t startPos = 0) {
    const std::string needle = "\"" + key + "\"";
    const auto kPos = json.find(needle, startPos);
    if (kPos == std::string::npos) return {};
    const auto colon = json.find(':', kPos + needle.size());
    if (colon == std::string::npos) return {};
    auto pos = json.find_first_not_of(" \t\r\n", colon + 1);
    if (pos == std::string::npos || json[pos] != '"') return {};
    ++pos;

    std::string out;
    while (pos < json.size()) {
        const char ch = json[pos++];
        if (ch == '\\' && pos < json.size()) {
            const char esc = json[pos++];
            if (esc == 'n') out.push_back('\n');
            else if (esc == 'r') out.push_back('\r');
            else if (esc == 't') out.push_back('\t');
            else out.push_back(esc);
        } else if (ch == '"') {
            break;
        } else {
            out.push_back(ch);
        }
    }
    return out;
}

struct ParsedUrl {
    bool valid{false};
    bool secure{true};
    INTERNET_PORT port{INTERNET_DEFAULT_HTTPS_PORT};
    std::wstring host;
    std::wstring path;
};

ParsedUrl crackUrl(const std::string& urlUtf8) {
    ParsedUrl out;
    const std::wstring url = utf8ToWide(urlUtf8);
    if (url.empty()) return out;

    URL_COMPONENTS comps{};
    comps.dwStructSize = sizeof(comps);
    wchar_t hostBuf[256]{};
    wchar_t pathBuf[2048]{};
    comps.lpszHostName = hostBuf;
    comps.dwHostNameLength = 256;
    comps.lpszUrlPath = pathBuf;
    comps.dwUrlPathLength = 2048;

    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &comps)) {
        return out;
    }
    out.valid = true;
    out.secure = (comps.nScheme == INTERNET_SCHEME_HTTPS);
    out.port = comps.nPort;
    out.host = std::wstring(comps.lpszHostName, comps.dwHostNameLength);
    out.path = std::wstring(comps.lpszUrlPath, comps.dwUrlPathLength);
    return out;
}

bool httpGetToCallback(const std::string& urlUtf8,
                       std::function<bool(const void* data, DWORD size)> onChunk,
                       std::uint64_t& outContentLength,
                       std::string& outError) {
    outContentLength = 0;
    const ParsedUrl pu = crackUrl(urlUtf8);
    if (!pu.valid) {
        outError = "URL inválida.";
        return false;
    }

    const std::wstring ua = L"PA-Analyzer/" + utf8ToWide(kAppVersion);
    HINTERNET hSession = WinHttpOpen(ua.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        outError = "Falha ao inicializar WinHTTP.";
        return false;
    }
    WinHttpSetTimeouts(hSession, 5000, 10000, 15000, 30000);
    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    HINTERNET hConnect = WinHttpConnect(hSession, pu.host.c_str(), pu.port, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        outError = "Falha ao conectar ao servidor GitHub.";
        return false;
    }

    const DWORD flags = pu.secure ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hReq = WinHttpOpenRequest(hConnect, L"GET", pu.path.c_str(), nullptr,
                                        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hReq) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        outError = "Falha ao criar requisição HTTPS.";
        return false;
    }

    const wchar_t* headers = L"Accept: application/vnd.github+json, application/octet-stream, */*\r\n";
    if (!WinHttpSendRequest(hReq, headers, static_cast<DWORD>(-1L),
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
        || !WinHttpReceiveResponse(hReq, nullptr)) {
        WinHttpCloseHandle(hReq);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        outError = "Sem conexão com o GitHub (erro de rede/TLS).";
        return false;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
    if (statusCode < 200 || statusCode >= 300) {
        WinHttpCloseHandle(hReq);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        outError = "GitHub retornou HTTP " + std::to_string(statusCode) + ".";
        return false;
    }

    wchar_t lenBuf[64]{};
    DWORD lenBufSize = sizeof(lenBuf);
    if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_CONTENT_LENGTH,
                            WINHTTP_HEADER_NAME_BY_INDEX, lenBuf, &lenBufSize, WINHTTP_NO_HEADER_INDEX)) {
        outContentLength = _wcstoui64(lenBuf, nullptr, 10);
    }

    std::vector<unsigned char> buf(32768);
    bool ok = true;
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(hReq, &avail)) {
            ok = false;
            outError = "Erro durante leitura da resposta HTTPS.";
            break;
        }
        if (avail == 0) {
            break;
        }
        const DWORD toRead = std::min<DWORD>(avail, static_cast<DWORD>(buf.size()));
        DWORD read = 0;
        if (!WinHttpReadData(hReq, buf.data(), toRead, &read)) {
            ok = false;
            outError = "Erro ao baixar dados da atualização.";
            break;
        }
        if (read == 0) break;
        if (!onChunk(buf.data(), read)) {
            ok = false;
            if (outError.empty()) outError = "Falha ao gravar arquivo de atualização.";
            break;
        }
    }

    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok;
}

std::string stripSha256Prefix(std::string digest) {
    digest = toLowerAscii(std::move(digest));
    constexpr const char* kPrefix = "sha256:";
    if (digest.rfind(kPrefix, 0) == 0) {
        digest.erase(0, 7);
    }
    return digest;
}

} // namespace

std::wstring HotSwapUpdater::currentExecutablePath() {
    wchar_t hostEnv[2048]{};
    const DWORD envLen = GetEnvironmentVariableW(L"PA_HOST_EXE_PATH", hostEnv, 2048);
    if (envLen > 0 && envLen < 2048) {
        const DWORD attr = GetFileAttributesW(hostEnv);
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0) {
            return std::wstring(hostEnv, envLen);
        }
    }

    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        const DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) return {};
        if (len < buf.size() - 1) {
            buf.resize(len);
            return buf;
        }
        buf.resize(buf.size() * 2);
    }
}

void HotSwapUpdater::cleanupStaleFiles(const std::wstring& exePath) noexcept {
    if (exePath.empty()) return;
    for (const wchar_t* suffix : {L".old", L".new"}) {
        const std::wstring p = exePath + suffix;
        if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) {
            SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL);
            DeleteFileW(p.c_str());
        }
    }
}

std::string HotSwapUpdater::computeFileSha256(const std::wstring& filePath) {
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
        return {};
    }

    DWORD hashLen = 0, cbData = 0;
    if (BCryptGetProperty(hAlg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hashLen),
                          sizeof(hashLen), &cbData, 0) != 0 || hashLen != 32) {
        BCryptCloseAlgorithmProvider(hAlg, 0);
        return {};
    }

    if (BCryptCreateHash(hAlg, &hHash, nullptr, 0, nullptr, 0, 0) != 0) {
        BCryptCloseAlgorithmProvider(hAlg, 0);
        return {};
    }

    HANDLE hFile = CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        BCryptDestroyHash(hHash);
        BCryptCloseAlgorithmProvider(hAlg, 0);
        return {};
    }

    std::vector<unsigned char> buf(65536);
    DWORD bytesRead = 0;
    while (ReadFile(hFile, buf.data(), static_cast<DWORD>(buf.size()), &bytesRead, nullptr) && bytesRead > 0) {
        BCryptHashData(hHash, buf.data(), bytesRead, 0);
    }
    CloseHandle(hFile);

    std::array<unsigned char, 32> digest{};
    const NTSTATUS status = BCryptFinishHash(hHash, digest.data(), static_cast<ULONG>(digest.size()), 0);
    BCryptDestroyHash(hHash);
    BCryptCloseAlgorithmProvider(hAlg, 0);
    if (status != 0) return {};
    return bytesToHex(digest.data(), digest.size());
}

bool HotSwapUpdater::isValidPeExecutable(const std::wstring& filePath) noexcept {
    HANDLE hFile = CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(hFile, &size) || size.QuadPart < 4096) {
        CloseHandle(hFile);
        return false;
    }

    IMAGE_DOS_HEADER dos{};
    DWORD read = 0;
    if (!ReadFile(hFile, &dos, sizeof(dos), &read, nullptr) || read != sizeof(dos)
        || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < 0
        || static_cast<LONGLONG>(dos.e_lfanew) + static_cast<LONGLONG>(sizeof(IMAGE_NT_HEADERS64)) > size.QuadPart) {
        CloseHandle(hFile);
        return false;
    }

    LARGE_INTEGER peOffset{};
    peOffset.QuadPart = dos.e_lfanew;
    if (!SetFilePointerEx(hFile, peOffset, nullptr, FILE_BEGIN)) {
        CloseHandle(hFile);
        return false;
    }

    DWORD peSig = 0;
    IMAGE_FILE_HEADER fileHdr{};
    const bool okSig = ReadFile(hFile, &peSig, sizeof(peSig), &read, nullptr) && read == sizeof(peSig) && peSig == IMAGE_NT_SIGNATURE;
    const bool okHdr = ReadFile(hFile, &fileHdr, sizeof(fileHdr), &read, nullptr) && read == sizeof(fileHdr);
    CloseHandle(hFile);
    return okSig && okHdr && fileHdr.Machine == IMAGE_FILE_MACHINE_AMD64;
}

HotSwapReleaseInfo HotSwapUpdater::checkLatestRelease(bool preferNative) {
    HotSwapReleaseInfo info;
    std::string body;
    std::uint64_t contentLen = 0;
    std::string err;

    const bool ok = httpGetToCallback(
        kGithubLatestApiUrl,
        [&](const void* data, DWORD size) {
            if (body.size() + size > 512 * 1024) return false;
            body.append(static_cast<const char*>(data), size);
            return true;
        },
        contentLen, err);

    if (!ok) {
        info.errorMessage = err;
        return info;
    }

    info.tagName = extractJsonString(body, "tag_name");
    info.htmlUrl = extractJsonString(body, "html_url");
    info.releaseNotes = extractJsonString(body, "body");
    if (info.tagName.empty()) {
        info.errorMessage = "Nenhuma release publicada no repositório GitHub.";
        return info;
    }

    info.valid = true;
    info.isNewer = isRemoteVersionNewer(info.tagName, kAppVersion);

    // Scan "assets" array in JSON for matching direct executable (preferred for Hot-Swap)
    struct AssetCand {
        std::string name;
        std::string url;
        std::string sha256;
    };
    std::vector<AssetCand> assets;
    const auto assetsPos = body.find("\"assets\"");
    if (assetsPos != std::string::npos) {
        std::size_t scan = assetsPos;
        while (scan < body.size()) {
            const auto namePos = body.find("\"name\"", scan);
            if (namePos == std::string::npos) break;
            const auto urlPos = body.find("\"browser_download_url\"", namePos);
            if (urlPos == std::string::npos) break;

            AssetCand a;
            a.name = extractJsonString(body, "name", namePos);
            a.url = extractJsonString(body, "browser_download_url", urlPos);
            // GitHub REST API v2024+ includes "digest": "sha256:..." on release assets
            const auto nextName = body.find("\"name\"", urlPos + 10);
            const auto digestPos = body.find("\"digest\"", namePos);
            if (digestPos != std::string::npos && (nextName == std::string::npos || digestPos < nextName)) {
                a.sha256 = stripSha256Prefix(extractJsonString(body, "digest", digestPos));
            }
            if (!a.name.empty() && !a.url.empty()) {
                assets.push_back(std::move(a));
            }
            scan = urlPos + 20;
        }
    }

    auto selectByPredicate = [&](auto pred, bool isFallback) -> bool {
        for (const auto& a : assets) {
            if (pred(toLowerAscii(a.name))) {
                info.assetName = a.name;
                info.assetUrl = a.url;
                info.expectedSha256 = a.sha256;
                info.isInstallerFallback = isFallback;
                return true;
            }
        }
        return false;
    };

    if (preferNative) {
        // Native single-file edition strictly prefers PAAnalyzer_Native.exe
        if (!selectByPredicate([](const std::string& n) { return n == "paanalyzer_native.exe"; }, false)) {
            selectByPredicate([](const std::string& n) {
                return n.find("native") != std::string::npos && n.ends_with(".exe");
            }, false);
        }
    } else {
        // Qt 6 edition prefers direct PAAnalyzer.exe for instant Hot-Swap; falls back to Setup.exe
        if (!selectByPredicate([](const std::string& n) { return n == "paanalyzer.exe"; }, false)) {
            if (!selectByPredicate([](const std::string& n) {
                    return n.find("setup") == std::string::npos
                        && n.find("native") == std::string::npos
                        && n.ends_with(".exe");
                }, false)) {
                selectByPredicate([](const std::string& n) {
                    return n.find("setup") != std::string::npos && n.ends_with(".exe");
                }, true);
            }
        }
    }

    return info;
}

HotSwapResult HotSwapUpdater::downloadAndStage(const std::string& assetUrl,
                                               const std::string& expectedSha256,
                                               const std::wstring& targetExePath,
                                               HotSwapProgressCallback onProgress) {
    HotSwapResult res;
    if (assetUrl.empty() || targetExePath.empty()) {
        res.errorMessage = "URL ou caminho de destino inválido para hot-swap.";
        return res;
    }

    const std::wstring stagedPath = targetExePath + L".new";
    DeleteFileW(stagedPath.c_str());

    HANDLE hFile = CreateFileW(stagedPath.c_str(), GENERIC_WRITE, 0, nullptr,
                               CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        res.errorMessage = "Sem permissão de escrita na pasta do aplicativo para gravar o arquivo .new.";
        return res;
    }

    std::uint64_t received = 0;
    std::uint64_t total = 0;
    std::string err;

    const bool ok = httpGetToCallback(
        assetUrl,
        [&](const void* data, DWORD size) {
            DWORD written = 0;
            if (!WriteFile(hFile, data, size, &written, nullptr) || written != size) {
                return false;
            }
            received += size;
            if (onProgress) onProgress(received, total);
            return true;
        },
        total, err);

    FlushFileBuffers(hFile);
    CloseHandle(hFile);

    if (!ok) {
        DeleteFileW(stagedPath.c_str());
        res.errorMessage = err;
        return res;
    }

    if (!isValidPeExecutable(stagedPath)) {
        DeleteFileW(stagedPath.c_str());
        res.errorMessage = "O arquivo baixado não é um executável Windows válido (cabeçalho PE ausente).";
        return res;
    }

    if (!expectedSha256.empty()) {
        const std::string actualSha = computeFileSha256(stagedPath);
        if (actualSha.empty() || toLowerAscii(actualSha) != toLowerAscii(expectedSha256)) {
            DeleteFileW(stagedPath.c_str());
            res.errorMessage = "Falha na verificação de integridade SHA-256! Arquivo descartado por segurança.";
            return res;
        }
    }

    res.ok = true;
    res.stagedPath = wideToUtf8(stagedPath);
    return res;
}

HotSwapResult HotSwapUpdater::applySwapAndRestart(const std::wstring& targetExePath,
                                                  const std::wstring& stagedNewPath,
                                                  const std::wstring& extraArgs,
                                                  unsigned long healthCheckMs) {
    HotSwapResult res;
    if (!isValidPeExecutable(stagedNewPath)) {
        res.errorMessage = "Executável staged (.new) inválido.";
        return res;
    }

    const std::wstring oldPath = targetExePath + L".old";
    DeleteFileW(oldPath.c_str());

    // Step 1: Rename currently running EXE -> .old (allowed on Windows NTFS!)
    if (!MoveFileExW(targetExePath.c_str(), oldPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        res.errorMessage = "Falha ao renomear executável atual para .old (erro Win32 "
                         + std::to_string(GetLastError()) + ").";
        return res;
    }

    // Step 2: Atomically place new EXE at original path
    if (!MoveFileExW(stagedNewPath.c_str(), targetExePath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        MoveFileExW(oldPath.c_str(), targetExePath.c_str(), MOVEFILE_REPLACE_EXISTING);
        res.rolledBack = true;
        res.errorMessage = "Falha ao mover nova versão para o destino; rollback concluído.";
        return res;
    }

    // Step 3: Spawn the newly swapped executable with restart/session flag
    std::wstring cmdLine = L"\"" + targetExePath + L"\"";
    if (!extraArgs.empty()) {
        cmdLine += L" " + extraArgs;
    }

    const auto slashPos = targetExePath.find_last_of(L"\\/");
    const std::wstring workDir = (slashPos != std::wstring::npos) ? targetExePath.substr(0, slashPos) : L"";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};

    // Break away from any parent single-file launcher Job Object so the newly updated process
    // survives cleanly when the old instance exits; fall back to normal flags if not in a Job.
    BOOL launched = CreateProcessW(
        targetExePath.c_str(),
        cmdLine.data(),
        nullptr, nullptr, FALSE,
        CREATE_BREAKAWAY_FROM_JOB, nullptr,
        workDir.empty() ? nullptr : workDir.c_str(),
        &si, &pi);
    if (!launched) {
        launched = CreateProcessW(
            targetExePath.c_str(),
            cmdLine.data(),
            nullptr, nullptr, FALSE,
            0, nullptr,
            workDir.empty() ? nullptr : workDir.c_str(),
            &si, &pi);
    }

    if (!launched) {
        // Immediate rollback so the original executable stays intact
        MoveFileExW(targetExePath.c_str(), stagedNewPath.c_str(), MOVEFILE_REPLACE_EXISTING);
        MoveFileExW(oldPath.c_str(), targetExePath.c_str(), MOVEFILE_REPLACE_EXISTING);
        res.rolledBack = true;
        res.errorMessage = "Não foi possível iniciar a nova versão (erro Win32 "
                         + std::to_string(GetLastError()) + "). Rollback automático realizado.";
        return res;
    }

    // Step 4: Brief health-check to confirm the new binary didn't crash on startup
    if (healthCheckMs > 0) {
        const DWORD waitRes = WaitForSingleObject(pi.hProcess, healthCheckMs);
        if (waitRes == WAIT_OBJECT_0) {
            DWORD exitCode = 1;
            GetExitCodeProcess(pi.hProcess, &exitCode);
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);

            if (exitCode != 0) {
                MoveFileExW(targetExePath.c_str(), stagedNewPath.c_str(), MOVEFILE_REPLACE_EXISTING);
                MoveFileExW(oldPath.c_str(), targetExePath.c_str(), MOVEFILE_REPLACE_EXISTING);
                res.rolledBack = true;
                res.errorMessage = "A nova versão encerrou com erro (código "
                                 + std::to_string(exitCode) + "). Rollback automático realizado.";
                return res;
            }
            // Exited cleanly with code 0 (e.g., short-lived test binary)
            res.ok = true;
            return res;
        }
    }

    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    res.ok = true;
    return res;
}

} // namespace pa::core
