// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>

#ifndef KCM_JSON_PATH
#define KCM_JSON_PATH "kcm_smooth_scroll.json"
#endif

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
  QFile file(QString::fromUtf8(KCM_JSON_PATH));
  check(file.open(QIODevice::ReadOnly | QIODevice::Text), "the KCM metadata is readable");
  if (!file.isOpen())
    return 1;
  QJsonParseError parseError;
  const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
  check(parseError.error == QJsonParseError::NoError, "the KCM metadata is valid JSON");
  check(document.isObject(), "the KCM metadata is an object");
  const QJsonObject object = document.object();
  const QJsonObject plugin = object.value(QStringLiteral("KPlugin")).toObject();
  check(!plugin.isEmpty(), "the KPlugin section exists");

  check(plugin.value(QStringLiteral("Name")).toString() == QStringLiteral("Smooth Scroll"),
        "the English name is Smooth Scroll");
  check(plugin.value(QStringLiteral("Name[zh_CN]")).toString() == QStringLiteral("鼠标滚动"),
        "the Chinese name is 鼠标滚动");
  check(plugin.value(QStringLiteral("Icon")).toString() == QStringLiteral("preferences-desktop-mouse"),
        "the icon matches the Mouse KCM");
  check(object.value(QStringLiteral("X-KDE-System-Settings-Parent-Category")).toString() ==
            QStringLiteral("pointing-devices"),
        "the KCM is placed under Mouse & Touchpad");
  check(!plugin.contains(QStringLiteral("Category")),
        "the KCM does not set a conflicting KPlugin category");
  check(object.value(QStringLiteral("X-KDE-Weight")).toInt() > 0, "the KCM has a weight");
  check(!object.contains(QStringLiteral("Id")) && !plugin.contains(QStringLiteral("Id")),
        "the KCM id comes from the file name");
  check(!plugin.value(QStringLiteral("Description")).toString().isEmpty(), "the description is set");
  check(!plugin.value(QStringLiteral("Description[zh_CN]")).toString().isEmpty(),
        "the Chinese description is set");

  if (failures == 0)
    QTextStream(stdout) << "kcm_metadata_test: OK\n";
  return failures == 0 ? 0 : 1;
}
