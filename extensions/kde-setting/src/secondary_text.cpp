// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "secondary_text.h"

#include <QLabel>
#include <QtMath>

namespace SmoothScrollSettings
{
namespace
{

constexpr qreal BackgroundShare = 0.30;

QColor blendTowards(const QColor& foreground, const QColor& background, qreal backgroundShare)
{
  const qreal foregroundShare = 1.0 - backgroundShare;
  return QColor(qRound(foreground.red() * foregroundShare + background.red() * backgroundShare),
                qRound(foreground.green() * foregroundShare + background.green() * backgroundShare),
                qRound(foreground.blue() * foregroundShare + background.blue() * backgroundShare));
}

}  // namespace

namespace
{

// The helpers below only ever change QPalette::WindowText on the label they are
// given. Reading that role back would feed an already-tinted colour into the
// next blend (for example an error red staying pink after recovering), so the
// source of truth is the surface the label sits on.
QPalette basePalette(const QLabel* label)
{
  if (label && label->window() && label->window() != label)
    return label->window()->palette();
  return label ? label->palette() : QPalette();
}

}  // namespace

QColor secondaryTextColor(const QPalette& palette)
{
  const QColor foreground = palette.color(QPalette::Active, QPalette::WindowText);
  const QColor background = palette.color(QPalette::Active, QPalette::Window);
  return blendTowards(foreground, background, BackgroundShare);
}

QColor errorTextColor(const QPalette& palette)
{
  const QColor background = palette.color(QPalette::Active, QPalette::Window);
  QColor error(QStringLiteral("#da4453"));
  // Keep the familiar red hue but make it legible on both light and dark
  // backgrounds.
  return background.lightness() < 128 ? error.lighter(135) : error.darker(115);
}

void applySecondaryTextColor(QLabel* label)
{
  if (!label)
    return;
  QPalette palette = label->palette();
  palette.setColor(QPalette::WindowText, secondaryTextColor(basePalette(label)));
  label->setPalette(palette);
}

void applyStatusTextColor(QLabel* label, bool error)
{
  if (!label)
    return;
  QPalette palette = label->palette();
  const QPalette base = basePalette(label);
  palette.setColor(QPalette::WindowText,
                   error ? errorTextColor(base) : secondaryTextColor(base));
  label->setPalette(palette);
}

}  // namespace SmoothScrollSettings
