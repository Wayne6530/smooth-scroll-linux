// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "service_state.h"

#include <QCoreApplication>
#include <QTextStream>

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

}  // namespace

int main(int argc, char** argv)
{
  QCoreApplication application(argc, argv);

  check(serviceStateFromActiveState(QStringLiteral("active"), true) == ServiceState::Running, "active is running");
  check(serviceStateFromActiveState(QStringLiteral("activating"), true) == ServiceState::Running,
        "activating is running");
  check(serviceStateFromActiveState(QStringLiteral("reloading"), true) == ServiceState::Running,
        "reloading is running");
  check(serviceStateFromActiveState(QStringLiteral("inactive"), true) == ServiceState::Stopped,
        "inactive is stopped");
  check(serviceStateFromActiveState(QStringLiteral("failed"), true) == ServiceState::Stopped, "failed is stopped");
  check(serviceStateFromActiveState(QStringLiteral("inactive"), false) == ServiceState::NotInstalled,
        "a missing unit is not installed");
  check(serviceStateFromActiveState(QStringLiteral("unknown-state"), true) == ServiceState::Unknown,
        "unknown states stay unknown");

  check(isAuthorizationError(QStringLiteral("org.freedesktop.DBus.Error.AccessDenied")),
        "access denied is an authorization error");
  check(isAuthorizationError(QStringLiteral("org.freedesktop.DBus.Error.InteractiveAuthorizationRequired")),
        "interactive authorization is an authorization error");
  check(isAuthorizationError(QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed")),
        "PolicyKit failure is an authorization error");
  check(isAuthorizationError(QStringLiteral("org.freedesktop.systemd1.NotAuthorized")),
        "systemd not authorized is an authorization error");
  check(!isAuthorizationError(QStringLiteral("org.freedesktop.systemd1.NoSuchUnit")),
        "a missing unit is not an authorization error");

  check(isMissingUnitError(QStringLiteral("org.freedesktop.systemd1.NoSuchUnit")),
        "NoSuchUnit identifies a missing unit");
  check(isMissingUnitError(QStringLiteral("org.freedesktop.DBus.Error.FileNotFound")),
        "FileNotFound identifies a missing unit");
  check(!isMissingUnitError(QStringLiteral("org.freedesktop.DBus.Error.AccessDenied")),
        "access denied is not a missing unit");

  if (failures == 0)
    QTextStream(stdout) << "service_state_test: OK\n";
  return failures == 0 ? 0 : 1;
}
