// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "config_page.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QToolButton>
#include <QTemporaryDir>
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
  QApplication application(argc, argv);

  QTemporaryDir directory;
  check(directory.isValid(), "temporary directory exists");
  if (!directory.isValid())
    return 1;
  const QString path = directory.filePath(QStringLiteral("smooth-scroll.toml"));
  {
    QFile file(path);
    check(file.open(QIODevice::WriteOnly | QIODevice::Text), "temporary configuration is writable");
    file.write(resourceText().toUtf8());
  }
  qputenv("SMOOTH_SCROLL_CONFIG", path.toUtf8());
  qputenv("SMOOTH_SCROLL_CONFIG_WRITER", "direct");

  ConfigPage page;
  check(page.load(), "the page loads the configuration");
  check(!page.isDirty(), "the page starts clean");
  check(page.findChild<QListWidget*>(QStringLiteral("configSections")) != nullptr, "the section list exists");
  auto* sections = page.findChild<QListWidget*>(QStringLiteral("configSections"));
  check(sections && sections->count() >= 7, "groups and profiles are listed");
  const QList<QScrollArea*> areas = page.findChildren<QScrollArea*>();
  check(!areas.isEmpty(), "configuration pages use scroll areas");
  bool horizontalBarsHidden = true;
  for (QScrollArea* area : areas)
    horizontalBarsHidden = horizontalBarsHidden
                              && area->horizontalScrollBarPolicy() == Qt::ScrollBarAlwaysOff;
  check(horizontalBarsHidden, "configuration pages do not show horizontal scrollbars");
  check(page.findChild<QCheckBox*>(QStringLiteral("editor_wheel_passthrough")) != nullptr,
        "the wheel passthrough checkbox exists");
  auto* wheel = page.findChild<QCheckBox*>(QStringLiteral("editor_wheel_passthrough"));
  auto* smooth = page.findChild<QComboBox*>(QStringLiteral("editor_smooth_mode"));
  check(wheel && smooth, "dependent widgets exist");
  if (!wheel || !smooth)
    return 1;
  check(smooth->isEnabled(), "smooth mode starts enabled");
  wheel->setChecked(true);
  check(!smooth->isEnabled(), "smooth mode is disabled when wheel passthrough is enabled");
  wheel->setChecked(false);
  check(smooth->isEnabled(), "smooth mode is enabled again when passthrough is off");

  for (const QString& rowName : {QStringLiteral("field_wheel_passthrough"),
                                  QStringLiteral("field_damping")})
  {
    auto* row = page.findChild<QWidget*>(rowName);
    auto* rowLayout = row ? qobject_cast<QHBoxLayout*>(row->layout()) : nullptr;
    auto* label = row ? row->findChild<QLabel*>() : nullptr;
    check(rowLayout != nullptr, "a field row has a horizontal layout");
    if (rowLayout)
      check(rowLayout->itemAt(0)->alignment().testFlag(Qt::AlignTop),
            "field labels are top-aligned regardless of control height");
    check(label && label->alignment().testFlag(Qt::AlignTop),
          "field label text is top-aligned within its label widget");
  }

  auto* dampingRow = page.findChild<QWidget*>(QStringLiteral("field_damping"));
  auto* dampingLayout = dampingRow ? qobject_cast<QHBoxLayout*>(dampingRow->layout()) : nullptr;
  check(dampingLayout != nullptr, "the damping field row has a horizontal layout");
  if (dampingLayout)
  {
    check(dampingLayout->count() == 3, "a slider row keeps its label, spacer and control");
    check(dampingLayout->itemAt(1)->spacerItem() != nullptr,
          "a slider row reserves stretch before its control");
  }

  auto* help = page.findChild<QToolButton*>(QStringLiteral("help_damping"));
  check(help && !help->toolTip().isEmpty(), "the damping help button carries the description");
  auto* unit = page.findChild<QLabel*>(QStringLiteral("unit_max_reverse_scroll_braking_microseconds"));
  check(unit && unit->text() == QStringLiteral("us"), "the unit suffix is shown");

  auto* damping = page.findChild<QDoubleSpinBox*>(QStringLiteral("editor_damping"));
  check(damping != nullptr, "the damping editor exists");
  auto* slider = page.findChild<QSlider*>(QStringLiteral("slider_damping"));
  check(slider != nullptr, "the damping slider exists");
  if (damping && slider)
  {
    slider->setValue(slider->maximum());
    check(qAbs(damping->value() - 20.0) < 0.001, "the slider updates the spin box");
    damping->setValue(4.25);
    check(qAbs(slider->value() - 213) <= 1, "the spin box updates the slider");
    check(page.isDirty(), "editing a value marks the page dirty");
    check(page.save(), "the page saves the configuration");
    check(!page.isDirty(), "the page is clean after a successful save");
    QFile file(path);
    check(file.open(QIODevice::ReadOnly | QIODevice::Text), "the saved file is readable");
    const QString saved = QString::fromUtf8(file.readAll());
    check(saved.contains(QStringLiteral("damping = 4.25")), "the edited value is saved");
    check(saved.contains(QStringLiteral("# @label-en: Damping")), "comments survive the save");
    check(!page.statusMessage().isEmpty(), "the page reports a save status");
  }

  ConfigPage invalid;
  QFile invalidFile(path);
  check(invalidFile.open(QIODevice::WriteOnly | QIODevice::Text), "the invalid test file is writable");
  invalidFile.write("not a smooth scroll file\n");
  invalidFile.close();
  check(!invalid.load(), "an invalid configuration is rejected");
  invalid.defaults();
  check(invalid.isDirty(), "restoring defaults after a load failure marks the page dirty");
  check(invalid.findChild<QDoubleSpinBox*>(QStringLiteral("editor_damping")) != nullptr,
        "restoring defaults rebuilds the editors");
  check(invalid.save(), "defaults can replace an invalid configuration");
  QFile repaired(path);
  check(repaired.open(QIODevice::ReadOnly | QIODevice::Text), "the repaired file is readable");
  const QString repairedText = QString::fromUtf8(repaired.readAll());
  check(repairedText.contains(QStringLiteral("@config_version:")), "the repaired file is a real configuration");

  if (failures == 0)
    QTextStream(stdout) << "config_page_test: OK\n";
  return failures == 0 ? 0 : 1;
}
