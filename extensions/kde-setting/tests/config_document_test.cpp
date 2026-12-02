// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "config_document.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryFile>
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

QString resourceText()
{
  QFile file(QStringLiteral(":/config/smooth-scroll.toml"));
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    return {};
  return QString::fromUtf8(file.readAll());
}

}  // namespace

int main(int argc, char** argv)
{
  Q_INIT_RESOURCE(resources);
  QCoreApplication application(argc, argv);

  const QString text = resourceText();
  check(!text.isEmpty(), "embedded configuration is readable");

  ConfigDocument document;
  QString error;
  check(document.loadText(text, &error), "the configuration loads");
  check(error.isEmpty(), "loading does not report an error");
  check(document.serialize() == text, "serializing an unmodified document preserves the file");
  check(!document.isDirty(), "a freshly loaded document is clean");
  // 43 top-level settings plus the 7 fields of the compatibility profile.
  check(document.fields().size() >= 50, "all editable fields are discovered");
  check(document.groups().contains(QStringLiteral("device")), "the device group exists");
  check(document.groups().contains(QStringLiteral("advanced")), "the advanced group exists");
  check(document.profiles().size() == 1, "the compatibility profile is discovered");
  check(document.profiles().first().name == QStringLiteral("Compatibility"), "the profile name is parsed");
  check(document.metadataFor(QStringLiteral("damping")) != nullptr, "damping metadata exists");

  const QString legacyText = QStringLiteral("# @config_version: 11\n# @label-en: Ignored devices\n"
                                            "# @type: hid-device-list\n# @group: device\n"
                                            "ignored_devices = [{vendor_id=1, product_id=2}]\n"
                                            "# @label-en: Damping\n# @type: float\n# @group: scroll\ndamping = 4.0\n");
  ConfigDocument legacy;
  check(legacy.loadText(legacyText, &error), "a configuration with a retired device list loads");
  check(legacy.fieldsInGroup(QStringLiteral("device")).isEmpty(), "the retired list has no editable control");
  check(legacy.serialize() == legacyText, "the retired list is preserved verbatim");

  const auto damping = document.metadataFor(QStringLiteral("damping"));
  check(damping && damping->type == QStringLiteral("float"), "damping is a float");
  check(damping && damping->hasRange, "damping has a range");
  check(damping && !damping->labelEn.isEmpty(), "damping has an English label");
  const auto braking = document.metadataFor(QStringLiteral("max_reverse_scroll_braking_microseconds"));
  check(braking && braking->unit == QStringLiteral("us"), "the microsecond unit is parsed");

  int dampingIndex = -1;
  int wheelIndex = -1;
  for (int index = 0; index < document.fields().size(); ++index)
  {
    const Field& field = document.fields().at(index);
    if (field.profile < 0 && field.meta.key == QStringLiteral("damping"))
      dampingIndex = index;
    if (field.profile < 0 && field.meta.key == QStringLiteral("wheel_passthrough"))
      wheelIndex = index;
  }
  check(dampingIndex >= 0, "the damping field is editable");
  check(wheelIndex >= 0, "the wheel_passthrough field is editable");
  if (dampingIndex < 0)
    return 1;

  check(document.setValue(dampingIndex, 4.25), "damping accepts an in-range value");
  check(document.isDirty(), "the document becomes dirty after an edit");
  const QString edited = document.serialize();
  check(edited.contains(QStringLiteral("damping = 4.25")), "the changed value is serialized");
  check(edited.contains(QStringLiteral("# @label-en: Damping")), "annotations are preserved");
  check(edited.contains(QStringLiteral("[[profiles]]")), "profiles are preserved");

  check(!document.setValue(dampingIndex, 1000.0), "an out-of-range value is rejected");
  check(document.setDerivedValue(dampingIndex, 1000.0),
        "a derived value bypasses the editor range");
  check(document.serialize().contains(QStringLiteral("damping = 1000.0")),
        "the derived value is serialized");
  check(document.setValue(dampingIndex, 4.25), "an in-range value restores the field");
  int maximumIndex = -1;
  for (int index = 0; index < document.fields().size(); ++index)
  {
    const Field& field = document.fields().at(index);
    if (field.profile < 0 && field.meta.key == QStringLiteral("max_deceleration"))
      maximumIndex = index;
  }
  check(maximumIndex >= 0, "the maximum deceleration field exists");
  if (maximumIndex >= 0)
  {
    check(!document.setValue(maximumIndex, 15150000.0),
          "the instant deceleration exceeds the editor range");
    check(document.setDerivedValue(maximumIndex, 15150000.0),
          "the instant deceleration is accepted as a derived value");
    const QString derived = document.serialize();
    check(derived.contains(QStringLiteral("max_deceleration = 15150000.0")),
          "the instant deceleration is serialized");
    ConfigDocument derivedRoundTrip;
    check(derivedRoundTrip.loadText(derived, &error),
          "the instant deceleration survives a round trip");
    check(derivedRoundTrip.fields().at(maximumIndex).value.toDouble() == 15150000.0,
          "the instant deceleration is read back");
  }
  const int smoothIndex = [&] {
    for (int index = 0; index < document.fields().size(); ++index)
      if (document.fields().at(index).profile < 0 &&
          document.fields().at(index).meta.key == QStringLiteral("smooth_mode"))
        return index;
    return -1;
  }();
  check(smoothIndex >= 0, "smooth_mode exists");
  if (smoothIndex >= 0)
  {
    const Field& smooth = document.fields().at(smoothIndex);
    check(!smooth.meta.enumValues.isEmpty(), "smooth_mode has enum values");
    check(document.setValue(smoothIndex, smooth.meta.enumValues.first()), "a valid enum value is accepted");
    check(!document.setValue(smoothIndex, 9999), "an invalid enum value is rejected");
  }

  ConfigDocument broken;
  check(!broken.loadText(QStringLiteral("damping = 3.1\n"), &error), "a file without @config_version is rejected");
  check(!error.isEmpty(), "a rejected file has an error message");

  ConfigDocument roundTrip;
  check(roundTrip.loadText(edited, &error), "edited output can be loaded again");
  check(roundTrip.fields().at(dampingIndex).value.toDouble() == 4.25, "the edited value survives a round trip");
  check(roundTrip.sourcePath().isEmpty(), "loading from text does not claim a source path");

  QTemporaryFile file(QDir::tempPath() + QStringLiteral("/smooth-scroll-config-XXXXXX.toml"));
  check(file.open(), "a temporary configuration file can be created");
  if (file.isOpen())
  {
    file.write(text.toUtf8());
    file.flush();
    ConfigDocument fromFile;
    check(fromFile.loadFile(file.fileName(), &error), "the configuration can be loaded from a file");
    check(fromFile.sourcePath() == file.fileName(), "loading from a file records its source path");
  }

  if (failures == 0)
    QTextStream(stdout) << "config_document_test: OK\n";
  return failures == 0 ? 0 : 1;
}
