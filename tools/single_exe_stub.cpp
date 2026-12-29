// PA Analyzer Pro — Self-Contained Single-File Qt 6 Launcher Stub (Zero External DLLs)
// Compiled with /MT + Cabinet.lib (Windows built-in LZMS decompression).
// Automatically extracts embedded Qt 6 + MSVC runtime DLLs to %LOCALAPPDATA%\PAAnalyzer\rt-<hash>
// and launches PAAnalyzer_QtCore.exe with full Hot-Swap host-path awareness.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <compressapi.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

#pragma comment(lib, "cabinet.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "shell32.lib")

namespace {

#pragma pack(push, 1)
struct BundleFooter {
    std::uint64_t payloadOffset;
    std::uint64_t bundleHash;
    std::uint32_t fileCount;
    std::uint32_t reserved;
    char magic[8]; // "PAQT6SFX"
};
#pragma pack(pop)

static_assert(sizeof(BundleFooter) == 32, "BundleFooter must be 32 bytes");

std::wstring getSelfExePath() {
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

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (n <= 1) return {};
    std::wstring w(static_cast<std::size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    return w;
}

std::wstring hexHash64(std::uint64_t h) {
    std::wostringstream oss;
    oss << std::hex << std::setfill(L'0') << std::setw(16) << h;
    return oss.str();
}

bool readExact(HANDLE hFile, void* dst, std::size_t totalBytes) {
    auto* out = static_cast<unsigned char*>(dst);
    std::size_t remaining = totalBytes;
    while (remaining > 0) {
        const DWORD chunk = static_cast<DWORD>(remaining > (1u << 24) ? (1u << 24) : remaining);
        DWORD got = 0;
        if (!ReadFile(hFile, out, chunk, &got, nullptr) || got == 0) {
            return false;
        }
        out += got;
        remaining -= got;
    }
    return true;
}

bool writeAllBytes(const std::filesystem::path& path, const void* data, std::size_t size) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    HANDLE hOut = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hOut == INVALID_HANDLE_VALUE) {
        return false;
    }
    const auto* src = static_cast<const unsigned char*>(data);
    std::size_t rem = size;
    bool ok = true;
    while (rem > 0) {
        const DWORD chunk = static_cast<DWORD>(rem > (1u << 24) ? (1u << 24) : rem);
        DWORD written = 0;
        if (!WriteFile(hOut, src, chunk, &written, nullptr) || written != chunk) {
            ok = false;
            break;
        }
        src += written;
        rem -= written;
    }
    CloseHandle(hOut);
    return ok;
}

std::filesystem::path getCacheBaseDir() {
    wchar_t envBuf[2048]{};
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", envBuf, 2048);
    if (n > 0 && n < 2048) {
        return std::filesystem::path(envBuf) / L"PAAnalyzer";
    }
    wchar_t tmpBuf[MAX_PATH + 1]{};
    GetTempPathW(MAX_PATH, tmpBuf);
    return std::filesystem::path(tmpBuf) / L"PAAnalyzer";
}

bool isCacheHealthy(const std::filesystem::path& dir) {
    std::error_code ec;
    return std::filesystem::exists(dir / L".ready", ec)
        && std::filesystem::exists(dir / L"PAAnalyzer_QtCore.exe", ec)
        && std::filesystem::exists(dir / L"Qt6Core.dll", ec)
        && std::filesystem::exists(dir / L"Qt6Gui.dll", ec)
        && std::filesystem::exists(dir / L"Qt6Widgets.dll", ec)
        && std::filesystem::exists(dir / L"platforms" / L"qwindows.dll", ec);
}

void pruneOldRuntimeDirs(const std::filesystem::path& baseDir, const std::wstring& keepName) noexcept {
    std::error_code ec;
    if (!std::filesystem::exists(baseDir, ec)) return;
    for (const auto& entry : std::filesystem::directory_iterator(baseDir, ec)) {
        if (!entry.is_directory(ec)) continue;
        const std::wstring name = entry.path().filename().wstring();
        if (name.rfind(L"rt-", 0) == 0 && name != keepName) {
            std::filesystem::remove_all(entry.path(), ec);
        }
    }
}

bool extractPayloadIfNeeded(HANDLE hSelf,
                            const BundleFooter& footer,
                            const std::filesystem::path& baseDir,
                            const std::filesystem::path& cacheDir,
                            std::wstring& outErr) {
    const std::wstring mutexName = L"Local\\PAAnalyzer_SFX_" + hexHash64(footer.bundleHash);
    HANDLE hMutex = CreateMutexW(nullptr, FALSE, mutexName.c_str());
    if (hMutex) {
        WaitForSingleObject(hMutex, 30000);
    }

    struct MutexGuard {
        HANDLE h{nullptr};
        ~MutexGuard() {
            if (h) {
                ReleaseMutex(h);
                CloseHandle(h);
            }
        }
    } guard{hMutex};

    if (isCacheHealthy(cacheDir)) {
        return true;
    }

    std::error_code ec;
    std::filesystem::remove_all(cacheDir / L".ready", ec);
    std::filesystem::create_directories(cacheDir, ec);

    LARGE_INTEGER seekPos{};
    seekPos.QuadPart = static_cast<LONGLONG>(footer.payloadOffset);
    if (!SetFilePointerEx(hSelf, seekPos, nullptr, FILE_BEGIN)) {
        outErr = L"Falha ao posicionar leitura do pacote embutido.";
        return false;
    }

    std::uint32_t count = 0;
    if (!readExact(hSelf, &count, sizeof(count)) || count != footer.fileCount || count == 0 || count > 512) {
        outErr = L"Cabeçalho do pacote Qt6 embutido inválido.";
        return false;
    }

    DECOMPRESSOR_HANDLE hDecomp = nullptr;
    if (!CreateDecompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &hDecomp)) {
        outErr = L"Falha ao inicializar descompressor LZMS do Windows.";
        return false;
    }

    std::vector<unsigned char> compBuf;
    std::vector<unsigned char> rawBuf;
    bool ok = true;

    for (std::uint32_t i = 0; i < count; ++i) {
        std::uint16_t pathLen = 0;
        if (!readExact(hSelf, &pathLen, sizeof(pathLen)) || pathLen == 0 || pathLen > 1024) {
            outErr = L"Nome de arquivo corrompido no pacote embutido.";
            ok = false;
            break;
        }
        std::string relUtf8(pathLen, '\0');
        if (!readExact(hSelf, relUtf8.data(), pathLen)) {
            outErr = L"Falha ao ler caminho relativo no pacote.";
            ok = false;
            break;
        }
        std::uint64_t rawSize = 0;
        std::uint64_t compSize = 0;
        if (!readExact(hSelf, &rawSize, sizeof(rawSize))
            || !readExact(hSelf, &compSize, sizeof(compSize))
            || compSize > (256ULL * 1024 * 1024)
            || rawSize > (512ULL * 1024 * 1024)) {
            outErr = L"Tamanho de entrada inválido no pacote embutido.";
            ok = false;
            break;
        }

        const std::wstring relWide = utf8ToWide(relUtf8);
        if (relWide.empty() || relWide.find(L"..") != std::wstring::npos) {
            outErr = L"Caminho inseguro detectado no pacote.";
            ok = false;
            break;
        }

        compBuf.resize(static_cast<std::size_t>(compSize));
        if (compSize > 0 && !readExact(hSelf, compBuf.data(), compBuf.size())) {
            outErr = L"Arquivo truncado durante extração das DLLs Qt6.";
            ok = false;
            break;
        }

        rawBuf.resize(static_cast<std::size_t>(rawSize));
        if (rawSize > 0) {
            SIZE_T decompActual = 0;
            ResetDecompressor(hDecomp);
            if (!Decompress(hDecomp, compBuf.data(), compBuf.size(),
                            rawBuf.data(), rawBuf.size(), &decompActual)
                || decompActual != rawBuf.size()) {
                outErr = L"Falha na descompressão LZMS de: " + relWide;
                ok = false;
                break;
            }
        }

        const std::filesystem::path targetPath = cacheDir / relWide;
        if (!writeAllBytes(targetPath, rawBuf.data(), rawBuf.size())) {
            // If file already exists and is locked by another running instance, keep existing if non-empty
            if (!std::filesystem::exists(targetPath, ec) || std::filesystem::file_size(targetPath, ec) != rawSize) {
                outErr = L"Sem permissão para gravar runtime Qt6 em: " + targetPath.wstring();
                ok = false;
                break;
            }
        }
    }

    CloseDecompressor(hDecomp);
    if (!ok) {
        return false;
    }

    const char readyTag[] = "OK";
    writeAllBytes(cacheDir / L".ready", readyTag, 2);
    pruneOldRuntimeDirs(baseDir, cacheDir.filename().wstring());
    return true;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR lpCmdLine, int) {
    const std::wstring selfPath = getSelfExePath();
    if (selfPath.empty()) {
        MessageBoxW(nullptr, L"Não foi possível localizar o caminho do executável.", L"PA Analyzer Pro", MB_ICONERROR);
        return 1;
    }

    // Clean up any leftover .old / .new binaries from a previous hot-swap
    DeleteFileW((selfPath + L".old").c_str());
    DeleteFileW((selfPath + L".new").c_str());

    HANDLE hSelf = CreateFileW(selfPath.c_str(), GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hSelf == INVALID_HANDLE_VALUE) {
        MessageBoxW(nullptr, L"Não foi possível abrir o executável para leitura do pacote Qt6.", L"PA Analyzer Pro", MB_ICONERROR);
        return 1;
    }

    LARGE_INTEGER totalSize{};
    BundleFooter footer{};
    bool validFooter = false;
    if (GetFileSizeEx(hSelf, &totalSize) && totalSize.QuadPart > static_cast<LONGLONG>(sizeof(BundleFooter) + 4096)) {
        LARGE_INTEGER footerPos{};
        footerPos.QuadPart = totalSize.QuadPart - static_cast<LONGLONG>(sizeof(BundleFooter));
        if (SetFilePointerEx(hSelf, footerPos, nullptr, FILE_BEGIN)
            && readExact(hSelf, &footer, sizeof(footer))
            && std::memcmp(footer.magic, "PAQT6SFX", 8) == 0
            && footer.payloadOffset < static_cast<std::uint64_t>(footerPos.QuadPart)) {
            validFooter = true;
        }
    }

    if (!validFooter) {
        CloseHandle(hSelf);
        MessageBoxW(nullptr, L"Pacote Qt6 embutido não encontrado ou corrompido neste executável.", L"PA Analyzer Pro", MB_ICONERROR);
        return 2;
    }

    const std::filesystem::path baseDir = getCacheBaseDir();
    const std::wstring folderName = L"rt-" + hexHash64(footer.bundleHash);
    const std::filesystem::path cacheDir = baseDir / folderName;

    std::wstring err;
    const bool extracted = extractPayloadIfNeeded(hSelf, footer, baseDir, cacheDir, err);
    CloseHandle(hSelf); // Release handle before launching child so Hot-Swap rename works unrestricted

    if (!extracted) {
        MessageBoxW(nullptr, err.c_str(), L"PA Analyzer Pro — Falha ao preparar Runtime Qt6", MB_ICONERROR);
        return 3;
    }

    const std::wstring cacheStr = cacheDir.wstring();
    const std::wstring platformsStr = (cacheDir / L"platforms").wstring();
    const std::wstring coreExeStr = (cacheDir / L"PAAnalyzer_QtCore.exe").wstring();

    // Isolate Qt 6 DLLs and plugins completely from any conflicting Qt installations in system PATH
    SetDllDirectoryW(cacheStr.c_str());
    SetEnvironmentVariableW(L"PA_HOST_EXE_PATH", selfPath.c_str());
    SetEnvironmentVariableW(L"QT_QPA_PLATFORM_PLUGIN_PATH", platformsStr.c_str());
    SetEnvironmentVariableW(L"QT_PLUGIN_PATH", cacheStr.c_str());

    std::wstring oldPath(32768, L'\0');
    const DWORD pathLen = GetEnvironmentVariableW(L"PATH", oldPath.data(), static_cast<DWORD>(oldPath.size()));
    oldPath.resize(pathLen);
    const std::wstring newPath = cacheStr + L";" + oldPath;
    SetEnvironmentVariableW(L"PATH", newPath.c_str());

    std::wstring cmdLine = L"\"" + coreExeStr + L"\"";
    if (lpCmdLine && lpCmdLine[0] != L'\0') {
        cmdLine += L" ";
        cmdLine += lpCmdLine;
    }

    // Use a Job Object so terminating PAAnalyzer.exe cleanly terminates PAAnalyzer_QtCore.exe,
    // while allowing CREATE_BREAKAWAY_FROM_JOB during Hot-Swap self-restart!
    HANDLE hJob = CreateJobObjectW(nullptr, nullptr);
    if (hJob) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
        jeli.BasicLimitInformation.LimitFlags =
            JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_BREAKAWAY_OK;
        SetInformationJobObject(hJob, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
    }

    const auto slashPos = selfPath.find_last_of(L"\\/");
    const std::wstring workDir = (slashPos != std::wstring::npos) ? selfPath.substr(0, slashPos) : cacheStr;

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};

    if (!CreateProcessW(coreExeStr.c_str(), cmdLine.data(),
                        nullptr, nullptr, FALSE,
                        CREATE_SUSPENDED, nullptr,
                        workDir.c_str(), &si, &pi)) {
        if (hJob) CloseHandle(hJob);
        const std::wstring msg = L"Falha ao iniciar núcleo Qt6 (erro Win32 " + std::to_wstring(GetLastError()) + L").";
        MessageBoxW(nullptr, msg.c_str(), L"PA Analyzer Pro", MB_ICONERROR);
        return 4;
    }

    if (hJob) {
        AssignProcessToJobObject(hJob, pi.hProcess);
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 0;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hProcess);
    if (hJob) CloseHandle(hJob);
    return static_cast<int>(exitCode);
}
