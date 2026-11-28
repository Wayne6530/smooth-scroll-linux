// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "instant_scroll.h"

#include <cmath>
#include <limits>

namespace SmoothScrollSettings
{
namespace InstantScroll
{

QStringList managedKeys()
{
  return {QStringLiteral("smooth_mode"), QStringLiteral("damping"),
          QStringLiteral("min_deceleration"), QStringLiteral("max_deceleration")};
}

QStringList disabledKeys()
{
  return {QStringLiteral("smooth_mode"),
          QStringLiteral("damping"),
          QStringLiteral("min_deceleration"),
          QStringLiteral("max_deceleration"),
          QStringLiteral("initial_speed"),
          QStringLiteral("speed_factor"),
          QStringLiteral("speed_smooth_window_microseconds"),
          QStringLiteral("max_speed_change_lowerbound"),
          QStringLiteral("min_speed_change_upperbound"),
          QStringLiteral("min_speed_change_ratio"),
          QStringLiteral("max_speed_change_ratio"),
          QStringLiteral("use_reverse_scroll_braking"),
          QStringLiteral("max_reverse_scroll_braking_microseconds"),
          QStringLiteral("max_reverse_scroll_braking_times"),
          QStringLiteral("reverse_scroll_intent_window_microseconds"),
          QStringLiteral("use_mouse_movement_braking"),
          QStringLiteral("max_mouse_movement_distance"),
          QStringLiteral("mouse_movement_window_milliseconds"),
          QStringLiteral("mouse_movement_delay_microseconds")};
}

namespace
{

bool number(const QVariantMap& values, const char* key, double* value)
{
  bool ok = false;
  *value = values.value(QString::fromLatin1(key)).toDouble(&ok);
  return ok && std::isfinite(*value);
}

}  // namespace

double deceleration(const QVariantMap& values)
{
  double distance = 0;
  double tick = 0;
  if (!number(values, "wheel_tick_distance", &distance) || distance <= 0)
    return 0;
  if (!number(values, "tick_interval_microseconds", &tick) || tick <= 0)
    return 0;
  const double seconds = tick / 1000000.0;
  return std::ceil(1.01 * distance / (2.0 * seconds * seconds));
}

bool matches(const QVariantMap& values)
{
  bool ok = false;
  const int mode = values.value(QStringLiteral("smooth_mode")).toInt(&ok);
  if (!ok || mode != 1)
    return false;

  double distance = 0;
  double tick = 0;
  double minimum = 0;
  double maximum = 0;
  double damping = 0;
  if (!number(values, "wheel_tick_distance", &distance) || distance <= 0)
    return false;
  if (!number(values, "tick_interval_microseconds", &tick) || tick <= 0)
    return false;
  if (!number(values, "min_deceleration", &minimum) || minimum <= 0)
    return false;
  if (!number(values, "max_deceleration", &maximum) || maximum < minimum)
    return false;
  if (!number(values, "damping", &damping) || damping < 0)
    return false;

  const double seconds = tick / 1000000.0;
  const double lowSpeed = minimum / damping;
  const double lowDistance = lowSpeed * lowSpeed / (2.0 * minimum);
  const double highDistance = lowDistance + (maximum - minimum) / (damping * damping);

  double speed = 0;
  if (distance <= lowDistance)
    speed = std::sqrt(2.0 * minimum * distance);
  else if (distance <= highDistance)
    speed = lowSpeed + damping * (distance - lowDistance);
  else
    speed = std::sqrt(maximum * maximum / (damping * damping)
                      + 2.0 * maximum * (distance - highDistance));
  return speed * seconds >= distance;
}

void apply(QVariantMap* values)
{
  if (!values)
    return;
  const double rate = deceleration(*values);
  if (!(rate > 0) || !std::isfinite(rate))
    return;
  values->insert(QStringLiteral("smooth_mode"), 1);
  values->insert(QStringLiteral("damping"), 3.1);
  values->insert(QStringLiteral("min_deceleration"), rate);
  values->insert(QStringLiteral("max_deceleration"), rate);
}

}  // namespace InstantScroll
}  // namespace SmoothScrollSettings
