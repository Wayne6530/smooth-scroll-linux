// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "scroll_report.h"

#include "scroll_chart.h"
#include "scroll_simulation.h"
#include "secondary_text.h"

#include <KLocalizedString>

#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace SmoothScrollSettings
{

ScrollReportWidget::ScrollReportWidget(QWidget* parent)
  : QWidget(parent)
{
  setObjectName(QStringLiteral("scrollReport"));
  setMinimumWidth(200);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(6, 6, 6, 6);
  layout->setSpacing(4);

  auto* title = new QLabel(i18nd("smooth-scroll-settings", "Scroll report"), this);
  title->setObjectName(QStringLiteral("reportTitle"));
  QFont titleFont = title->font();
  titleFont.setBold(true);
  titleFont.setPointSizeF(titleFont.pointSizeF() + 0.5);
  title->setFont(titleFont);
  layout->addWidget(title);

  auto* scenarioRow = new QHBoxLayout;
  scenarioRow->setContentsMargins(0, 0, 0, 0);
  scenarioRow->setSpacing(6);
  auto* scenarioCaption = new QLabel(i18nd("smooth-scroll-settings", "Scenario"), this);
  scenarioRow->addWidget(scenarioCaption);
  m_scenario = new QComboBox(this);
  m_scenario->setObjectName(QStringLiteral("reportScenario"));
  m_scenario->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  const ScrollScenario scenarios[] = {
      ScrollScenario::SingleTick,
      ScrollScenario::SlowScroll,
      ScrollScenario::FastScroll,
      ScrollScenario::MultiBurst,
  };
  for (ScrollScenario scenario : scenarios)
    m_scenario->addItem(scenarioLabel(scenario), static_cast<int>(scenario));
  scenarioRow->addWidget(m_scenario, 1);
  layout->addLayout(scenarioRow);

  auto* summary = new QWidget(this);
  summary->setObjectName(QStringLiteral("reportSummary"));
  auto* summaryGrid = new QGridLayout(summary);
  summaryGrid->setContentsMargins(0, 1, 0, 1);
  summaryGrid->setHorizontalSpacing(6);
  summaryGrid->setVerticalSpacing(1);

  auto* distanceLabel = new QLabel(i18nd("smooth-scroll-settings", "Distance"), summary);
  m_distanceValue = new QLabel(QStringLiteral("--"), summary);
  m_distanceValue->setObjectName(QStringLiteral("reportDistanceValue"));
  QFont valueFont = m_distanceValue->font();
  valueFont.setBold(true);
  m_distanceValue->setFont(valueFont);
  m_distanceHint = new QLabel(summary);
  m_distanceHint->setObjectName(QStringLiteral("reportDistanceHint"));
  m_distanceHint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  m_distanceHint->setVisible(false);
  applySecondaryTextColor(m_distanceHint);
  QFont hintFont = m_distanceHint->font();
  hintFont.setPointSizeF(std::max(7.0, hintFont.pointSizeF() - 1.0));
  m_distanceHint->setFont(hintFont);

  auto* durationLabel = new QLabel(i18nd("smooth-scroll-settings", "Duration"), summary);
  m_durationValue = new QLabel(QStringLiteral("--"), summary);
  m_durationValue->setObjectName(QStringLiteral("reportDurationValue"));
  m_durationValue->setFont(valueFont);
  m_durationHint = new QLabel(summary);
  m_durationHint->setObjectName(QStringLiteral("reportDurationHint"));
  m_durationHint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  m_durationHint->setVisible(false);
  applySecondaryTextColor(m_durationHint);
  m_durationHint->setFont(hintFont);

  summaryGrid->addWidget(distanceLabel, 0, 0);
  summaryGrid->addWidget(m_distanceValue, 0, 1);
  summaryGrid->addWidget(m_distanceHint, 0, 2);
  summaryGrid->addWidget(durationLabel, 1, 0);
  summaryGrid->addWidget(m_durationValue, 1, 1);
  summaryGrid->addWidget(m_durationHint, 1, 2);
  summaryGrid->setColumnStretch(2, 1);
  layout->addWidget(summary);

  auto* speedTitle = new QLabel(i18nd("smooth-scroll-settings", "Speed over time"), this);
  speedTitle->setObjectName(QStringLiteral("speedChartTitle"));
  QFont chartTitleFont = speedTitle->font();
  chartTitleFont.setBold(true);
  speedTitle->setFont(chartTitleFont);
  layout->addWidget(speedTitle);
  m_speedChart = new ScrollChart(ScrollChart::Kind::Speed, this);
  m_speedChart->setObjectName(QStringLiteral("speedChart"));
  layout->addWidget(m_speedChart, 1);

  auto* displacementTitle = new QLabel(i18nd("smooth-scroll-settings", "Displacement over time"), this);
  displacementTitle->setObjectName(QStringLiteral("displacementChartTitle"));
  displacementTitle->setFont(chartTitleFont);
  layout->addWidget(displacementTitle);
  m_displacementChart = new ScrollChart(ScrollChart::Kind::Displacement, this);
  m_displacementChart->setObjectName(QStringLiteral("displacementChart"));
  layout->addWidget(m_displacementChart, 1);

  m_status = new QLabel(this);
  m_status->setObjectName(QStringLiteral("reportStatus"));
  m_status->setWordWrap(true);
  m_status->setVisible(false);
  layout->addWidget(m_status);

  m_updateTimer = new QTimer(this);
  m_updateTimer->setSingleShot(true);
  m_updateTimer->setInterval(80);
  connect(m_updateTimer, &QTimer::timeout, this, &ScrollReportWidget::refresh);
  connect(m_scenario, &QComboBox::currentIndexChanged, this, [this] {
    if (m_updateTimer)
      m_updateTimer->start();
  });

  clearReport(i18nd("smooth-scroll-settings", "Waiting for configuration."));
}

void ScrollReportWidget::setValues(const QVariantMap& current, const QVariantMap& defaults)
{
  m_currentValues = current;
  m_defaultValues = defaults;
  if (m_updateTimer)
    m_updateTimer->start();
  else
    refresh();
}

ScrollReportWidget::Series ScrollReportWidget::buildSeries(const ScrollSimulationResult& result) const
{
  Series series;
  if (!result.ok || result.timeline.isEmpty())
    return series;

  double accumulated = 0;
  double previous = 0;
  series.displacement.push_back(QPointF(0, 0));
  for (const ScrollSimulationPoint& point : result.timeline)
  {
    series.speed.push_back(QPointF(point.timeMs, point.speed));
    accumulated += point.emittedDelta;
    series.displacement.push_back(QPointF(point.timeMs, previous));
    series.displacement.push_back(QPointF(point.timeMs, accumulated));
    previous = accumulated;
  }
  series.displacement.push_back(QPointF(result.timeline.last().timeMs, previous));
  series.totalDistance = accumulated;
  series.duration = result.timeline.last().timeMs;
  return series;
}

void ScrollReportWidget::refresh()
{
  m_error.clear();
  if (m_currentValues.isEmpty())
  {
    clearReport(i18nd("smooth-scroll-settings", "Waiting for configuration."));
    return;
  }

  ScrollSimulationOptions options;
  QString error;
  if (!ScrollSimulationOptions::fromValues(m_currentValues, &options, &error))
  {
    m_error = error;
    clearReport(error);
    return;
  }

  const ScrollScenario scenario = static_cast<ScrollScenario>(m_scenario->currentData().toInt());
  const ScrollSimulationResult currentResult = simulate(options, scenario);
  if (!currentResult.ok)
  {
    m_error = currentResult.error;
    clearReport(currentResult.error);
    return;
  }

  const Series current = buildSeries(currentResult);
  if (current.speed.isEmpty())
  {
    clearReport(i18nd("smooth-scroll-settings", "No scroll data for this scenario."));
    return;
  }

  Series defaults;
  bool hasDefaults = false;
  if (!m_defaultValues.isEmpty())
  {
    ScrollSimulationOptions defaultOptions;
    QString defaultError;
    if (ScrollSimulationOptions::fromValues(m_defaultValues, &defaultOptions, &defaultError))
    {
      const ScrollSimulationResult defaultResult = simulate(defaultOptions, scenario);
      if (defaultResult.ok)
      {
        defaults = buildSeries(defaultResult);
        hasDefaults = !defaults.speed.isEmpty();
      }
    }
  }

  m_hasData = true;
  m_hasDefaultData = hasDefaults;
  m_speedChart->setSeries(current.speed, hasDefaults ? defaults.speed : QVector<QPointF>());
  m_displacementChart->setSeries(current.displacement,
                                 hasDefaults ? defaults.displacement : QVector<QPointF>());
  setSummary(current.totalDistance, current.duration, hasDefaults,
             defaults.totalDistance, defaults.duration);

  if (currentResult.truncated)
    setStatus(i18nd("smooth-scroll-settings", "The simulation was truncated."), false);
  else
    setStatus(QString(), false);
}

void ScrollReportWidget::clearReport(const QString& status)
{
  m_hasData = false;
  m_hasDefaultData = false;
  m_speedChart->clear();
  m_displacementChart->clear();
  m_distanceValue->setText(QStringLiteral("--"));
  m_durationValue->setText(QStringLiteral("--"));
  m_distanceHint->setVisible(false);
  m_durationHint->setVisible(false);
  setStatus(status, !status.isEmpty() && m_currentValues.isEmpty() ? false : !status.isEmpty());
}

void ScrollReportWidget::setStatus(const QString& text, bool error)
{
  m_status->setText(text);
  m_status->setVisible(!text.isEmpty());
  applyStatusTextColor(m_status, error);
}

void ScrollReportWidget::setSummary(double distance, double duration, bool hasDefault,
                                    double defaultDistance, double defaultDuration)
{
  m_distanceValue->setText(QString::number(qRound(distance)));
  m_durationValue->setText(i18nd("smooth-scroll-settings", "%1 ms", qRound(duration)));

  if (hasDefault)
  {
    m_distanceHint->setText(i18nd("smooth-scroll-settings", "Default: %1",
                                  QString::number(qRound(defaultDistance))));
    m_durationHint->setText(i18nd("smooth-scroll-settings", "Default: %1",
                                  i18nd("smooth-scroll-settings", "%1 ms", qRound(defaultDuration))));
    m_distanceHint->setVisible(true);
    m_durationHint->setVisible(true);
  }
  else
  {
    m_distanceHint->setVisible(false);
    m_durationHint->setVisible(false);
  }
}

int ScrollReportWidget::currentPointCount() const
{
  return m_speedChart ? m_speedChart->currentSeries().size() : 0;
}

int ScrollReportWidget::defaultPointCount() const
{
  return m_speedChart ? m_speedChart->defaultSeries().size() : 0;
}

QString ScrollReportWidget::errorText() const
{
  return m_error;
}

}  // namespace SmoothScrollSettings
