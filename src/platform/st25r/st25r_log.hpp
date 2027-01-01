/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "logger.h"

#include <fmt/format.h>
#include <utility>

namespace platform::st25r::st25r_log {

template <typename... Args>
void info(fmt::format_string<Args...> fmt_str, Args&&... args) {
    logger::Logger::info(fmt_str, std::forward<Args>(args)...);
}

template <typename... Args>
void warn(fmt::format_string<Args...> fmt_str, Args&&... args) {
    logger::Logger::warn(fmt_str, std::forward<Args>(args)...);
}

template <typename... Args>
void error(fmt::format_string<Args...> fmt_str, Args&&... args) {
    logger::Logger::error(fmt_str, std::forward<Args>(args)...);
}

template <typename... Args>
void debug(fmt::format_string<Args...> fmt_str, Args&&... args) {
    logger::Logger::debug(fmt_str, std::forward<Args>(args)...);
}

}  // namespace platform::st25r::st25r_log
