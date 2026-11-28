// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "scroll_simulation.h"

#include <KLocalizedString>

#include <algorithm>
#include <cmath>
#include <limits>

namespace SmoothScrollSettings
{
namespace
{

constexpr int DistanceMode = 1;
constexpr int HybridMode = 2;

double eventTimeUs(const ScrollSimulationOptions& options, double milliseconds)
{
  Q_UNUSED(options);
  return milliseconds * 1000.0;
}

double numberValue(const QVariantMap& values, const QString& key, double fallback)
{
  const auto iterator = values.constFind(key);
  return iterator == values.constEnd() ? fallback : iterator.value().toDouble();
}

bool boolValue(const QVariantMap& values, const QString& key, bool fallback)
{
  const auto iterator = values.constFind(key);
  return iterator == values.constEnd() ? fallback : iterator.value().toBool();
}

bool finiteNonNegative(double value)
{
  return std::isfinite(value) && value >= 0;
}

class WheelSmoother
{
public:
  explicit WheelSmoother(const ScrollSimulationOptions& options)
    : m_options(options)
    , m_smoothMode(options.smoothMode)
    , m_wheelTickDistance(options.wheelTickDistance)
    , m_reverseScrollIntentWindow(options.reverseScrollIntentWindowUs)
    , m_tickInterval(options.tickIntervalUs / 1000000.0)
    , m_invTickInterval(1.0 / m_tickInterval)
    , m_minDeltaDecreasePerTick(options.minDeceleration * m_tickInterval * m_tickInterval)
    , m_maxDeltaDecreasePerTick(options.maxDeceleration * m_tickInterval * m_tickInterval)
    , m_initialDelta(options.initialSpeed * m_tickInterval)
    , m_alpha(std::exp(-options.damping * m_tickInterval))
    , m_maxDeltaChangeLowerbound(options.maxSpeedChangeLowerbound * m_tickInterval)
    , m_minDeltaChangeUpperbound(options.minSpeedChangeUpperbound * m_tickInterval)
    , m_curveLowSpeed(options.minDeceleration / options.damping)
    , m_curveHighSpeedSquared(options.maxDeceleration * options.maxDeceleration
                              / (options.damping * options.damping))
    , m_curveLowDistance(m_curveLowSpeed * m_curveLowSpeed / (2.0 * options.minDeceleration))
    , m_curveHighDistance(m_curveLowDistance
                          + (options.maxDeceleration - options.minDeceleration)
                                / (options.damping * options.damping))
  {
    if (m_options.useReverseScrollBraking)
    {
      double maxDelta = m_initialDelta;
      m_maxDeltaBrakingTimes.push_back(maxDelta);
      for (int index = 0; index < m_options.maxReverseScrollBrakingTimes; ++index)
      {
        maxDelta += std::max(maxDelta * m_options.maxSpeedChangeRatio, m_minDeltaChangeUpperbound);
        m_maxDeltaBrakingTimes.push_back(maxDelta);
      }
    }
    reset();
  }

  void reset()
  {
    m_eventIntervals.clear();
    m_lastEventTime = 0;
    m_nextTickTime = 0;
    m_lastBrakeStopTime = 0;
    m_positive = false;
    m_horizontal = false;
    m_delta = 0;
    m_distanceRemaining = 0;
    m_speed = 0;
    m_deviation = 0;
    m_totalDelta = 0;
    m_brakingTimes = 0;
  }

  bool scrollActive() const { return m_delta != 0 || m_distanceRemaining > 0; }
  double delta() const { return m_delta; }
  double speed() const { return m_speed; }
  double totalDelta() const { return m_totalDelta; }
  double nextTickTime() const { return m_nextTickTime; }

  struct TickResult
  {
    double emittedDelta = 0;
    double totalDelta = 0;
  };

  bool handleEvent(double timeUs, bool positive)
  {
    if (m_smoothMode == DistanceMode)
      return handleDistanceEvent(timeUs, positive);
    if (m_smoothMode == HybridMode)
      return handleHybridEvent(timeUs, positive);
    return handleSpeedEvent(timeUs, positive);
  }

  bool tick()
  {
    if (m_smoothMode == DistanceMode)
      return tickDistance();
    if (m_smoothMode == HybridMode)
      return tickHybrid();
    return tickSpeed();
  }

  bool hasTickResult() const { return m_hasTickResult; }
  TickResult lastTickResult() const { return m_lastTickResult; }

private:
  bool handleSpeedEvent(double timeUs, bool positive)
  {
    if (m_options.useReverseScrollBraking)
    {
      if (positive == m_positive)
      {
        m_brakingTimes = 0;
      }
      else if (scrollActive())
      {
        m_eventIntervals.clear();
        m_lastEventTime = timeUs;
        m_lastBrakeStopTime = timeUs;
        stopScroll();
        m_brakingTimes = 1;
        return false;
      }
      else if (m_brakingTimes)
      {
        if (timeUs < m_lastBrakeStopTime + m_options.maxReverseScrollBrakingUs
            && m_brakingTimes < m_options.maxReverseScrollBrakingTimes)
        {
          m_eventIntervals.push_back(timeUs - m_lastEventTime);
          m_lastEventTime = timeUs;
          ++m_brakingTimes;
          return false;
        }

        double delta = m_initialDelta;
        if (timeUs <= m_lastBrakeStopTime + m_reverseScrollIntentWindow)
        {
          const double speed = smoothSpeed(timeUs - m_lastEventTime);
          const double rawDelta = speed * m_tickInterval;
          delta = std::max(m_initialDelta,
                           std::min(rawDelta, maxDeltaBrakingTime(m_brakingTimes)));
        }
        else
        {
          m_eventIntervals.clear();
        }
        m_lastEventTime = timeUs;
        m_nextTickTime = timeUs + m_options.tickIntervalUs;
        m_positive = positive;
        m_delta = delta;
        m_speed = m_delta * m_invTickInterval;
        m_brakingTimes = 0;
        const double roundDelta = std::round(m_delta);
        m_deviation = m_delta - roundDelta;
        m_totalDelta = roundDelta;
        m_lastTickResult = {roundDelta, m_totalDelta};
        m_hasTickResult = true;
        return true;
      }
    }
    else if (scrollActive() && positive != m_positive)
    {
      stopScroll();
      m_brakingTimes = 0;
    }

    if (m_delta == 0)
    {
      m_eventIntervals.clear();
      m_lastEventTime = timeUs;
      m_nextTickTime = timeUs + m_options.tickIntervalUs;
      m_positive = positive;
      m_delta = m_initialDelta;
      m_speed = m_delta * m_invTickInterval;
      const double roundDelta = std::round(m_delta);
      m_deviation = m_delta - roundDelta;
      m_totalDelta = roundDelta;
      m_lastTickResult = {roundDelta, m_totalDelta};
      m_hasTickResult = true;
      return true;
    }

    const double speed = smoothSpeed(timeUs - m_lastEventTime);
    const double minDeltaChange = std::min(m_delta * m_options.minSpeedChangeRatio,
                                           m_maxDeltaChangeLowerbound);
    const double maxDeltaChange = std::max(m_delta * m_options.maxSpeedChangeRatio,
                                           m_minDeltaChangeUpperbound);
    const double rawDelta = std::max(m_delta + minDeltaChange,
                                     std::min(speed * m_tickInterval, m_delta + maxDeltaChange));

    m_lastEventTime = timeUs;
    m_delta = rawDelta < m_initialDelta ? m_initialDelta : rawDelta;
    m_speed = m_delta * m_invTickInterval;
    m_hasTickResult = false;
    return false;
  }

  bool handleHybridEvent(double timeUs, bool positive)
  {
    if (m_options.useReverseScrollBraking)
    {
      if (positive == m_positive)
      {
        m_brakingTimes = 0;
      }
      else if (scrollActive())
      {
        m_eventIntervals.clear();
        m_lastEventTime = timeUs;
        m_lastBrakeStopTime = timeUs;
        stopScroll();
        m_brakingTimes = 1;
        return false;
      }
      else if (m_brakingTimes)
      {
        if (timeUs < m_lastBrakeStopTime + m_options.maxReverseScrollBrakingUs
            && m_brakingTimes < m_options.maxReverseScrollBrakingTimes)
        {
          m_eventIntervals.push_back(timeUs - m_lastEventTime);
          m_lastEventTime = timeUs;
          ++m_brakingTimes;
          return false;
        }

        int distanceTicks = 1;
        double startDelta = m_initialDelta;
        if (timeUs <= m_lastBrakeStopTime + m_reverseScrollIntentWindow)
        {
          const double speed = smoothSpeed(timeUs - m_lastEventTime);
          const double rawDelta = speed * m_tickInterval;
          startDelta = std::max(m_initialDelta,
                                std::min(rawDelta, maxDeltaBrakingTime(m_brakingTimes)));
          distanceTicks = m_brakingTimes + 1;
        }
        else
        {
          m_eventIntervals.clear();
        }

        m_brakingTimes = 0;
        m_lastEventTime = timeUs;
        m_nextTickTime = timeUs + m_options.tickIntervalUs;
        m_positive = positive;
        m_delta = startDelta;
        m_speed = m_delta * m_invTickInterval;
        m_distanceRemaining = m_wheelTickDistance * distanceTicks;

        const double distanceSpeed = speedForDistance(m_distanceRemaining);
        const double speedDelta = m_delta;
        const double distanceDelta = std::min(distanceSpeed * m_tickInterval,
                                              m_distanceRemaining);
        const double desiredDelta = std::max(speedDelta, distanceDelta);
        double roundDelta = std::round(desiredDelta);
        if (distanceDelta >= speedDelta)
        {
          roundDelta = std::max(0.0,
                                std::min(roundDelta, std::round(m_distanceRemaining)));
        }

        m_deviation = desiredDelta - roundDelta;
        m_distanceRemaining = std::max(0.0, m_distanceRemaining - desiredDelta);
        m_speed = scrollActive() ? desiredDelta * m_invTickInterval : 0;
        m_totalDelta = roundDelta;
        if (roundDelta <= 0)
        {
          m_hasTickResult = false;
          return false;
        }
        m_lastTickResult = {roundDelta, m_totalDelta};
        m_hasTickResult = true;
        return true;
      }
    }
    else if (scrollActive() && positive != m_positive)
    {
      stopScroll();
      m_brakingTimes = 0;
    }

    if (m_delta != 0)
    {
      const double speed = smoothSpeed(timeUs - m_lastEventTime);
      const double minDeltaChange = std::min(m_delta * m_options.minSpeedChangeRatio,
                                             m_maxDeltaChangeLowerbound);
      const double maxDeltaChange = std::max(m_delta * m_options.maxSpeedChangeRatio,
                                             m_minDeltaChangeUpperbound);
      const double rawDelta = std::max(m_delta + minDeltaChange,
                                       std::min(speed * m_tickInterval, m_delta + maxDeltaChange));

      m_lastEventTime = timeUs;
      m_delta = rawDelta < m_initialDelta ? m_initialDelta : rawDelta;
      m_speed = m_delta * m_invTickInterval;
      m_distanceRemaining += m_wheelTickDistance;
      m_hasTickResult = false;
      return false;
    }

    if (m_distanceRemaining > 0)
    {
      m_eventIntervals.clear();
      m_lastEventTime = timeUs;
      m_nextTickTime = timeUs + m_options.tickIntervalUs;
      m_positive = positive;
      m_delta = m_initialDelta;
      m_speed = m_delta * m_invTickInterval;
      m_distanceRemaining += m_wheelTickDistance;

      const double speedDelta = m_delta;
      const double distanceDelta = std::min(speedForDistance(m_distanceRemaining) * m_tickInterval,
                                            m_distanceRemaining);
      const double desiredDelta = std::max(speedDelta, distanceDelta);
      double roundDelta = std::round(desiredDelta + m_deviation);
      if (distanceDelta >= speedDelta)
      {
        const double remainingDelta = std::max(0.0,
                                               std::round(m_distanceRemaining + m_deviation));
        roundDelta = std::max(0.0, std::min(roundDelta, remainingDelta));
      }

      m_deviation += desiredDelta - roundDelta;
      m_distanceRemaining = std::max(0.0, m_distanceRemaining - desiredDelta);
      m_speed = scrollActive() ? desiredDelta * m_invTickInterval : 0;
      m_totalDelta += roundDelta;
      if (roundDelta <= 0)
      {
        m_hasTickResult = false;
        return false;
      }
      m_lastTickResult = {roundDelta, m_totalDelta};
      m_hasTickResult = true;
      return true;
    }

    m_eventIntervals.clear();
    m_lastEventTime = timeUs;
    m_nextTickTime = timeUs + m_options.tickIntervalUs;
    m_positive = positive;
    m_delta = m_initialDelta;
    m_speed = m_delta * m_invTickInterval;
    m_distanceRemaining = m_wheelTickDistance;

    const double speedDelta = m_delta;
    const double distanceDelta = std::min(speedForDistance(m_distanceRemaining) * m_tickInterval,
                                          m_distanceRemaining);
    const double desiredDelta = std::max(speedDelta, distanceDelta);
    double roundDelta = std::round(desiredDelta);
    if (distanceDelta >= speedDelta)
    {
      const double remainingDelta = std::max(0.0, std::round(m_distanceRemaining));
      roundDelta = std::max(0.0, std::min(roundDelta, remainingDelta));
    }

    m_deviation = desiredDelta - roundDelta;
    m_distanceRemaining = std::max(0.0, m_distanceRemaining - desiredDelta);
    m_speed = scrollActive() ? desiredDelta * m_invTickInterval : 0;
    m_totalDelta = roundDelta;
    if (roundDelta <= 0)
    {
      m_hasTickResult = false;
      return false;
    }
    m_lastTickResult = {roundDelta, m_totalDelta};
    m_hasTickResult = true;
    return true;
  }

  bool handleDistanceEvent(double timeUs, bool positive)
  {
    auto startDistanceScroll = [&](int distanceTicks) {
      m_lastEventTime = timeUs;
      m_nextTickTime = timeUs + m_options.tickIntervalUs;
      m_positive = positive;
      m_deviation = 0;
      m_totalDelta = 0;

      const double initialDistance = m_wheelTickDistance * distanceTicks;
      m_distanceRemaining = initialDistance;
      m_speed = speedForDistance(m_distanceRemaining);

      double desiredDelta = m_speed * m_tickInterval;
      desiredDelta = std::min(desiredDelta, m_distanceRemaining);
      const double roundDelta = std::min(std::round(desiredDelta), initialDistance);

      m_deviation = desiredDelta - roundDelta;
      m_distanceRemaining -= desiredDelta;
      if (!scrollActive())
        m_speed = 0;

      if (roundDelta <= 0)
      {
        m_hasTickResult = false;
        return false;
      }

      m_totalDelta = roundDelta;
      m_lastTickResult = {roundDelta, m_totalDelta};
      m_hasTickResult = true;
      return true;
    };

    if (m_options.useReverseScrollBraking)
    {
      if (positive == m_positive)
      {
        m_brakingTimes = 0;
      }
      else
      {
        if (scrollActive())
        {
          m_eventIntervals.clear();
          m_lastEventTime = timeUs;
          m_lastBrakeStopTime = timeUs;
          stopScroll();
          m_brakingTimes = 1;
          return false;
        }

        if (m_brakingTimes)
        {
          if (timeUs < m_lastBrakeStopTime + m_options.maxReverseScrollBrakingUs
              && m_brakingTimes < m_options.maxReverseScrollBrakingTimes)
          {
            m_lastEventTime = timeUs;
            ++m_brakingTimes;
            return false;
          }

          int distanceTicks = 1;
          if (timeUs <= m_lastBrakeStopTime + m_reverseScrollIntentWindow)
            distanceTicks = m_brakingTimes + 1;
          m_brakingTimes = 0;
          return startDistanceScroll(distanceTicks);
        }
      }
    }
    else if (scrollActive() && positive != m_positive)
    {
      stopScroll();
    }

    if (!scrollActive())
      return startDistanceScroll(1);

    m_distanceRemaining += m_wheelTickDistance;
    m_speed = speedForDistance(m_distanceRemaining);
    m_lastEventTime = timeUs;
    m_hasTickResult = false;
    return false;
  }

  bool tickSpeed()
  {
    if (m_delta == 0)
      return false;

    const double maxDelta = m_delta - m_minDeltaDecreasePerTick;
    const double minDelta = m_delta - m_maxDeltaDecreasePerTick;
    m_delta *= m_alpha;
    if (m_delta > maxDelta)
      m_delta = maxDelta;
    if (m_delta < minDelta)
      m_delta = minDelta;

    if (m_delta < 0)
    {
      stopScroll();
      m_hasTickResult = false;
      return false;
    }

    m_speed = m_delta * m_invTickInterval;
    m_nextTickTime += m_options.tickIntervalUs;

    const double roundDelta = std::round(m_delta + m_deviation);
    m_deviation = m_delta + m_deviation - roundDelta;
    if (roundDelta == 0)
    {
      m_hasTickResult = false;
      return false;
    }

    m_totalDelta += roundDelta;
    m_lastTickResult = {roundDelta, m_totalDelta};
    m_hasTickResult = true;
    return true;
  }

  bool tickDistance()
  {
    if (!scrollActive())
    {
      stopScroll();
      m_hasTickResult = false;
      return false;
    }

    m_nextTickTime += m_options.tickIntervalUs;
    m_speed = speedForDistance(m_distanceRemaining);
    double desiredDelta = m_speed * m_tickInterval;
    desiredDelta = std::min(desiredDelta, m_distanceRemaining);

    const double remainingDelta = std::round(m_distanceRemaining + m_deviation);
    const double roundDelta = std::max(0.0, std::min(std::round(desiredDelta + m_deviation),
                                                     remainingDelta));

    m_deviation += desiredDelta - roundDelta;
    m_distanceRemaining -= desiredDelta;
    if (!scrollActive())
      m_speed = 0;

    if (roundDelta <= 0)
    {
      if (m_distanceRemaining <= 0)
        stopScroll();
      m_hasTickResult = false;
      return false;
    }

    m_totalDelta += roundDelta;
    m_lastTickResult = {roundDelta, m_totalDelta};
    m_hasTickResult = true;
    return true;
  }

  bool tickHybrid()
  {
    if (!scrollActive())
    {
      m_hasTickResult = false;
      return false;
    }

    double speedDelta = 0;
    if (m_delta != 0)
    {
      const double maxDelta = m_delta - m_minDeltaDecreasePerTick;
      const double minDelta = m_delta - m_maxDeltaDecreasePerTick;
      m_delta *= m_alpha;
      if (m_delta > maxDelta)
        m_delta = maxDelta;
      if (m_delta < minDelta)
        m_delta = minDelta;
      if (m_delta < 0)
        m_delta = 0;
      speedDelta = m_delta;
    }

    double distanceDelta = 0;
    if (m_distanceRemaining > 0)
    {
      distanceDelta = std::min(speedForDistance(m_distanceRemaining) * m_tickInterval,
                               m_distanceRemaining);
    }

    const double desiredDelta = std::max(speedDelta, distanceDelta);
    if (desiredDelta <= 0)
    {
      m_speed = 0;
      m_hasTickResult = false;
      return false;
    }

    m_nextTickTime += m_options.tickIntervalUs;
    double roundDelta = std::round(desiredDelta + m_deviation);
    if (distanceDelta >= speedDelta)
    {
      const double remainingDelta = std::max(0.0,
                                             std::round(m_distanceRemaining + m_deviation));
      roundDelta = std::max(0.0, std::min(roundDelta, remainingDelta));
    }

    m_deviation += desiredDelta - roundDelta;
    m_distanceRemaining = std::max(0.0, m_distanceRemaining - desiredDelta);
    m_speed = scrollActive() ? desiredDelta * m_invTickInterval : 0;
    if (roundDelta <= 0)
    {
      m_hasTickResult = false;
      return false;
    }

    m_totalDelta += roundDelta;
    m_lastTickResult = {roundDelta, m_totalDelta};
    m_hasTickResult = true;
    return true;
  }

  double speedForDistance(double distance) const
  {
    if (distance <= m_curveLowDistance)
      return std::sqrt(2.0 * m_options.minDeceleration * distance);
    if (distance <= m_curveHighDistance)
      return m_curveLowSpeed + m_options.damping * (distance - m_curveLowDistance);
    return std::sqrt(m_curveHighSpeedSquared
                     + 2.0 * m_options.maxDeceleration * (distance - m_curveHighDistance));
  }

  double smoothSpeed(double eventIntervalUs)
  {
    const double speedSmoothWindow = m_options.speedSmoothWindowUs;
    double numEventIntervals = 1;
    double duration = eventIntervalUs;

    if (eventIntervalUs > speedSmoothWindow)
    {
      m_eventIntervals.clear();
    }
    else
    {
      for (int index = m_eventIntervals.size() - 1; index >= 0; --index)
      {
        if (m_eventIntervals[index] + duration > speedSmoothWindow)
        {
          numEventIntervals += (speedSmoothWindow - duration) / m_eventIntervals[index];
          duration = speedSmoothWindow;
          break;
        }
        duration += m_eventIntervals[index];
        numEventIntervals += 1;
      }
      m_eventIntervals.push_back(eventIntervalUs);
    }

    return m_options.speedFactor * numEventIntervals / (duration / 1000000.0);
  }

  double maxDeltaBrakingTime(int index) const
  {
    if (index >= 0 && index < m_maxDeltaBrakingTimes.size())
      return m_maxDeltaBrakingTimes.at(index);
    return m_initialDelta;
  }

  void stopScroll()
  {
    m_delta = 0;
    m_distanceRemaining = 0;
    m_speed = 0;
  }

  ScrollSimulationOptions m_options;
  int m_smoothMode = HybridMode;
  int m_wheelTickDistance = 120;
  double m_reverseScrollIntentWindow = 200000;
  double m_tickInterval = 0.002;
  double m_invTickInterval = 500;
  double m_minDeltaDecreasePerTick = 0;
  double m_maxDeltaDecreasePerTick = 0;
  double m_initialDelta = 0;
  double m_alpha = 1;
  double m_maxDeltaChangeLowerbound = 0;
  double m_minDeltaChangeUpperbound = 0;
  double m_curveLowSpeed = 0;
  double m_curveHighSpeedSquared = 0;
  double m_curveLowDistance = 0;
  double m_curveHighDistance = 0;
  QVector<double> m_maxDeltaBrakingTimes;

  QVector<double> m_eventIntervals;
  double m_lastEventTime = 0;
  double m_nextTickTime = 0;
  double m_lastBrakeStopTime = 0;
  bool m_positive = false;
  bool m_horizontal = false;
  double m_delta = 0;
  double m_distanceRemaining = 0;
  double m_speed = 0;
  double m_deviation = 0;
  double m_totalDelta = 0;
  int m_brakingTimes = 0;
  bool m_hasTickResult = false;
  TickResult m_lastTickResult;
};

struct ScenarioData
{
  QVector<QPair<double, bool>> events;  // milliseconds, positive
  int maxDurationMs = 3000;
};

ScenarioData scenarioData(ScrollScenario scenario)
{
  ScenarioData data;
  switch (scenario)
  {
  case ScrollScenario::SingleTick:
    data.events.push_back({0, true});
    data.maxDurationMs = 1000;
    break;
  case ScrollScenario::SlowScroll:
    for (int index = 0; index < 5; ++index)
      data.events.push_back({index * 100.0, true});
    data.maxDurationMs = 2000;
    break;
  case ScrollScenario::FastScroll:
    for (int index = 0; index < 6; ++index)
      data.events.push_back({index * 15.0, true});
    data.maxDurationMs = 3000;
    break;
  case ScrollScenario::MultiBurst:
    for (int burst = 0; burst < 5; ++burst)
      for (int index = 0; index < 7; ++index)
        data.events.push_back({burst * 300.0 + index * 8.0, true});
    data.maxDurationMs = 10000;
    break;
  }
  return data;
}

}  // namespace

bool ScrollSimulationOptions::fromValues(const QVariantMap& values,
                                         ScrollSimulationOptions* options,
                                         QString* error)
{
  if (!options)
    return false;

  ScrollSimulationOptions result;
  result.wheelPassthrough = boolValue(values, QStringLiteral("wheel_passthrough"), false);
  result.smoothMode = static_cast<int>(numberValue(values, QStringLiteral("smooth_mode"), 2));
  result.wheelTickDistance = static_cast<int>(numberValue(values, QStringLiteral("wheel_tick_distance"), 120));
  result.tickIntervalUs = numberValue(values, QStringLiteral("tick_interval_microseconds"), 2000);
  result.minDeceleration = numberValue(values, QStringLiteral("min_deceleration"), 1420);
  result.maxDeceleration = numberValue(values, QStringLiteral("max_deceleration"), 6000);
  result.initialSpeed = numberValue(values, QStringLiteral("initial_speed"), 600);
  result.speedFactor = numberValue(values, QStringLiteral("speed_factor"), 40);
  result.speedSmoothWindowUs = numberValue(values, QStringLiteral("speed_smooth_window_microseconds"), 200000);
  result.maxSpeedChangeLowerbound = numberValue(values, QStringLiteral("max_speed_change_lowerbound"), 512);
  result.minSpeedChangeUpperbound = numberValue(values, QStringLiteral("min_speed_change_upperbound"), 512);
  result.minSpeedChangeRatio = numberValue(values, QStringLiteral("min_speed_change_ratio"), 0.0625);
  result.maxSpeedChangeRatio = numberValue(values, QStringLiteral("max_speed_change_ratio"), 0.5);
  result.damping = numberValue(values, QStringLiteral("damping"), 3.1);
  result.useReverseScrollBraking = boolValue(values, QStringLiteral("use_reverse_scroll_braking"), true);
  result.maxReverseScrollBrakingUs = numberValue(values,
                                                  QStringLiteral("max_reverse_scroll_braking_microseconds"),
                                                  100000);
  result.maxReverseScrollBrakingTimes = static_cast<int>(
      numberValue(values, QStringLiteral("max_reverse_scroll_braking_times"), 3));
  result.reverseScrollIntentWindowUs = numberValue(values,
                                                   QStringLiteral("reverse_scroll_intent_window_microseconds"),
                                                   200000);

  QString reason;
  if (result.smoothMode < 0 || result.smoothMode > 2)
    reason = i18nd("smooth-scroll-settings", "Smooth mode must be 0, 1, or 2.");
  else if (result.wheelTickDistance <= 0)
    reason = i18nd("smooth-scroll-settings", "The wheel tick distance must be positive.");
  else if (!finiteNonNegative(result.tickIntervalUs) || result.tickIntervalUs <= 0)
    reason = i18nd("smooth-scroll-settings", "The tick interval must be positive.");
  else if (!finiteNonNegative(result.damping) || result.damping <= 0)
    reason = i18nd("smooth-scroll-settings", "Damping must be positive.");
  else if (!finiteNonNegative(result.minDeceleration) || !finiteNonNegative(result.maxDeceleration)
           || result.maxDeceleration < result.minDeceleration)
    reason = i18nd("smooth-scroll-settings", "The deceleration range is invalid.");
  else if (!finiteNonNegative(result.initialSpeed) || !finiteNonNegative(result.speedFactor))
    reason = i18nd("smooth-scroll-settings", "The speed values must not be negative.");
  else if (!finiteNonNegative(result.speedSmoothWindowUs) || result.speedSmoothWindowUs <= 0)
    reason = i18nd("smooth-scroll-settings", "The speed smoothing window must be positive.");
  else if (!finiteNonNegative(result.maxSpeedChangeLowerbound)
           || !finiteNonNegative(result.minSpeedChangeUpperbound)
           || !finiteNonNegative(result.minSpeedChangeRatio)
           || !finiteNonNegative(result.maxSpeedChangeRatio))
    reason = i18nd("smooth-scroll-settings", "The speed change limits are invalid.");
  else if (!finiteNonNegative(result.maxReverseScrollBrakingUs)
           || result.maxReverseScrollBrakingTimes < 0
           || !finiteNonNegative(result.reverseScrollIntentWindowUs))
    reason = i18nd("smooth-scroll-settings", "The reverse braking limits are invalid.");

  if (!reason.isEmpty())
  {
    if (error)
      *error = reason;
    return false;
  }

  *options = result;
  return true;
}

ScrollSimulationResult simulate(const ScrollSimulationOptions& options, ScrollScenario scenario)
{
  ScrollSimulationResult result;
  const ScenarioData data = scenarioData(scenario);
  if (data.events.isEmpty())
  {
    result.error = i18nd("smooth-scroll-settings", "The simulation has no events.");
    return result;
  }

  WheelSmoother smoother(options);
  const double startTimeUs = eventTimeUs(options, data.events.first().first);
  const double maxDurationUs = data.maxDurationMs * 1000.0;

  int eventIndex = 0;
  double currentTimeUs = startTimeUs;
  int maxIterations = 500000;
  result.truncated = false;

  auto appendPoint = [&](double timeUs, double emittedDelta, double totalDelta) {
    ScrollSimulationPoint point;
    point.timeMs = (timeUs - startTimeUs) / 1000.0;
    point.speed = smoother.speed();
    point.emittedDelta = emittedDelta;
    point.totalDelta = totalDelta;
    result.timeline.push_back(point);
  };

  while (currentTimeUs - startTimeUs < maxDurationUs && maxIterations-- > 0)
  {
    while (eventIndex < data.events.size()
           && eventTimeUs(options, data.events.at(eventIndex).first) <= currentTimeUs)
    {
      const QPair<double, bool> event = data.events.at(eventIndex);
      const double timeUs = eventTimeUs(options, event.first);
      if (options.wheelPassthrough)
      {
        appendPoint(timeUs, event.second ? 120.0 : -120.0, 0);
      }
      else if (smoother.handleEvent(timeUs, event.second) && smoother.hasTickResult())
      {
        appendPoint(timeUs, smoother.lastTickResult().emittedDelta,
                    smoother.lastTickResult().totalDelta);
      }
      ++eventIndex;
    }

    if (smoother.scrollActive() && currentTimeUs >= smoother.nextTickTime())
    {
      if (smoother.tick() && smoother.hasTickResult())
      {
        appendPoint(currentTimeUs, smoother.lastTickResult().emittedDelta,
                    smoother.lastTickResult().totalDelta);
      }
      else if (!smoother.scrollActive())
      {
        break;
      }
    }

    const double nextEventTime = eventIndex < data.events.size()
                                     ? eventTimeUs(options, data.events.at(eventIndex).first)
                                     : std::numeric_limits<double>::infinity();
    const double nextTickTime = smoother.scrollActive()
                                    ? smoother.nextTickTime()
                                    : std::numeric_limits<double>::infinity();

    if (!smoother.scrollActive() && eventIndex >= data.events.size())
      break;

    const double nextTime = std::min(nextEventTime, nextTickTime);
    if (!std::isfinite(nextTime) || nextTime <= currentTimeUs)
      currentTimeUs += options.tickIntervalUs;
    else
      currentTimeUs = nextTime;
  }

  result.truncated = smoother.scrollActive();
  result.ok = true;
  return result;
}

QString scenarioKey(ScrollScenario scenario)
{
  switch (scenario)
  {
  case ScrollScenario::SingleTick:
    return QStringLiteral("single");
  case ScrollScenario::SlowScroll:
    return QStringLiteral("slow");
  case ScrollScenario::FastScroll:
    return QStringLiteral("fast");
  case ScrollScenario::MultiBurst:
    return QStringLiteral("multi-burst");
  }
  return QStringLiteral("single");
}

QString scenarioLabel(ScrollScenario scenario)
{
  switch (scenario)
  {
  case ScrollScenario::SingleTick:
    return i18nd("smooth-scroll-settings", "Single tick");
  case ScrollScenario::SlowScroll:
    return i18nd("smooth-scroll-settings", "Slow scroll");
  case ScrollScenario::FastScroll:
    return i18nd("smooth-scroll-settings", "Fast scroll");
  case ScrollScenario::MultiBurst:
    return i18nd("smooth-scroll-settings", "Multi-burst");
  }
  return {};
}

}  // namespace SmoothScrollSettings
