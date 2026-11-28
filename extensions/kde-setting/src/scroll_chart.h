// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

#include <QPointF>
#include <QVector>
#include <QWidget>

namespace SmoothScrollSettings
{

class ScrollChart : public QWidget
{
  Q_OBJECT

public:
  enum class Kind
  {
    Speed,
    Displacement,
  };

  explicit ScrollChart(Kind kind, QWidget* parent = nullptr);

  void setSeries(const QVector<QPointF>& current, const QVector<QPointF>& defaults);
  void clear();
  bool hasData() const;
  bool hasDefaultSeries() const;
  QVector<QPointF> currentSeries() const { return m_current; }
  QVector<QPointF> defaultSeries() const { return m_defaults; }

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

protected:
  void paintEvent(QPaintEvent* event) override;

private:
  QColor lineColor() const;
  QColor defaultLineColor() const;
  QString yValue(double value) const;

  Kind m_kind;
  QVector<QPointF> m_current;
  QVector<QPointF> m_defaults;
};

}  // namespace SmoothScrollSettings
