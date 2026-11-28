// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

#include <QString>
#include <QVariantMap>
#include <QVector>

namespace SmoothScrollSettings
{

enum class ScrollScenario
{
  SingleTick,
  SlowScroll,
  FastScroll,
  MultiBurst,
};

struct ScrollSimulationOptions
{
  bool wheelPassthrough = false;
  int smoothMode = 2;
  int wheelTickDistance = 120;
  double tickIntervalUs = 2000;
  double minDeceleration = 1420;
  double maxDeceleration = 6000;
  double initialSpeed = 600;
  double speedFactor = 40;
  double speedSmoothWindowUs = 200000;
  double maxSpeedChangeLowerbound = 512;
  double minSpeedChangeUpperbound = 512;
  double minSpeedChangeRatio = 0.0625;
  double maxSpeedChangeRatio = 0.5;
  double damping = 3.1;
  bool useReverseScrollBraking = true;
  double maxReverseScrollBrakingUs = 100000;
  int maxReverseScrollBrakingTimes = 3;
  double reverseScrollIntentWindowUs = 200000;

  // Reads the top-level daemon keys from a QVariantMap. Returns false and sets
  // error when a value is missing, non-finite, or outside its useful domain.
  static bool fromValues(const QVariantMap& values, ScrollSimulationOptions* options, QString* error);
};

struct ScrollSimulationPoint
{
  double timeMs = 0;
  double speed = 0;
  double emittedDelta = 0;
  double totalDelta = 0;
};

struct ScrollSimulationResult
{
  bool ok = false;
  QString error;
  QVector<ScrollSimulationPoint> timeline;
  bool truncated = false;
};

ScrollSimulationResult simulate(const ScrollSimulationOptions& options, ScrollScenario scenario);
QString scenarioKey(ScrollScenario scenario);
QString scenarioLabel(ScrollScenario scenario);

}  // namespace SmoothScrollSettings
