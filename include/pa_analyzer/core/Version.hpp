#pragma once

#include <charconv>
#include <string>
#include <string_view>
#include <tuple>

namespace pa::core {

inline constexpr int kVersionMajor = 1;
inline constexpr int kVersionMinor = 0;
inline constexpr int kVersionPatch = 3;

inline constexpr const char* kAppVersion = "1.0.3";
inline constexpr const char* kAppName = "PA Analyzer Pro";
inline constexpr const char* kAppAuthor = "Leandro Pinheiro (@leandrop2103)";
inline constexpr const char* kAppLicense = "MIT License";
inline constexpr const char* kGithubOwner = "leandrop2103";
inline constexpr const char* kGithubRepo = "PA-Analyzer";
inline constexpr const char* kGithubRepoUrl = "https://github.com/leandrop2103/PA-Analyzer";
inline constexpr const char* kGithubReleasesUrl = "https://github.com/leandrop2103/PA-Analyzer/releases";
inline constexpr const char* kGithubLatestApiUrl = "https://api.github.com/repos/leandrop2103/PA-Analyzer/releases/latest";

struct SemanticVersion {
    int major{0};
    int minor{0};
    int patch{0};

    constexpr auto operator<=>(const SemanticVersion&) const noexcept = default;
};

/// Custom PA Analyzer versioning rule:
///   Increments patch +1 from x.y.1 up to x.y.9;
///   After x.y.9, rolls over to x.(y+1).1 (and after x.9.9 rolls to (x+1).0.1).
[[nodiscard]] constexpr SemanticVersion bumpCustomVersion(SemanticVersion v) noexcept {
    if (v.patch < 9) {
        return {v.major, v.minor, v.patch + 1};
    }
    if (v.minor < 9) {
        return {v.major, v.minor + 1, 1};
    }
    return {v.major + 1, 0, 1};
}

/// Parses "v1.0.2" or "1.0.2" into SemanticVersion. Returns {0,0,0} on invalid input.
[[nodiscard]] inline SemanticVersion parseVersionTag(std::string_view tag) noexcept {
    while (!tag.empty() && (tag.front() == 'v' || tag.front() == 'V' || tag.front() == ' ')) {
        tag.remove_prefix(1);
    }
    SemanticVersion out{};
    auto parsePart = [&](int& dst) -> bool {
        if (tag.empty()) return false;
        const auto dot = tag.find_first_not_of("0123456789");
        const std::string_view num = (dot == std::string_view::npos) ? tag : tag.substr(0, dot);
        if (num.empty()) return false;
        const auto res = std::from_chars(num.data(), num.data() + num.size(), dst);
        if (res.ec != std::errc{}) return false;
        if (dot != std::string_view::npos && tag[dot] == '.') {
            tag.remove_prefix(dot + 1);
        } else {
            tag = {};
        }
        return true;
    };

    if (!parsePart(out.major)) return {};
    if (!parsePart(out.minor)) return {};
    parsePart(out.patch);
    return out;
}

[[nodiscard]] inline bool isRemoteVersionNewer(std::string_view remoteTag,
                                               std::string_view localTag = kAppVersion) noexcept {
    const SemanticVersion rem = parseVersionTag(remoteTag);
    const SemanticVersion loc = parseVersionTag(localTag);
    return rem > loc;
}

[[nodiscard]] inline std::string formatVersion(SemanticVersion v) {
    return std::to_string(v.major) + "." + std::to_string(v.minor) + "." + std::to_string(v.patch);
}

} // namespace pa::core
