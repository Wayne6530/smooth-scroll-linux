// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

#include <QString>

namespace SmoothScrollSettings
{

enum class ServiceState
{
  Unknown,
  Running,
  Stopped,
  NotInstalled,
  PermissionDenied,
};

inline ServiceState serviceStateFromActiveState(const QString& activeState, bool unitExists)
{
  if (!unitExists)
    return ServiceState::NotInstalled;
  if (activeState == QStringLiteral("active") || activeState == QStringLiteral("activating") ||
      activeState == QStringLiteral("reloading"))
    return ServiceState::Running;
  if (activeState == QStringLiteral("inactive") || activeState == QStringLiteral("failed") ||
      activeState == QStringLiteral("deactivating") || activeState == QStringLiteral("maintenance"))
    return ServiceState::Stopped;
  return ServiceState::Unknown;
}

inline bool isAuthorizationError(const QString& name)
{
  return name == QStringLiteral("org.freedesktop.DBus.Error.AccessDenied") ||
         name == QStringLiteral("org.freedesktop.DBus.Error.InteractiveAuthorizationRequired") ||
         name == QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed") ||
         name == QStringLiteral("org.freedesktop.systemd1.NotAuthorized");
}

inline bool isMissingUnitError(const QString& name)
{
  return name == QStringLiteral("org.freedesktop.systemd1.NoSuchUnit") ||
         name == QStringLiteral("org.freedesktop.DBus.Error.FileNotFound");
}

}  // namespace SmoothScrollSettings
