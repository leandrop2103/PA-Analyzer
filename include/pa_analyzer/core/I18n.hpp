#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace pa::core::i18n {

/// User language preference persisted in configuration.
/// Defaults to `SystemAuto`, which automatically selects `EnUS`, `Es`, or `PtBR`
/// based on the operating system UI locale (defaulting to American English `EnUS` for other locales).
enum class LanguagePref : int {
    SystemAuto = 0,
    EnUS       = 1, ///< American English (en-US)
    Es         = 2, ///< Spanish (es)
    PtBR       = 3  ///< Brazilian Portuguese (pt-BR)
};

enum class ActiveLanguage : int {
    EnUS = 0,
    Es   = 1,
    PtBR = 2
};

/// Detects the operating system UI language (`en-US`, `es`, or `pt-BR`).
/// Honors optional `PA_FORCE_LANG` environment variable (`en`, `es`, `pt`) for automated testing.
[[nodiscard]] ActiveLanguage detectSystemLanguage() noexcept;

/// Resolves a `LanguagePref` to a concrete `ActiveLanguage`.
[[nodiscard]] ActiveLanguage resolveLanguage(LanguagePref pref) noexcept;

/// Sets an optional session-level CLI override (`--lang=en|es|pt`), taking precedence over saved config.
void setCliLanguageOverride(std::string_view langTag) noexcept;
[[nodiscard]] bool hasCliLanguageOverride() noexcept;

/// Sets the global active language preference (thread-safe atomic).
void setLanguagePreference(LanguagePref pref) noexcept;

[[nodiscard]] LanguagePref languagePreference() noexcept;
[[nodiscard]] ActiveLanguage activeLanguage() noexcept;

/// Returns `"en-US"`, `"es"`, or `"pt-BR"`.
[[nodiscard]] std::string_view activeLanguageTag() noexcept;

/// Translates a UTF-8 UI/status string from the canonical source key into the active language.
/// Zero-overhead `O(1)` lookup; returns `sourcePtUtf8` directly when `PtBR` is active or if key is universal.
[[nodiscard]] std::string_view trView(std::string_view sourcePtUtf8) noexcept;
[[nodiscard]] std::string trStr(std::string_view sourcePtUtf8);

/// Diagnostics for automated unit tests.
[[nodiscard]] std::size_t translationEntryCount() noexcept;
[[nodiscard]] bool validateDictionaryIntegrity() noexcept;

} // namespace pa::core::i18n
