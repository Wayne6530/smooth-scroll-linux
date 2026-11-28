// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "config_page.h"
#include "scroll_report.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QSpinBox>
#include <QTest>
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
  auto* accordion = page.findChild<QScrollArea*>(QStringLiteral("configAccordion"));
  check(accordion != nullptr, "the accordion scroll area exists");
  int sectionCount = 0;
  for (QPushButton* header : page.findChildren<QPushButton*>())
  {
    if (header->objectName().startsWith(QStringLiteral("sectionHeader_")))
      ++sectionCount;
  }
  check(sectionCount >= 7, "groups and profiles have accordion headers");
  auto* scrollHeader = page.findChild<QPushButton*>(QStringLiteral("sectionHeader_scroll"));
  auto* deviceHeader = page.findChild<QPushButton*>(QStringLiteral("sectionHeader_device"));
  auto* scrollContent = page.findChild<QWidget*>(QStringLiteral("sectionContent_scroll"));
  auto* deviceContent = page.findChild<QWidget*>(QStringLiteral("sectionContent_device"));
  check(scrollHeader && scrollHeader->isChecked(), "Scrolling is expanded by default");
  check(scrollContent && !scrollContent->isHidden(), "the Scrolling fields are visible");
  check(deviceHeader && !deviceHeader->isChecked(), "other groups start collapsed");
  check(deviceContent && deviceContent->isHidden(), "collapsed fields stay hidden");
  if (scrollHeader)
  {
    scrollHeader->click();
    check(scrollContent->isHidden(), "clicking a header collapses the section");
    scrollHeader->click();
    check(!scrollContent->isHidden(), "clicking the header again expands it");
    check(scrollHeader->focusPolicy() != Qt::NoFocus, "accordion headers are keyboard focusable");
    scrollHeader->setFocus();
    QTest::keyClick(scrollHeader, Qt::Key_Space);
    check(scrollContent->isHidden(), "Space collapses a focused header");
    QTest::keyClick(scrollHeader, Qt::Key_Space);
    check(!scrollContent->isHidden(), "Space expands the focused header again");
  }
  check(accordion && accordion->horizontalScrollBarPolicy() == Qt::ScrollBarAlwaysOff,
        "the accordion does not show a horizontal scrollbar");
  auto* report = page.findChild<ScrollReportWidget*>(QStringLiteral("scrollReport"));
  check(report != nullptr, "the native scroll report exists");
  page.resize(594, 446);
  page.show();
  QTest::qWait(60);
  auto* reportScroll = page.findChild<QScrollArea*>(QStringLiteral("reportScroll"));
  check(reportScroll && reportScroll->verticalScrollBar()->maximum() > 0,
        "the report scrolls internally at 594x446");
  if (report)
  {
    QTest::qWait(140);
    check(report->hasData(), "the report is populated from the loaded configuration");
    check(report->hasDefaultData(), "the report has a default overlay");
  }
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

  const auto checkButtonCombo = [&page](const char* objectName, const QString& code) {
    auto* combo = page.findChild<QComboBox*>(QString::fromLatin1(objectName));
    check(combo != nullptr, "a pointer-button field uses a combo box");
    if (!combo)
      return;
    check(combo->count() == 6, "a pointer-button combo lists the six documented choices");
    check(combo->currentText() != code, "a pointer-button choice is not shown as a bare number");
    check(combo->currentText().contains(code), "a pointer-button choice keeps its raw code");
    check(combo->itemText(1) != QStringLiteral("272"),
          "the left-button choice is not shown as a bare number");
    check(combo->itemText(1).contains(QStringLiteral("272")),
          "the left-button choice keeps its raw code");
  };
  checkButtonCombo("editor_free_spin_button", QStringLiteral("273"));
  checkButtonCombo("editor_drag_view_button", QStringLiteral("274"));
  checkButtonCombo("editor_auto_scroll_button", QStringLiteral("0"));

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
    check(dampingLayout->count() == 2, "a slider row keeps its label and control");
    check(dampingLayout->itemAt(1)->widget() != nullptr && dampingLayout->stretch(1) >= 2,
          "a slider row gives the remaining width to its control");
  }

  int fieldCount = 0;
  for (QWidget* widget : page.findChildren<QWidget*>())
  {
    if (widget->objectName().startsWith(QStringLiteral("field_")))
      ++fieldCount;
  }
  check(fieldCount == 50, "all fifty annotated fields survive the accordion migration");

  auto* help = page.findChild<QToolButton*>(QStringLiteral("help_damping"));
  check(help && !help->toolTip().isEmpty(), "the damping help button carries the description");
  auto* unit = page.findChild<QLabel*>(QStringLiteral("unit_max_reverse_scroll_braking_microseconds"));
  check(unit && unit->text() == QStringLiteral("us"), "the unit suffix is shown");

  auto* reportDuration = report ? report->findChild<QLabel*>(QStringLiteral("reportDurationValue"))
                                : nullptr;
  const QString reportDurationBefore = reportDuration ? reportDuration->text() : QString();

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
    QTest::qWait(140);
    check(reportDuration && reportDuration->text() != reportDurationBefore,
          "editing a field updates the report before Apply");
    check(page.isDirty(), "editing a value marks the page dirty");
    check(page.save(), "the page saves the configuration");
    check(!page.isDirty(), "the page is clean after a successful save");
    QTest::qWait(140);
    check(report && report->hasData(), "the report survives a successful save");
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
