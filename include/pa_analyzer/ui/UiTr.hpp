#pragma once

#include "pa_analyzer/core/I18n.hpp"

#include <QString>
#include <string_view>

namespace pa::ui {

/// Translates a UTF-8 canonical UI string into the currently active application language (`en-US`, `es`, `pt-BR`).
[[nodiscard]] inline QString trUi(std::string_view sourcePtUtf8) {
    const std::string_view v = core::i18n::trView(sourcePtUtf8);
    return QString::fromUtf8(v.data(), static_cast<qsizetype>(v.size()));
}

} // namespace pa::ui
