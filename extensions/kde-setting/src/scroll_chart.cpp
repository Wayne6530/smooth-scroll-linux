// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "scroll_chart.h"

#include <KLocalizedString>

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPen>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace SmoothScrollSettings
{
namespace
{

double niceStep(double range, int targetTicks)
{
  if (!std::isfinite(range) || range <= 0 || targetTicks <= 0)
    return 1;
  const double rough = range / targetTicks;
  const double power = std::pow(10.0, std::floor(std::log10(rough)));
  const double fraction = rough / power;
  double nice = 10;
  if (fraction <= 1)
    nice = 1;
  else if (fraction <= 2)
    nice = 2;
  else if (fraction <= 5)
    nice = 5;
  return nice * power;
}

QColor withAlpha(QColor color, int alpha)
{
  color.setAlpha(alpha);
  return color;
}

QString numberText(double value)
{
  if (qAbs(value - qRound(value)) < 0.001)
    return QString::number(qRound(value));
  if (qAbs(value) >= 10)
    return QString::number(value, 'f', 1);
  return QString::number(value, 'f', 2);
}

}  // namespace

ScrollChart::ScrollChart(Kind kind, QWidget* parent)
  : QWidget(parent)
  , m_kind(kind)
{
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  setMinimumHeight(64);
  setAttribute(Qt::WA_OpaquePaintEvent, false);
}

void ScrollChart::setSeries(const QVector<QPointF>& current, const QVector<QPointF>& defaults)
{
  m_current = current;
  m_defaults = defaults;
  update();
}

void ScrollChart::clear()
{
  m_current.clear();
  m_defaults.clear();
  update();
}

bool ScrollChart::hasData() const
{
  return !m_current.isEmpty();
}

bool ScrollChart::hasDefaultSeries() const
{
  return !m_defaults.isEmpty();
}

QSize ScrollChart::sizeHint() const
{
  return QSize(200, 100);
}

QSize ScrollChart::minimumSizeHint() const
{
  return QSize(130, 64);
}

QColor ScrollChart::lineColor() const
{
  const QColor background = palette().color(QPalette::Window);
  QColor color = m_kind == Kind::Speed ? palette().color(QPalette::Highlight) : QColor(176, 112, 64);
  if (qAbs(color.lightness() - background.lightness()) < 70)
    color = background.lightness() > 128 ? color.darker(170) : color.lighter(170);
  return color;
}

QColor ScrollChart::defaultLineColor() const
{
  const QColor background = palette().color(QPalette::Window);
  QColor color = lineColor();
  color = background.lightness() > 128 ? color.lighter(145) : color.darker(125);
  color.setAlpha(190);
  return color;
}

QString ScrollChart::yValue(double value) const
{
  return numberText(value);
}

void ScrollChart::paintEvent(QPaintEvent* event)
{
  Q_UNUSED(event);
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);

  const QColor background = palette().color(QPalette::Base);
  const QColor border = palette().color(QPalette::Mid);
  const QColor text = palette().color(QPalette::WindowText);
  const QRectF frame = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
  painter.setPen(QPen(withAlpha(border, 150), 1));
  painter.setBrush(background);
  painter.drawRoundedRect(frame, 4, 4);

  const QRectF plot = QRectF(rect()).adjusted(38, 8, -8, -20);
  if (plot.width() <= 4 || plot.height() <= 4)
    return;

  if (m_current.isEmpty())
  {
    painter.setPen(withAlpha(text, 150));
    painter.drawText(plot, Qt::AlignCenter,
                     i18nd("smooth-scroll-settings", "No data"));
    return;
  }

  double xMax = 1;
  double yMax = 1;
  for (const QPointF& point : m_current)
  {
    xMax = std::max(xMax, point.x());
    yMax = std::max(yMax, point.y());
  }
  for (const QPointF& point : m_defaults)
  {
    xMax = std::max(xMax, point.x());
    yMax = std::max(yMax, point.y());
  }
  yMax = std::max(yMax * 1.08, 1.0);

  const QColor gridColor = withAlpha(palette().color(QPalette::Mid), 110);
  const QColor axisText = withAlpha(text, 170);
  QFont smallFont = painter.font();
  smallFont.setPointSizeF(std::max(7.0, smallFont.pointSizeF() - 1.5));
  painter.setFont(smallFont);

  const double yStep = niceStep(yMax, plot.height() < 75 ? 2 : 4);
  painter.setPen(QPen(gridColor, 1));
  for (double value = 0; value <= yMax + yStep * 0.01; value += yStep)
  {
    const double y = plot.bottom() - (value / yMax) * plot.height();
    painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
    painter.setPen(axisText);
    painter.drawText(QRectF(0, y - 7, plot.left() - 5, 14),
                     Qt::AlignRight | Qt::AlignVCenter, yValue(value));
    painter.setPen(QPen(gridColor, 1));
  }

  const double xStep = niceStep(xMax, plot.width() < 200 ? 3 : 4);
  for (double value = 0; value <= xMax + xStep * 0.01; value += xStep)
  {
    const double x = plot.left() + (value / xMax) * plot.width();
    painter.setPen(QPen(gridColor, 1));
    painter.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
    painter.setPen(axisText);
    painter.drawText(QRectF(x - 22, plot.bottom() + 4, 44, 14),
                     Qt::AlignHCenter | Qt::AlignTop, numberText(value));
  }

  const QColor currentColor = lineColor();
  const QColor defaultColor = defaultLineColor();

  const auto drawSeries = [&](const QVector<QPointF>& points, const QColor& color, bool dashed,
                              bool filled) {
    if (points.size() < 1)
      return;
    QPolygonF polygon;
    polygon.reserve(points.size());
    for (const QPointF& point : points)
    {
      polygon.push_back(QPointF(plot.left() + (point.x() / xMax) * plot.width(),
                                plot.bottom() - (point.y() / yMax) * plot.height()));
    }

    if (filled && polygon.size() > 1)
    {
      QPainterPath fill;
      fill.moveTo(polygon.first().x(), plot.bottom());
      for (const QPointF& point : polygon)
        fill.lineTo(point);
      fill.lineTo(polygon.last().x(), plot.bottom());
      fill.closeSubpath();
      painter.setPen(Qt::NoPen);
      painter.setBrush(withAlpha(color, 34));
      painter.drawPath(fill);
    }

    QPen pen(color, filled ? 1.6 : 1.1);
    if (dashed)
      pen.setStyle(Qt::DashLine);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    painter.drawPolyline(polygon);
  };

  drawSeries(m_defaults, defaultColor, true, false);
  drawSeries(m_current, currentColor, false, true);

  if (!m_defaults.isEmpty() && plot.width() > 300 && plot.height() > 90)
  {
    const QFont oldFont = painter.font();
    QFont legendFont = smallFont;
    legendFont.setPointSizeF(std::max(6.8, smallFont.pointSizeF() - 0.5));
    painter.setFont(legendFont);
    const QFontMetrics metrics(legendFont);
    const QString currentText = i18nd("smooth-scroll-settings", "Current");
    const QString defaultText = i18nd("smooth-scroll-settings", "Default");
    const int markerWidth = 12;
    const int markerGap = 5;
    const int itemGap = 10;
    const int legendWidth = 2 * (markerWidth + markerGap) + itemGap
                            + metrics.horizontalAdvance(currentText)
                            + metrics.horizontalAdvance(defaultText);
    int x = qMax(qRound(plot.left()), qRound(plot.right() - legendWidth));
    const int y = qRound(plot.top() + 3);

    painter.setPen(QPen(currentColor, 2));
    painter.drawLine(QPointF(x, y + 4), QPointF(x + markerWidth, y + 4));
    painter.setPen(withAlpha(text, 190));
    painter.drawText(QPointF(x + markerWidth + markerGap, y + 8), currentText);
    x += markerWidth + markerGap + metrics.horizontalAdvance(currentText) + itemGap;

    painter.setPen(QPen(defaultColor, 1.4, Qt::DashLine));
    painter.drawLine(QPointF(x, y + 4), QPointF(x + markerWidth, y + 4));
    painter.setPen(withAlpha(text, 190));
    painter.drawText(QPointF(x + markerWidth + markerGap, y + 8), defaultText);
    painter.setFont(oldFont);
  }
}

}  // namespace SmoothScrollSettings
