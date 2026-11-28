// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "scroll_chart.h"
#include "scroll_report.h"

#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QTextStream>
#include <QVariantMap>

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

QVariantMap defaults()
{
  return {
      {QStringLiteral("wheel_passthrough"), false},
      {QStringLiteral("smooth_mode"), 2},
      {QStringLiteral("wheel_tick_distance"), 120},
      {QStringLiteral("tick_interval_microseconds"), 2000},
      {QStringLiteral("min_deceleration"), 1420},
      {QStringLiteral("max_deceleration"), 6000},
      {QStringLiteral("initial_speed"), 600},
      {QStringLiteral("speed_factor"), 40},
      {QStringLiteral("speed_smooth_window_microseconds"), 200000},
      {QStringLiteral("max_speed_change_lowerbound"), 512},
      {QStringLiteral("min_speed_change_upperbound"), 512},
      {QStringLiteral("min_speed_change_ratio"), 0.0625},
      {QStringLiteral("max_speed_change_ratio"), 0.5},
      {QStringLiteral("damping"), 3.1},
      {QStringLiteral("use_reverse_scroll_braking"), true},
      {QStringLiteral("max_reverse_scroll_braking_microseconds"), 100000},
      {QStringLiteral("max_reverse_scroll_braking_times"), 3},
      {QStringLiteral("reverse_scroll_intent_window_microseconds"), 200000},
  };
}

}  // namespace

int main(int argc, char** argv)
{
  QApplication application(argc, argv);

  ScrollReportWidget report;
  check(report.findChild<QComboBox*>(QStringLiteral("reportScenario")) != nullptr,
        "the report has a scenario selector");
  auto* scenario = report.findChild<QComboBox*>(QStringLiteral("reportScenario"));
  check(scenario && scenario->count() == 4, "all four scenarios are available");
  auto* speed = report.findChild<ScrollChart*>(QStringLiteral("speedChart"));
  auto* displacement = report.findChild<ScrollChart*>(QStringLiteral("displacementChart"));
  check(speed && displacement, "both native charts exist");
  auto* duration = report.findChild<QLabel*>(QStringLiteral("reportDurationValue"));
  auto* distance = report.findChild<QLabel*>(QStringLiteral("reportDistanceValue"));
  check(duration && distance, "the summary labels exist");

  const QVariantMap base = defaults();
  report.setValues(base, base);
  report.refresh();
  check(report.hasData(), "the report accepts editor values");
  check(report.hasDefaultData(), "the default curve is available");
  check(report.currentPointCount() > 0, "the current curve has data");
  check(report.defaultPointCount() > 0, "the default curve has data");
  check(speed && speed->hasDefaultSeries(), "the speed chart draws the default overlay");
  check(distance && distance->text() == QStringLiteral("120"), "the total distance is shown");
  const QString initialDuration = duration ? duration->text() : QString();

  QVariantMap changed = base;
  changed.insert(QStringLiteral("damping"), 5.0);
  report.setValues(changed, base);
  report.refresh();
  check(report.hasData(), "the report updates after an editor change");
  check(duration && duration->text() != initialDuration,
        "the duration changes when a physics input changes");

  scenario->setCurrentIndex(3);
  report.refresh();
  check(report.currentPointCount() > 1000, "the multi-burst scenario produces a longer timeline");

  QVariantMap invalid = base;
  invalid.insert(QStringLiteral("tick_interval_microseconds"), 0);
  report.setValues(invalid, base);
  report.refresh();
  check(!report.hasData(), "invalid values clear the report");
  auto* status = report.findChild<QLabel*>(QStringLiteral("reportStatus"));
  check(status && !status->isHidden(), "invalid values show an explanation");
  check(!report.errorText().isEmpty(), "invalid values carry an error");

  ScrollReportWidget empty;
  empty.setValues(QVariantMap(), QVariantMap());
  empty.refresh();
  check(!empty.hasData(), "an empty report has no data");
  auto* emptyStatus = empty.findChild<QLabel*>(QStringLiteral("reportStatus"));
  check(emptyStatus && !emptyStatus->isHidden(), "an empty report shows its state");

  if (failures == 0)
    QTextStream(stdout) << "scroll_report_test: OK\n";
  return failures == 0 ? 0 : 1;
}
