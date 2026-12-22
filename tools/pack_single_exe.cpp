// PA Analyzer Pro — Build-Time Single-File Qt 6 Bundler
// Usage: pack_single_exe.exe <stub.exe> <portable_qt_dir> <output_single.exe>
// Embeds PAAnalyzer.exe (as PAAnalyzer_QtCore.exe), all Qt 6 runtime DLLs, MSVC CRT DLLs,
// and Qt plugins into a single self-contained PE32+ executable compressed with LZMS.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <compressapi.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#pragma comment(lib, "cabinet.lib")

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

std::string toLowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string s(static_cast<std::size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), n, nullptr, nullptr);
    return s;
}

std::vector<unsigned char> readFileBytes(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary | std::ios::ate);
    if (!f) throw std::runtime_error("Failed to open: " + p.string());
    const auto sz = static_cast<std::size_t>(f.tellg());
    std::vector<unsigned char> buf(sz);
    f.seekg(0);
    if (sz > 0 && !f.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(sz))) {
        throw std::runtime_error("Failed to read: " + p.string());
    }
    return buf;
}

void fnv1aUpdate(std::uint64_t& h, const void* data, std::size_t len) noexcept {
    const auto* p = static_cast<const unsigned char*>(data);
    for (std::size_t i = 0; i < len; ++i) {
        h ^= static_cast<std::uint64_t>(p[i]);
        h *= 1099511628211ULL;
    }
}

bool shouldSkipFile(const std::string& relLower) {
    // Pure QWidget/QPainter desktop app does not use QtQuick3D HLSL Shader Model 6 compiler or Mesa software GL
    if (relLower == "opengl32sw.dll"
        || relLower == "dxcompiler.dll"
        || relLower == "dxil.dll"
        || relLower == "d3dcompiler_47.dll"
        || relLower == "vc_redist.x64.exe") {
        return true;
    }
    if (relLower.ends_with(".old") || relLower.ends_with(".new") || relLower.ends_with(".pdb")) {
        return true;
    }
    return false;
}

} // namespace

int wmain(int argc, wchar_t* argv[]) {
    if (argc < 4) {
        std::cerr << "Usage: pack_single_exe <stub.exe> <portable_qt_dir> <output_single.exe>\n";
        return 1;
    }

    try {
        const std::filesystem::path stubPath = argv[1];
        const std::filesystem::path srcDir = argv[2];
        const std::filesystem::path outPath = argv[3];

        const auto stubBytes = readFileBytes(stubPath);
        if (stubBytes.size() < 4096 || stubBytes[0] != 'M' || stubBytes[1] != 'Z') {
            std::cerr << "Invalid stub PE executable.\n";
            return 2;
        }

        struct Entry {
            std::filesystem::path fullPath;
            std::string archiveRelUtf8;
        };
        std::vector<Entry> entries;

        for (const auto& de : std::filesystem::recursive_directory_iterator(srcDir)) {
            if (!de.is_regular_file()) continue;
            const auto rel = std::filesystem::relative(de.path(), srcDir);
            std::string relUtf8 = wideToUtf8(rel.wstring());
            std::replace(relUtf8.begin(), relUtf8.end(), '/', '\\');
            const std::string relLower = toLowerAscii(relUtf8);
            if (shouldSkipFile(relLower)) continue;

            if (relLower == "paanalyzer.exe") {
                relUtf8 = "PAAnalyzer_QtCore.exe";
            }
            entries.push_back({de.path(), std::move(relUtf8)});
        }

        std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
            return a.archiveRelUtf8 < b.archiveRelUtf8;
        });

        if (entries.empty()) {
            std::cerr << "No runtime files found in: " << srcDir.string() << "\n";
            return 3;
        }

        COMPRESSOR_HANDLE hComp = nullptr;
        if (!CreateCompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &hComp)) {
            std::cerr << "CreateCompressor(LZMS) failed.\n";
            return 4;
        }

        const std::filesystem::path tmpOut = outPath.wstring() + L".packing";
        std::ofstream out(tmpOut, std::ios::binary | std::ios::trunc);
        if (!out) {
            CloseCompressor(hComp);
            std::cerr << "Failed to open output for writing: " << tmpOut.string() << "\n";
            return 5;
        }

        out.write(reinterpret_cast<const char*>(stubBytes.data()), static_cast<std::streamsize>(stubBytes.size()));
        const auto payloadOffset = static_cast<std::uint64_t>(stubBytes.size());
        const auto fileCount = static_cast<std::uint32_t>(entries.size());
        out.write(reinterpret_cast<const char*>(&fileCount), sizeof(fileCount));

        std::uint64_t bundleHash = 14695981039346656037ULL;
        std::uint64_t totalRaw = 0;
        std::uint64_t totalComp = 0;
        std::vector<unsigned char> compBuf;

        for (const auto& e : entries) {
            const auto raw = readFileBytes(e.fullPath);
            totalRaw += raw.size();
            fnv1aUpdate(bundleHash, e.archiveRelUtf8.data(), e.archiveRelUtf8.size());
            fnv1aUpdate(bundleHash, raw.data(), raw.size());

            SIZE_T needed = 0;
            ResetCompressor(hComp);
            Compress(hComp, raw.data(), raw.size(), nullptr, 0, &needed);
            compBuf.resize(needed > 0 ? needed : 64);

            SIZE_T compActual = 0;
            ResetCompressor(hComp);
            if (!raw.empty()) {
                if (!Compress(hComp, raw.data(), raw.size(), compBuf.data(), compBuf.size(), &compActual)) {
                    CloseCompressor(hComp);
                    std::cerr << "LZMS compression failed for: " << e.archiveRelUtf8 << "\n";
                    return 6;
                }
            }
            totalComp += compActual;

            const auto pathLen = static_cast<std::uint16_t>(e.archiveRelUtf8.size());
            const auto rawSz = static_cast<std::uint64_t>(raw.size());
            const auto compSz = static_cast<std::uint64_t>(compActual);

            out.write(reinterpret_cast<const char*>(&pathLen), sizeof(pathLen));
            out.write(e.archiveRelUtf8.data(), pathLen);
            out.write(reinterpret_cast<const char*>(&rawSz), sizeof(rawSz));
            out.write(reinterpret_cast<const char*>(&compSz), sizeof(compSz));
            if (compSz > 0) {
                out.write(reinterpret_cast<const char*>(compBuf.data()), static_cast<std::streamsize>(compSz));
            }
        }

        CloseCompressor(hComp);

        BundleFooter footer{};
        footer.payloadOffset = payloadOffset;
        footer.bundleHash = bundleHash;
        footer.fileCount = fileCount;
        footer.reserved = 0;
        std::memcpy(footer.magic, "PAQT6SFX", 8);
        out.write(reinterpret_cast<const char*>(&footer), sizeof(footer));
        out.flush();
        out.close();

        std::error_code ec;
        std::filesystem::remove(outPath, ec);
        std::filesystem::rename(tmpOut, outPath, ec);
        if (ec) {
            std::filesystem::copy_file(tmpOut, outPath, std::filesystem::copy_options::overwrite_existing, ec);
            std::filesystem::remove(tmpOut, ec);
        }

        const double mbRaw = static_cast<double>(totalRaw) / (1024.0 * 1024.0);
        const double mbOut = static_cast<double>(std::filesystem::file_size(outPath)) / (1024.0 * 1024.0);
        std::cout << "[pack_single_exe] Embedded " << fileCount << " Qt6/CRT files ("
                  << std::fixed << std::setprecision(2) << mbRaw << " MB -> "
                  << mbOut << " MB single-file EXE)\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "[pack_single_exe] Error: " << ex.what() << "\n";
        return 10;
    }
}
