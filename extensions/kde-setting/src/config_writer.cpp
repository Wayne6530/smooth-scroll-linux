// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "config_writer.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryFile>

#ifndef SMOOTH_SCROLL_CONFIG_HELPER
#define SMOOTH_SCROLL_CONFIG_HELPER "/usr/libexec/smooth-scroll-config-helper"
#endif

namespace SmoothScrollSettings
{

QString configFilePath()
{
  const QString overridePath = qEnvironmentVariable("SMOOTH_SCROLL_CONFIG");
  if (!overridePath.isEmpty())
    return overridePath;
  return QStringLiteral("/etc/smooth-scroll/smooth-scroll.toml");
}

QString configHelperPath()
{
  const QString overridePath = qEnvironmentVariable("SMOOTH_SCROLL_CONFIG_HELPER");
  if (!overridePath.isEmpty())
    return overridePath;
  return QStringLiteral(SMOOTH_SCROLL_CONFIG_HELPER);
}

bool writeConfigFile(const QString& path, const QString& content, QString* error)
{
  const QFileInfo target(path);
  const QDir directory = target.absoluteDir();
  if (!directory.exists())
  {
    if (error)
      *error = QStringLiteral("The directory %1 does not exist.").arg(directory.absolutePath());
    return false;
  }

  if (target.exists())
  {
    const QString backup = path + QStringLiteral(".bak");
    QFile::remove(backup);
    if (!QFile::copy(path, backup))
    {
      if (error)
        *error = QStringLiteral("Could not create a backup at %1.").arg(backup);
      return false;
    }
  }

  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
  {
    if (error)
      *error = QStringLiteral("Could not open %1 for writing: %2").arg(path, file.errorString());
    return false;
  }
  if (file.write(content.toUtf8()) < 0)
  {
    if (error)
      *error = QStringLiteral("Could not write %1: %2").arg(path, file.errorString());
    file.cancelWriting();
    return false;
  }
  if (!file.commit())
  {
    if (error)
      *error = QStringLiteral("Could not replace %1: %2").arg(path, file.errorString());
    return false;
  }

  if (target.exists())
    QFile::setPermissions(path, target.permissions());
  else
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                    QFileDevice::ReadGroup | QFileDevice::ReadOther);
  return true;
}

bool saveConfigWithPrivileges(const QString& path, const QString& content, QString* error)
{
  const QFileInfo info(path);
  const bool direct = qEnvironmentVariable("SMOOTH_SCROLL_CONFIG_WRITER") == QStringLiteral("direct") ||
                      info.isWritable();
  if (direct)
    return writeConfigFile(path, content, error);

  QTemporaryFile temporary(QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                               .filePath(QStringLiteral("smooth-scroll-config-XXXXXX.toml")));
  temporary.setAutoRemove(true);
  if (!temporary.open())
  {
    if (error)
      *error = QStringLiteral("Could not create a temporary configuration file.");
    return false;
  }
  temporary.write(content.toUtf8());
  temporary.flush();
  temporary.close();

  const QString helper = configHelperPath();
  if (!QFileInfo::exists(helper))
  {
    if (error)
      *error = QStringLiteral("The configuration helper is not installed. Reinstall the KDE settings module.");
    return false;
  }

  QProcess process;
  process.start(QStringLiteral("pkexec"), { helper, QStringLiteral("write"), temporary.fileName() });
  if (!process.waitForStarted(5000))
  {
    if (error)
      *error = QStringLiteral("Could not start pkexec: %1").arg(process.errorString());
    return false;
  }
  if (!process.waitForFinished(120000))
  {
    process.kill();
    process.waitForFinished();
    if (error)
      *error = QStringLiteral("Saving the configuration timed out.");
    return false;
  }
  if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
  {
    const QString details = QString::fromUtf8(process.readAllStandardError()).trimmed();
    if (error)
      *error = details.isEmpty()
                   ? QStringLiteral("Authorization was cancelled or the configuration helper failed.")
                   : details;
    return false;
  }
  return true;
}

}  // namespace SmoothScrollSettings
