// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "instant_scroll.h"

#include <QCoreApplication>
#include <QSet>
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

QVariantMap smoothValues()
{
  return {
      {QStringLiteral("smooth_mode"), 2},
      {QStringLiteral("wheel_tick_distance"), 120},
      {QStringLiteral("tick_interval_microseconds"), 2000},
      {QStringLiteral("min_deceleration"), 1420.0},
      {QStringLiteral("max_deceleration"), 6000.0},
      {QStringLiteral("damping"), 3.1},
  };
}

}  // namespace

int main(int argc, char** argv)
{
  QCoreApplication application(argc, argv);

  // 1.01 * 120 / (2 * 0.002^2) rounds up to 15150001 in IEEE 754, matching web/js/instant-scroll.js.
  check(InstantScroll::deceleration(smoothValues()) == 15150001.0,
        "the instant preset derives the default deceleration");
  {
    QVariantMap values = smoothValues();
    values.remove(QStringLiteral("tick_interval_microseconds"));
    check(InstantScroll::deceleration(values) == 0.0, "a missing tick interval is rejected");
  }
  {
    QVariantMap values = smoothValues();
    values.insert(QStringLiteral("wheel_tick_distance"), 0);
    check(InstantScroll::deceleration(values) == 0.0, "a zero distance is rejected");
  }
  {
    QVariantMap values = smoothValues();
    values.insert(QStringLiteral("tick_interval_microseconds"), 0);
    check(InstantScroll::deceleration(values) == 0.0, "a zero tick interval is rejected");
  }

  check(!InstantScroll::matches(smoothValues()), "the smooth defaults do not match the preset");
  {
    QVariantMap values = smoothValues();
    InstantScroll::apply(&values);
    check(values.value(QStringLiteral("smooth_mode")).toInt() == 1,
          "apply selects distance mode");
    check(values.value(QStringLiteral("damping")).toDouble() == 3.1,
          "apply keeps the documented damping");
    check(values.value(QStringLiteral("min_deceleration")).toDouble() == 15150001.0,
          "apply writes the derived minimum deceleration");
    check(values.value(QStringLiteral("max_deceleration")).toDouble() == 15150001.0,
          "apply writes the derived maximum deceleration");
    check(InstantScroll::matches(values), "the applied values match the preset");
  }

  {
    QVariantMap values = smoothValues();
    InstantScroll::apply(&values);
    values.insert(QStringLiteral("max_deceleration"), 100.0);
    check(!InstantScroll::matches(values), "a maximum below the minimum does not match");
  }
  {
    QVariantMap values = smoothValues();
    InstantScroll::apply(&values);
    values.insert(QStringLiteral("smooth_mode"), 2);
    check(!InstantScroll::matches(values), "another smoothing mode does not match");
  }
  {
    QVariantMap values = smoothValues();
    InstantScroll::apply(&values);
    values.remove(QStringLiteral("damping"));
    check(!InstantScroll::matches(values), "missing damping does not match");
  }
  {
    QVariantMap values = smoothValues();
    InstantScroll::apply(&values);
    values.insert(QStringLiteral("damping"), -1.0);
    check(!InstantScroll::matches(values), "negative damping does not match");
  }
  {
    QVariantMap values = smoothValues();
    InstantScroll::apply(&values);
    values.insert(QStringLiteral("damping"), 0.0);
    InstantScroll::matches(values);
    check(true, "zero damping does not crash the curve check");
  }

  {
    QVariantMap values;
    InstantScroll::apply(&values);
    check(values.isEmpty(), "apply leaves an incomplete map untouched");
    InstantScroll::apply(nullptr);
    check(true, "apply tolerates a null map");
  }

  {
    const QStringList managed = InstantScroll::managedKeys();
    const QStringList disabled = InstantScroll::disabledKeys();
    check(managed.size() == 4, "four settings are managed by the preset");
    check(disabled.size() == 19, "nineteen editors are unused in instant mode");
    QSet<QString> unique;
    for (const QString& key : disabled)
      unique.insert(key);
    check(unique.size() == disabled.size(),
          "the disabled editor list has no duplicates");
    for (const QString& key : managed)
      check(disabled.contains(key), "every managed key is also disabled");
  }

  return failures == 0 ? 0 : 1;
}
