// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "secondary_text.h"

#include <QColor>
#include <QPalette>
#include <QTextStream>

#include <algorithm>
#include <cmath>

using namespace SmoothScrollSettings;

namespace
{

int failures = 0;

void check(bool condition, const char* message)
{
  if (!condition)
  {
    QTextStream(stderr) << "FAIL: " << message << '\n';
    ++failures;
  }
}

qreal channel(qreal value)
{
  return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
}

qreal luminance(const QColor& color)
{
  return 0.2126 * channel(color.redF()) + 0.7152 * channel(color.greenF()) +
         0.0722 * channel(color.blueF());
}

qreal contrast(const QColor& first, const QColor& second)
{
  const qreal a = luminance(first);
  const qreal b = luminance(second);
  return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
}

QPalette palette(const QColor& window, const QColor& text)
{
  QPalette result;
  result.setColor(QPalette::Window, window);
  result.setColor(QPalette::WindowText, text);
  return result;
}

}  // namespace

int main()
{
  const QPalette dark = palette(QColor(QStringLiteral("#1e282c")), QColor(QStringLiteral("#c3c7d1")));
  const QColor darkSecondary = secondaryTextColor(dark);
  check(contrast(darkSecondary, dark.color(QPalette::Window)) >= 4.5,
        "secondary text is readable on a dark window");
  check(darkSecondary.lightness() < dark.color(QPalette::WindowText).lightness(),
        "secondary text is dimmer than normal text on a dark window");

  const QPalette light = palette(QColor(QStringLiteral("#eff0f1")), QColor(QStringLiteral("#232629")));
  const QColor lightSecondary = secondaryTextColor(light);
  check(contrast(lightSecondary, light.color(QPalette::Window)) >= 4.5,
        "secondary text is readable on a light window");
  check(lightSecondary.lightness() > light.color(QPalette::WindowText).lightness(),
        "secondary text is lighter than normal text on a light window");

  check(contrast(errorTextColor(dark), dark.color(QPalette::Window)) >= 4.5,
        "error text is readable on a dark window");
  check(contrast(errorTextColor(light), light.color(QPalette::Window)) >= 4.5,
        "error text is readable on a light window");

  if (failures == 0)
    QTextStream(stdout) << "secondary_text_test: OK\n";
  return failures == 0 ? 0 : 1;
}
