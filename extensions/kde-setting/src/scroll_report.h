// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

#include <QPointF>
#include <QVariantMap>
#include <QVector>
#include <QWidget>

class QComboBox;
class QLabel;
class QTimer;

namespace SmoothScrollSettings
{

class ScrollChart;

class ScrollReportWidget : public QWidget
{
  Q_OBJECT

public:
  explicit ScrollReportWidget(QWidget* parent = nullptr);

  void setValues(const QVariantMap& current, const QVariantMap& defaults);
  void refresh();

  bool hasData() const { return m_hasData; }
  bool hasDefaultData() const { return m_hasDefaultData; }
  int currentPointCount() const;
  int defaultPointCount() const;
  QString errorText() const;

private:
  struct Series
  {
    QVector<QPointF> speed;
    QVector<QPointF> displacement;
    double totalDistance = 0;
    double duration = 0;
  };

  Series buildSeries(const struct ScrollSimulationResult& result) const;
  void clearReport(const QString& status);
  void setStatus(const QString& text, bool error);
  void setSummary(double distance, double duration, bool hasDefault,
                  double defaultDistance, double defaultDuration);

  QComboBox* m_scenario = nullptr;
  QLabel* m_distanceValue = nullptr;
  QLabel* m_distanceHint = nullptr;
  QLabel* m_durationValue = nullptr;
  QLabel* m_durationHint = nullptr;
  QLabel* m_status = nullptr;
  ScrollChart* m_speedChart = nullptr;
  ScrollChart* m_displacementChart = nullptr;
  QTimer* m_updateTimer = nullptr;

  QVariantMap m_currentValues;
  QVariantMap m_defaultValues;
  bool m_hasData = false;
  bool m_hasDefaultData = false;
  QString m_error;
};

}  // namespace SmoothScrollSettings
