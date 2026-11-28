// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "scroll_simulation.h"

#include <QCoreApplication>
#include <QTextStream>
#include <QVariantMap>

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
  QCoreApplication application(argc, argv);

  ScrollSimulationOptions options;
  QString error;
  check(ScrollSimulationOptions::fromValues(defaults(), &options, &error), "default options are valid");

  struct Expected
  {
    ScrollScenario scenario;
    int points;
    double total;
    double duration;
  };
  const Expected expected[] = {
      {ScrollScenario::SingleTick, 117, 120, 376},
      {ScrollScenario::SlowScroll, 422, 600, 992},
      {ScrollScenario::FastScroll, 409, 978, 966},
      {ScrollScenario::MultiBurst, 1601, 16084, 3340},
  };

  for (const Expected& item : expected)
  {
    const ScrollSimulationResult result = simulate(options, item.scenario);
    check(result.ok, "scenario simulation succeeds");
    check(result.timeline.size() == item.points, "timeline point count matches the web engine");
    double total = 0;
    for (const ScrollSimulationPoint& point : result.timeline)
      total += point.emittedDelta;
    check(qAbs(total - item.total) < 0.001, "total distance matches the web engine");
    if (!result.timeline.isEmpty())
    {
      check(qAbs(result.timeline.last().timeMs - item.duration) < 0.001,
            "simulation duration matches the web engine");
      check(qAbs(result.timeline.first().speed - 601.032258) < 0.0001,
            "initial speed matches the web engine");
    }
    check(!result.truncated, "the scenario finishes within its duration");
  }

  QVariantMap passthrough = defaults();
  passthrough.insert(QStringLiteral("wheel_passthrough"), true);
  ScrollSimulationOptions passthroughOptions;
  check(ScrollSimulationOptions::fromValues(passthrough, &passthroughOptions, &error),
        "passthrough options are valid");
  const ScrollSimulationResult passthroughResult = simulate(passthroughOptions,
                                                            ScrollScenario::SingleTick);
  check(passthroughResult.ok && passthroughResult.timeline.size() == 1,
        "passthrough emits one raw wheel point");
  if (!passthroughResult.timeline.isEmpty())
    check(qAbs(passthroughResult.timeline.first().emittedDelta - 120) < 0.001,
          "passthrough emits a raw 120 unit tick");

  QVariantMap invalid = defaults();
  invalid.insert(QStringLiteral("tick_interval_microseconds"), 0);
  ScrollSimulationOptions invalidOptions;
  check(!ScrollSimulationOptions::fromValues(invalid, &invalidOptions, &error),
        "a zero tick interval is rejected");
  check(!error.isEmpty(), "invalid options carry an error message");

  if (failures == 0)
    QTextStream(stdout) << "scroll_simulation_test: OK\n";
  return failures == 0 ? 0 : 1;
}
