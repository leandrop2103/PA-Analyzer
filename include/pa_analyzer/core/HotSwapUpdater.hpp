#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace pa::core {

struct HotSwapReleaseInfo {
    bool valid{false};
    bool isNewer{false};
    std::string tagName;
    std::string htmlUrl;
    std::string assetName;
    std::string assetUrl;
    std::string expectedSha256; ///< Lowercase hex (empty if GitHub release has no digest)
    std::string releaseNotes;
    std::string errorMessage;
    bool isInstallerFallback{false}; ///< True if only a Setup.exe was found instead of a direct EXE
};

struct HotSwapResult {
    bool ok{false};
    bool rolledBack{false};
    std::string stagedPath;
    std::string errorMessage;
};

using HotSwapProgressCallback = std::function<void(std::uint64_t receivedBytes, std::uint64_t totalBytes)>;

/// Pure C++20 Win32 Hot-Swap Self-Updater (zero Qt dependency).
///
/// Uses Windows NTFS same-volume atomic rename semantics:
///   1. Downloads new binary directly to `<currentExe>.new`
///   2. Verifies PE "MZ" header and SHA-256 digest (via Windows BCrypt)
///   3. Renames running `<currentExe>` -> `<currentExe>.old`
///   4. Renames `<currentExe>.new` -> `<currentExe>`
///   5. Spawns new `<currentExe> --hotswap-updated [args]`
///   6. Monitors startup briefly; if the new process exits immediately with error,
///      automatically rolls `<currentExe>.old` back to `<currentExe>`.
class HotSwapUpdater {
public:
    /// Returns the absolute path of the currently executing binary.
    [[nodiscard]] static std::wstring currentExecutablePath();

    /// Silently deletes leftover `<exe>.old` and `<exe>.new` files from a previous hot-swap.
    static void cleanupStaleFiles(const std::wstring& exePath = currentExecutablePath()) noexcept;

    /// Computes lowercase hex SHA-256 of a file using Windows BCrypt (zero external deps).
    [[nodiscard]] static std::string computeFileSha256(const std::wstring& filePath);

    /// Checks whether a file exists and begins with a valid Windows PE "MZ" signature.
    [[nodiscard]] static bool isValidPeExecutable(const std::wstring& filePath) noexcept;

    /// Queries GitHub Releases API (`releases/latest`) and picks the matching asset for this edition.
    /// Set `preferNative = true` for `PAAnalyzer_Native.exe`, or `false` for Qt 6 `PAAnalyzer.exe`.
    [[nodiscard]] static HotSwapReleaseInfo checkLatestRelease(bool preferNative);

    /// Streams `assetUrl` into `<exePath>.new`, computes SHA-256, and validates PE signature.
    [[nodiscard]] static HotSwapResult downloadAndStage(const std::string& assetUrl,
                                                        const std::string& expectedSha256,
                                                        const std::wstring& targetExePath,
                                                        HotSwapProgressCallback onProgress = nullptr);

    /// Atomically swaps `targetExePath` with `stagedNewPath`, spawns the new executable with
    /// `extraArgs`, and verifies it survives `healthCheckMs`. Automatically rolls back on failure.
    [[nodiscard]] static HotSwapResult applySwapAndRestart(const std::wstring& targetExePath,
                                                           const std::wstring& stagedNewPath,
                                                           const std::wstring& extraArgs = L"--hotswap-updated",
                                                           unsigned long healthCheckMs = 900);
};

} // namespace pa::core
