/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <cstdint>

namespace platform {

// APPLaunch pauses its own lock screen while an external app owns the panel.
// This keeps the same idle timeout (dark_time) and Tab-hold lock inside the app.
void start_device_lock();
void stop_device_lock();

// True while the panel is black and the backlight is off.
bool device_lock_screen_off();

// Returns true when the app must ignore the key.
bool device_lock_filter_key(uint32_t key, bool pressed);

} // namespace platform
