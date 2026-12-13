// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "config_writer.h"

#include <cstdint>
#include <string>
#include <toml++/toml.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStringList>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{

constexpr qint64 MaximumConfigSize = 2 * 1024 * 1024;

QString errorText(const QString& message)
{
  return QStringLiteral("smooth-scroll-config-helper: %1").arg(message);
}

bool readSourceFile(const QString& path, qint64 requiredOwner, QByteArray* content, QString* error)
{
  const int descriptor = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (descriptor < 0)
  {
    if (error)
      *error = errorText(QStringLiteral("cannot open the temporary configuration file."));
    return false;
  }

  struct stat status
  {
  };
  if (::fstat(descriptor, &status) != 0 || !S_ISREG(status.st_mode))
  {
    ::close(descriptor);
    if (error)
      *error = errorText(QStringLiteral("the temporary configuration is not a regular file."));
    return false;
  }
  if (status.st_uid != static_cast<uid_t>(requiredOwner))
  {
    ::close(descriptor);
    if (error)
      *error = errorText(QStringLiteral("the temporary configuration has an unexpected owner."));
    return false;
  }
  if (status.st_size <= 0 || status.st_size > MaximumConfigSize)
  {
    ::close(descriptor);
    if (error)
      *error = errorText(QStringLiteral("the temporary configuration has an invalid size."));
    return false;
  }

  QFile file;
  if (!file.open(descriptor, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle))
  {
    ::close(descriptor);
    if (error)
      *error = errorText(QStringLiteral("cannot read the temporary configuration."));
    return false;
  }
  *content = file.readAll();
  if (content->size() != status.st_size)
  {
    if (error)
      *error = errorText(QStringLiteral("the temporary configuration changed while it was being read."));
    return false;
  }
  return true;
}

std::string deviceFilterError(const toml::table& root)
{
  if (!root.contains("device_filter_mode") && !root.contains("device_filter_rules"))
    return {};
  const auto mode = root["device_filter_mode"].value_exact<std::int64_t>();
  const auto* rules = root["device_filter_rules"].as_array();
  if ((mode != 0 && mode != 1) || !rules)
    return "Set device_filter_mode to 0 (deny) or 1 (allow) and supply a device_filter_rules array";
  if (mode == 1 && rules->empty())
    return "Allow mode requires at least one rule in device_filter_rules";

  for (std::size_t i = 0; i < rules->size(); ++i)
  {
    const auto* rule = (*rules)[i].as_table();
    if (rule)
    {
      const auto name = (*rule)["name"].value<std::string>();
      const auto vendor = (*rule)["vendor_id"].value_exact<std::int64_t>();
      const auto product = (*rule)["product_id"].value_exact<std::int64_t>();
      const bool hasIds = rule->contains("vendor_id") || rule->contains("product_id");
      const bool validIds = vendor && product && *vendor >= 0 && *vendor <= 0xffff && *product >= 0 && *product <= 0xffff;
      const std::size_t expected = (name ? 1 : 0) + (hasIds ? 2 : 0);
      if (expected && rule->size() == expected && (!name || !name->empty()) && (!hasIds || validIds))
        continue;
    }
    return "Invalid device_filter_rules[" + std::to_string(i) +
           "]: use a nonempty name, a 16-bit vendor_id/product_id pair, or both";
  }
  return {};
}

bool validateConfig(const QByteArray& content, QString* error)
{
  const QString text = QString::fromUtf8(content);
  if (!text.contains(QStringLiteral("@config_version:")))
  {
    if (error)
      *error = errorText(QStringLiteral("the configuration is missing @config_version."));
    return false;
  }

  try
  {
    const toml::table table = toml::parse(std::string_view(content.constData(), content.size()));
    const auto filterError = deviceFilterError(table);
    if (!filterError.empty())
    {
      if (error)
        *error = errorText(QString::fromStdString(filterError));
      return false;
    }
    if (!table.contains("device_event_debounce_milliseconds"))
    {
      if (error)
        *error = errorText(QStringLiteral("the configuration is missing device_event_debounce_milliseconds."));
      return false;
    }
    if (!table["device_event_debounce_milliseconds"].is_integer())
    {
      if (error)
        *error = errorText(QStringLiteral("device_event_debounce_milliseconds must be an integer."));
      return false;
    }
    if (const toml::node* profiles = table.get("profiles"))
    {
      if (!profiles->is_array())
      {
        if (error)
          *error = errorText(QStringLiteral("profiles must be an array of tables."));
        return false;
      }
      for (const toml::node& entry : *profiles->as_array())
      {
        if (!entry.is_table())
        {
          if (error)
            *error = errorText(QStringLiteral("every profiles entry must be a table."));
          return false;
        }
      }
    }
  }
  catch (const toml::parse_error& parseError)
  {
    if (error)
      *error = errorText(QStringLiteral("the configuration is not valid TOML: %1")
                             .arg(QString::fromUtf8(parseError.description().data(),
                                                    static_cast<int>(parseError.description().size()))));
    return false;
  }
  return true;
}

bool targetIsAllowed(const QString& target, QString* error)
{
  const QFileInfo info(target);
  if (info.isSymLink())
  {
    if (error)
      *error = errorText(QStringLiteral("the configuration target must not be a symbolic link."));
    return false;
  }
  if (!info.absoluteDir().exists())
  {
    if (error)
      *error = errorText(QStringLiteral("the configuration directory does not exist."));
    return false;
  }
  return true;
}

}  // namespace

int main(int argc, char** argv)
{
  QCoreApplication application(argc, argv);
  QCoreApplication::setApplicationName(QStringLiteral("smooth-scroll-config-helper"));

  QStringList arguments = QCoreApplication::arguments();
  arguments.removeFirst();

  if (arguments == QStringList{QStringLiteral("--version")})
  {
    QTextStream(stdout) << "smooth-scroll-config-helper 1.0\n";
    return 0;
  }

  if (arguments.size() < 2 || arguments.at(0) != QStringLiteral("write"))
  {
    QTextStream(stderr) << errorText(QStringLiteral("usage: write <file> [--target <file>]")) << '\n';
    return 2;
  }

  const QString installedTarget = QStringLiteral("/etc/smooth-scroll/smooth-scroll.toml");
  QString target = ::geteuid() == 0 ? installedTarget : SmoothScrollSettings::configFilePath();
  if (arguments.size() == 4 && arguments.at(2) == QStringLiteral("--target"))
    target = arguments.at(3);
  else if (arguments.size() != 2)
  {
    QTextStream(stderr) << errorText(QStringLiteral("invalid arguments.")) << '\n';
    return 2;
  }

  // The KCM never passes --target: under pkexec the helper must only write the installed
  // configuration. The testing override remains for direct root runs only, so a pkexec
  // invocation cannot be steered at another file even when the environment survives.
  if (target != installedTarget &&
      ::geteuid() == 0 &&
      (qEnvironmentVariableIsSet("PKEXEC_UID") ||
       qEnvironmentVariableIntValue("SMOOTH_SCROLL_CONFIG_TESTING") != 1))
  {
    QTextStream(stderr) << errorText(QStringLiteral("a custom target is only accepted for testing.")) << '\n';
    return 2;
  }

  qint64 owner = static_cast<qint64>(::geteuid());
  if (qEnvironmentVariableIsSet("PKEXEC_UID"))
  {
    bool ok = false;
    const qint64 pkexecUid = qEnvironmentVariable("PKEXEC_UID").toLongLong(&ok);
    if (!ok || pkexecUid < 0)
    {
      QTextStream(stderr) << errorText(QStringLiteral("PKEXEC_UID is invalid.")) << '\n';
      return 1;
    }
    owner = pkexecUid;
  }

  QString error;
  if (!targetIsAllowed(target, &error))
  {
    QTextStream(stderr) << error << '\n';
    return 1;
  }

  QByteArray content;
  if (!readSourceFile(QFileInfo(arguments.at(1)).absoluteFilePath(), owner, &content, &error))
  {
    QTextStream(stderr) << error << '\n';
    return 1;
  }
  if (!validateConfig(content, &error))
  {
    QTextStream(stderr) << error << '\n';
    return 1;
  }
  if (!SmoothScrollSettings::writeConfigFile(target, QString::fromUtf8(content), &error))
  {
    QTextStream(stderr) << error << '\n';
    return 1;
  }

  QTextStream(stdout) << QStringLiteral("Configuration saved to %1.\n").arg(target);
  return 0;
}
