// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

#include <QStringList>
#include <QVariantMap>

namespace SmoothScrollSettings
{
namespace InstantScroll
{

// Settings written by the instant preset, mirroring web/js/instant-scroll.js.
QStringList managedKeys();

// Editors that have no meaning while the instant preset is active. Their values
// are kept untouched and become editable again in smooth mode.
QStringList disabledKeys();

// Deceleration that delivers wheel_tick_distance in a single tick interval.
double deceleration(const QVariantMap& values);

// True when the values describe the instant preset's distance curve.
bool matches(const QVariantMap& values);

// Writes the derived preset values into the map.
void apply(QVariantMap* values);

}  // namespace InstantScroll
}  // namespace SmoothScrollSettings
