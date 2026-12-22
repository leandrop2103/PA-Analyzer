#include "pa_analyzer/core/HotSwapUpdater.hpp"

#include <unistd.h>

namespace pa::core {

std::wstring HotSwapUpdater::currentExecutablePath() {
    char buf[4096]{};
    const ssize_t len = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (len <= 0) return {};
    std::string s(buf, static_cast<std::size_t>(len));
    return std::wstring(s.begin(), s.end());
}

void HotSwapUpdater::cleanupStaleFiles(const std::wstring&) noexcept {}

std::string HotSwapUpdater::computeFileSha256(const std::wstring&) { return {}; }

bool HotSwapUpdater::isValidPeExecutable(const std::wstring&) noexcept { return false; }

HotSwapReleaseInfo HotSwapUpdater::checkLatestRelease(bool) {
    HotSwapReleaseInfo info;
    info.valid = false;
    info.errorMessage = "No Linux/Debian, atualize via pacote .deb (Releases do GitHub).";
    return info;
}

HotSwapResult HotSwapUpdater::downloadAndStage(const std::string&, const std::string&, const std::wstring&, HotSwapProgressCallback) {
    HotSwapResult res;
    res.errorMessage = "Atualizacao Hot-Swap PE exclusiva do Windows; use o pacote .deb no Linux.";
    return res;
}

HotSwapResult HotSwapUpdater::applySwapAndRestart(const std::wstring&, const std::wstring&, const std::wstring&, unsigned long) {
    HotSwapResult res;
    res.errorMessage = "Hot-Swap automatico nao aplicavel no Linux.";
    return res;
}

} // namespace pa::core
