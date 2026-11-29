// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

#include <QString>

class QKeyEvent;

namespace SmoothScrollSettings
{

// The configuration stores Linux evdev KEY_* codes, but QKeyEvent reports
// whatever the platform calls a scan code. On X11 that is the XKB key code,
// which is the evdev code shifted by a fixed offset; on Wayland it already is
// the evdev code.
enum class KeyCodeSource
{
  X11,
  Evdev,
};

KeyCodeSource sessionKeyCodeSource(const QString& platformName);

// Converts a QKeyEvent::nativeScanCode() value to an evdev KEY_* code, or 0
// when the value cannot be a key code.
int evdevKeyCodeFromScanCode(int scanCode, KeyCodeSource source);

// Fallback for events that carry no usable scan code (synthetic events, some
// platforms). Only keys whose evdev code is the same on every standard layout
// are mapped here; layout dependent keys return 0.
int evdevKeyCodeForQtKey(int qtKey);

int evdevKeyCodeForEvent(const QKeyEvent& event, KeyCodeSource source);

}  // namespace SmoothScrollSettings
