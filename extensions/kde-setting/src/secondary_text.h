// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

#include <QColor>
#include <QPalette>

class QLabel;

namespace SmoothScrollSettings
{

// Returns a readable, theme-aware colour for secondary text. KDE colour schemes
// do not use QPalette::Mid consistently: in several dark schemes Mid is darker
// than the window background, which makes descriptions almost invisible. Blend
// the normal foreground towards the background instead.
QColor secondaryTextColor(const QPalette& palette);

// Returns an error colour with sufficient contrast against the current window.
QColor errorTextColor(const QPalette& palette);

// Applies the secondary or error colour without using a style sheet, so the
// colour follows the active widget palette.
void applySecondaryTextColor(QLabel* label);
void applyStatusTextColor(QLabel* label, bool error);

}  // namespace SmoothScrollSettings
