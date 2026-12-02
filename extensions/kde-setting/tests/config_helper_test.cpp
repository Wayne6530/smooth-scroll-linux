// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QTextStream>

#include <filesystem>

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

QString writeSource(const QString& path, const QByteArray& content)
{
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
    return {};
  file.write(content);
  file.close();
  return path;
}

QByteArray readFile(const QString& path)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    return {};
  return file.readAll();
}

int runHelper(const QString& helper, const QStringList& arguments, QByteArray* errors = nullptr)
{
  QProcess process;
  process.start(helper, arguments);
  if (!process.waitForStarted(5000))
  {
    if (errors)
      *errors = process.errorString().toUtf8();
    return -1;
  }
  if (!process.waitForFinished(30000))
  {
    process.kill();
    process.waitForFinished();
    return -1;
  }
  if (errors)
    *errors = process.readAllStandardError();
  return process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
}

}  // namespace

int main(int argc, char** argv)
{
  QCoreApplication application(argc, argv);
  const QStringList arguments = QCoreApplication::arguments();
  check(arguments.size() >= 2, "the helper path is provided");
  if (arguments.size() < 2)
    return 1;
  const QString helper = arguments.at(1);
  check(QFileInfo::exists(helper), "the helper exists");

  QTemporaryDir directory;
  check(directory.isValid(), "the temporary directory exists");
  if (!directory.isValid())
    return 1;

  const QString validSource = writeSource(
      directory.filePath(QStringLiteral("valid.toml")),
      "# @config_version: 11\ndevice_event_debounce_milliseconds = 4\n");
  const QString target = directory.filePath(QStringLiteral("output.toml"));
  QByteArray errors;
  int exitCode = runHelper(helper, {QStringLiteral("write"), validSource, QStringLiteral("--target"), target},
                           &errors);
  check(exitCode == 0, "a valid configuration is written");
  if (exitCode != 0)
    QTextStream(stderr) << errors << '\n';
  check(readFile(target).contains("device_event_debounce_milliseconds = 4"),
        "the target contains the written configuration");

  const QString invalidSource = writeSource(
      directory.filePath(QStringLiteral("invalid.toml")),
      "device_event_debounce_milliseconds = 4\n");
  const QString invalidTarget = directory.filePath(QStringLiteral("invalid-output.toml"));
  exitCode = runHelper(helper, {QStringLiteral("write"), invalidSource, QStringLiteral("--target"), invalidTarget},
                       &errors);
  check(exitCode != 0, "a configuration without @config_version is rejected");
  check(!QFileInfo::exists(invalidTarget), "a rejected configuration does not create a target");

  const QString brokenSource = writeSource(
      directory.filePath(QStringLiteral("broken.toml")),
      "# @config_version: 11\ndevice_event_debounce_milliseconds = [\n");
  exitCode = runHelper(helper, {QStringLiteral("write"), brokenSource, QStringLiteral("--target"),
                                directory.filePath(QStringLiteral("broken-output.toml"))},
                       &errors);
  check(exitCode != 0, "malformed TOML is rejected");

  const QByteArray header = "# @config_version: 12\ndevice_event_debounce_milliseconds = 4\n";
  const QByteArray original = readFile(target);
  for (const QByteArray& options : {QByteArray("device_filter_mode=1\ndevice_filter_rules=[]"),
                                    QByteArray("device_filter_mode=0\ndevice_filter_rules=[{vendor_id=0}]")})
  {
    const auto source = writeSource(directory.filePath(QStringLiteral("filter.toml")), header + options);
    check(runHelper(helper, {QStringLiteral("write"), source, QStringLiteral("--target"), target}) != 0,
          "the helper rejects invalid filter configurations");
    check(readFile(target) == original, "a rejected filter leaves the previous configuration intact");
  }
  const QString symlinkSource = directory.filePath(QStringLiteral("symlink.toml"));
  std::error_code symlinkError;
  std::filesystem::create_symlink(std::filesystem::path(validSource.toStdString()),
                                  std::filesystem::path(symlinkSource.toStdString()), symlinkError);
  check(!symlinkError, "the symlink test file is created");
  exitCode = runHelper(helper, {QStringLiteral("write"), symlinkSource, QStringLiteral("--target"),
                                directory.filePath(QStringLiteral("symlink-output.toml"))},
                       &errors);
  check(exitCode != 0, "a symbolic-link source is rejected");

  const QString version = QString::fromUtf8(
      [&] {
        QProcess process;
        process.start(helper, {QStringLiteral("--version")});
        process.waitForFinished(10000);
        return process.readAllStandardOutput();
      }());
  check(version.contains(QStringLiteral("smooth-scroll-config-helper")), "the helper reports its version");

  if (failures == 0)
    QTextStream(stdout) << "config_helper_test: OK\n";
  return failures == 0 ? 0 : 1;
}
