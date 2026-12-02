// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "config_page.h"
#include "key_binding_edit.h"
#include "key_code.h"
#include "live_scroll.h"
#include "scroll_report.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QListView>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QTest>
#include <QToolButton>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextLayout>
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
  qputenv("SMOOTH_SCROLL_SHM",
          directory.filePath(QStringLiteral("smooth-scroll-live-ipc")).toUtf8());

  check(evdevKeyCodeFromScanCode(50, KeyCodeSource::X11) == 42,
        "X11 key code 50 is evdev 42 (Left Shift)");
  check(evdevKeyCodeFromScanCode(37, KeyCodeSource::X11) == 29,
        "X11 key code 37 is evdev 29 (Left Ctrl)");
  check(evdevKeyCodeFromScanCode(133, KeyCodeSource::X11) == 125,
        "X11 key code 133 is evdev 125 (Left Meta)");
  check(evdevKeyCodeFromScanCode(42, KeyCodeSource::Evdev) == 42,
        "a Wayland scan code is already an evdev code");
  check(evdevKeyCodeFromScanCode(0, KeyCodeSource::Evdev) == 0,
        "a missing scan code is rejected");
  check(evdevKeyCodeForQtKey(Qt::Key_Shift) == 42,
        "the Qt key fallback maps Shift to evdev 42");
  check(evdevKeyCodeForQtKey(Qt::Key_Control) == 29,
        "the Qt key fallback maps Control to evdev 29");
  check(evdevKeyCodeForQtKey(Qt::Key_Meta) == 125,
        "the Qt key fallback maps Meta to evdev 125");

  ConfigPage page;
  check(page.load(), "the page loads the configuration");
  check(!page.isDirty(), "the page starts clean");
  auto* filterMode = page.findChild<QComboBox*>(QStringLiteral("editor_device_filter_mode"));
  auto* rules = page.findChild<QPlainTextEdit*>(QStringLiteral("editor_device_filter_rules"));
  check(filterMode && rules, "the device filter has both a mode and an editable rule list");
  if (!filterMode || !rules)
    return 1;
  filterMode->setCurrentIndex(filterMode->findData(1));
  check(!page.save(), "an empty allow list cannot be applied");
  rules->setPlainText(QStringLiteral("[{vendor_id=0x046d}]"));
  check(!page.save(), "an incomplete ID pair cannot be applied");
  rules->setPlainText(QStringLiteral("[]\nother_key=true"));
  check(!page.save(), "the rule editor accepts only an array value");
  const QString ruleText = QStringLiteral("[\n {vendor_id=0,product_id=0}, # ID pair\n"
                                          " {name='热键🖱 ]#'},\n"
                                          " {vendor_id=1,product_id=2,name='Keyboard'},\n]");
  rules->setPlainText(ruleText);
  check(page.save(), "all three rule formats can be applied together");
  check(rules->toPlainText() == ruleText, "the saved multiline rules reload in the editor");
  rules->setPlainText(QStringLiteral("[{name='修改🖱'}]"));
  check(page.save(), "multiline rules can be replaced with one line");
  check(rules->toPlainText() == QStringLiteral("[{name='修改🖱'}]"), "Unicode rule text round-trips");
  filterMode->setCurrentIndex(filterMode->findData(0));
  rules->setPlainText(QStringLiteral("[]"));
  check(page.save(), "an empty deny list can be saved after shrinking multiline rules");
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
  auto* splitter = page.findChild<QSplitter*>(QStringLiteral("configSplitter"));
  check(splitter && splitter->count() == 3, "the configuration splits into three panes");
  auto* livePane = page.findChild<LiveScrollPane*>(QStringLiteral("liveTestPane"));
  check(livePane != nullptr, "the live scroll pane exists");
  auto* liveToggle = page.findChild<QToolButton*>(QStringLiteral("toggleLiveTest"));
  auto* liveList = page.findChild<QListView*>(QStringLiteral("liveTestList"));
  auto* liveCount = page.findChild<QLabel*>(QStringLiteral("liveTestCount"));
  auto* liveState = page.findChild<QLabel*>(QStringLiteral("liveTestState"));
  check(liveList != nullptr, "the live list exists");
  if (livePane && liveToggle)
  {
    check(!liveToggle->isChecked(), "the live pane starts collapsed at 594x446");
    check(livePane->isHidden(), "the live pane yields the baseline width to the original panes");
    check(accordion && accordion->width() >= 300,
          "the accordion keeps its content width at 594x446");
    check(livePane->minimumWidth() == 130, "the live pane keeps a compact minimum width");
    liveToggle->click();
    QTest::qWait(60);
    check(liveToggle->isChecked(), "the live pane expands on demand");
    check(!livePane->isHidden(), "the expanded live pane is visible");
    check(livePane->width() >= livePane->minimumWidth(),
          "the expanded live pane keeps a usable width");
    check(accordion && accordion->width() >= 300,
          "expanding the live pane does not squeeze the accordion");
    check(liveState && !liveState->text().isEmpty(), "the live list reports its source state");
    check(!livePane->isOnline(), "the live list stays offline without a daemon");
    check(liveList && liveList->model() && liveList->model()->rowCount() == 0,
          "the live list starts empty");
    check(liveCount && liveCount->text().endsWith(QStringLiteral("/ 2000")),
          "the live list reports its row bound");
    liveToggle->click();
    check(livePane->isHidden(), "the live pane collapses when asked");
  }
  if (splitter && livePane && liveToggle)
  {
    page.resize(1000, 760);
    QTest::qWait(60);
    check(liveToggle->isChecked(), "the live pane expands automatically at 1000x760");
    check(!livePane->isHidden(), "the live pane is visible at 1000x760");
    const QList<int> wideSizes = splitter->sizes();
    check(wideSizes.size() == 3 && wideSizes.at(0) > 0 && wideSizes.at(1) > 0
              && wideSizes.at(2) > 0,
          "all three panes keep a width at 1000x760");
    check(accordion && accordion->width() >= 300,
          "the accordion reaches its preferred width at 1000x760");
    check(livePane->width() >= 160, "the live pane gets room at 1000x760");

    page.resize(594, 446);
    QTest::qWait(60);
    check(!liveToggle->isChecked(), "shrinking back to 594x446 collapses the live pane");
    check(livePane->isHidden(), "the collapsed live pane restores the two-pane layout");
    check(accordion && accordion->width() >= 300,
          "the accordion keeps its width after collapsing");
  }
  check(page.findChild<QCheckBox*>(QStringLiteral("editor_wheel_passthrough")) != nullptr,
        "the wheel passthrough checkbox exists");
  check(page.findChild<QCheckBox*>(QStringLiteral("editor_profile0_wheel_passthrough")) == nullptr,
        "the profile does not repeat the wheel passthrough checkbox");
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
    auto* dampingControl = dampingLayout->itemAt(1)->widget();
    check(dampingControl != nullptr && dampingLayout->stretch(1) >= 2,
          "a slider row gives the remaining width to its control");
    check(dampingControl != nullptr && dampingControl->maximumWidth() > 440,
          "a slider row is no longer capped, so it cannot be centred by a cap");
  }

  int fieldCount = 0;
  for (QWidget* widget : page.findChildren<QWidget*>())
  {
    if (widget->objectName().startsWith(QStringLiteral("field_")))
      ++fieldCount;
  }
  // 44 top-level fields plus the profile name; the six profile keys that repeat
  // a top-level setting are not rendered a second time.
  check(fieldCount == 45, "every configured field is rendered exactly once");

  // Every field row has to share one left edge: the control column starts right
  // after the fixed-width label column. Slider rows used to be capped at 440 px
  // and centred once their row grew wider than that, which is the wide-layout
  // regression this block pins down.
  const auto checkControlLeftEdges = [&page]() {
    int rows = 0;
    int referenceLeft = -1;
    QString referenceName;
    for (QWidget* row : page.findChildren<QWidget*>())
    {
      if (!row->objectName().startsWith(QStringLiteral("field_")) || row->isHidden())
        continue;
      auto* rowLayout = qobject_cast<QHBoxLayout*>(row->layout());
      if (!rowLayout || rowLayout->count() < 2)
        continue;
      QWidget* labelWidget = rowLayout->itemAt(0)->widget();
      QWidget* control = rowLayout->itemAt(1)->widget();
      if (!labelWidget || !control)
        continue;
      ++rows;
      const int expectedLeft = labelWidget->width() + rowLayout->spacing();
      if (control->x() != expectedLeft)
      {
        QTextStream(stderr) << "FAIL: " << row->objectName() << " control starts at "
                            << control->x() << " instead of " << expectedLeft << '\n';
        ++failures;
      }
      if (referenceLeft < 0)
      {
        referenceLeft = control->x();
        referenceName = row->objectName();
      }
      else if (control->x() != referenceLeft)
      {
        QTextStream(stderr) << "FAIL: " << row->objectName() << " control starts at "
                            << control->x() << " while " << referenceName << " starts at "
                            << referenceLeft << '\n';
        ++failures;
      }
    }
    check(rows == 45, "every field row is measured against the shared left edge");
  };

  QList<QPushButton*> expandedHeaders;
  for (QPushButton* header : page.findChildren<QPushButton*>())
  {
    if (header->objectName().startsWith(QStringLiteral("sectionHeader_")) && header->isChecked())
      expandedHeaders.append(header);
  }
  for (QPushButton* header : page.findChildren<QPushButton*>())
  {
    if (header->objectName().startsWith(QStringLiteral("sectionHeader_")) && !header->isChecked())
      header->click();
  }
  QTest::qWait(60);
  for (const QSize& size : {QSize(594, 446), QSize(1000, 760), QSize(1400, 900)})
  {
    page.resize(size);
    QTest::qWait(60);
    checkControlLeftEdges();
  }
  page.resize(594, 446);
  QTest::qWait(60);
  for (QPushButton* header : page.findChildren<QPushButton*>())
  {
    if (header->objectName().startsWith(QStringLiteral("sectionHeader_"))
        && !expandedHeaders.contains(header) && header->isChecked())
      header->click();
  }
  QTest::qWait(60);

  auto* help = page.findChild<QToolButton*>(QStringLiteral("help_damping"));
  check(help && !help->toolTip().isEmpty(), "the damping help button carries the description");
  auto* unit = page.findChild<QLabel*>(QStringLiteral("unit_max_reverse_scroll_braking_microseconds"));
  check(unit && unit->text() == QStringLiteral("us"), "the unit suffix is shown");

  auto* wheelEffect = page.findChild<QComboBox*>(QStringLiteral("editor_wheel_effect"));
  auto* wheelEffectHelp = page.findChild<QToolButton*>(QStringLiteral("help_wheel_effect"));
  auto* smoothRow = page.findChild<QWidget*>(QStringLiteral("field_smooth_mode"));
  auto* dampingFieldRow = page.findChild<QWidget*>(QStringLiteral("field_damping"));
  const auto documentValue = [&page](const QString& key) {
    for (const Field& field : page.document().fields())
    {
      if (field.profile < 0 && field.meta.key == key)
        return field.value;
    }
    return QVariant();
  };
  check(wheelEffect != nullptr, "the wheel effect selector exists");
  check(wheelEffectHelp != nullptr, "the wheel effect help button exists");
  check(smoothRow != nullptr && dampingFieldRow != nullptr, "the managed field rows exist");
  if (!wheelEffect || !smoothRow || !dampingFieldRow || !wheel)
    return 1;
  check(wheelEffect->count() == 2, "the wheel effect selector offers two modes");
  check(wheelEffect->currentIndex() == 0, "smooth scrolling is selected by default");
  check(wheelEffect->currentData().toInt() == 0,
        "the default wheel effect is the smooth preset");
  check(!smoothRow->isHidden() && !dampingFieldRow->isHidden(),
        "smooth-only fields start visible");

  wheelEffect->setCurrentIndex(1);
  QTest::qWait(20);
  check(wheelEffect->currentIndex() == 1, "instant scrolling can be selected");
  check(documentValue(QStringLiteral("smooth_mode")).toInt() == 1,
        "instant scrolling selects distance mode");
  check(documentValue(QStringLiteral("damping")).toDouble() == 3.1,
        "instant scrolling keeps the documented damping");
  check(documentValue(QStringLiteral("min_deceleration")).toDouble() == 15150001.0,
        "instant scrolling derives the minimum deceleration");
  check(documentValue(QStringLiteral("max_deceleration")).toDouble() == 15150001.0,
        "instant scrolling derives the maximum deceleration");
  check(smoothRow->isHidden() && dampingFieldRow->isHidden(),
        "smooth-only rows are hidden in instant mode");
  check(page.isDirty(), "switching the wheel effect marks the page dirty");
  check(wheelEffect->isEnabled(), "the wheel effect selector stays usable");

  check(page.save(), "the instant preset saves");
  {
    QFile file(path);
    check(file.open(QIODevice::ReadOnly | QIODevice::Text), "the instant file is readable");
    const QString saved = QString::fromUtf8(file.readAll());
    check(saved.contains(QStringLiteral("smooth_mode = 1")),
          "the instant mode is saved");
    check(saved.contains(QStringLiteral("min_deceleration = 15150001.0")),
          "the derived minimum is saved");
    check(saved.contains(QStringLiteral("max_deceleration = 15150001.0")),
          "the derived maximum is saved");
  }

  {
    ConfigPage instantPage;
    check(instantPage.load(), "the saved instant preset loads");
    auto* instantEffect = instantPage.findChild<QComboBox*>(QStringLiteral("editor_wheel_effect"));
    auto* instantSmoothRow = instantPage.findChild<QWidget*>(QStringLiteral("field_smooth_mode"));
    auto* instantDampingRow = instantPage.findChild<QWidget*>(QStringLiteral("field_damping"));
    check(instantEffect && instantEffect->currentIndex() == 1,
          "an instant configuration selects instant scrolling on load");
    check(instantSmoothRow && instantSmoothRow->isHidden(),
          "a loaded instant configuration hides the smooth mode row");
    check(instantDampingRow && instantDampingRow->isHidden(),
          "a loaded instant configuration hides the damping row");
    if (instantEffect)
    {
      instantEffect->setCurrentIndex(0);
      QTest::qWait(20);
      const auto loadedValue = [&instantPage](const QString& key) {
        for (const Field& field : instantPage.document().fields())
          if (field.profile < 0 && field.meta.key == key)
            return field.value;
        return QVariant();
      };
      check(loadedValue(QStringLiteral("smooth_mode")).toInt() == 2,
            "a page opened in instant mode falls back to the default smooth mode");
      check(loadedValue(QStringLiteral("damping")).toDouble() == 3.1,
            "a page opened in instant mode falls back to the default damping");
      check(loadedValue(QStringLiteral("min_deceleration")).toDouble() == 1420.0,
            "a page opened in instant mode falls back to the default minimum");
      check(loadedValue(QStringLiteral("max_deceleration")).toDouble() == 6000.0,
            "a page opened in instant mode falls back to the default maximum");
    }
  }

  wheelEffect->setCurrentIndex(0);
  QTest::qWait(20);
  check(wheelEffect->currentIndex() == 0, "smooth scrolling can be selected again");
  check(documentValue(QStringLiteral("smooth_mode")).toInt() == 2,
        "switching back restores the previous smooth mode");
  check(documentValue(QStringLiteral("damping")).toDouble() == 3.1,
        "switching back restores the previous damping");
  check(documentValue(QStringLiteral("min_deceleration")).toDouble() == 1420.0,
        "switching back restores the previous minimum");
  check(documentValue(QStringLiteral("max_deceleration")).toDouble() == 6000.0,
        "switching back restores the previous maximum");
  check(!smoothRow->isHidden() && !dampingFieldRow->isHidden(),
        "smooth-only rows are visible again");
  check(page.isDirty(), "switching back marks the page dirty again");

  wheel->setChecked(true);
  check(!wheelEffect->isEnabled(),
        "the wheel effect selector is disabled by wheel passthrough");
  wheel->setChecked(false);
  check(wheelEffect->isEnabled(),
        "the wheel effect selector is enabled when passthrough is off");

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

  auto* brakingKeys = page.findChild<KeyBindingEdit*>(QStringLiteral("editor_keyboard_braking_keys"));
  auto* passthroughKeys = page.findChild<KeyBindingEdit*>(QStringLiteral("editor_keyboard_passthrough_keys"));
  check(brakingKeys && passthroughKeys, "the keyboard binding editors exist");
  if (brakingKeys && passthroughKeys)
  {
    check(brakingKeys->keyText() != QStringLiteral("42, 54"),
          "keyboard braking keys are not shown as bare numbers");
    check(brakingKeys->keyText().contains(QStringLiteral("42"))
              && brakingKeys->keyText().contains(QStringLiteral("54")),
          "keyboard braking keys keep their raw codes");
    check(brakingKeys->keyText().contains(QStringLiteral("Shift")),
          "keyboard braking keys show a key name");
    check(passthroughKeys->keyText() != QStringLiteral("29, 97, 125, 126"),
          "keyboard passthrough keys are not shown as bare numbers");
    check(passthroughKeys->keyText().contains(QStringLiteral("29"))
              && passthroughKeys->keyText().contains(QStringLiteral("97"))
              && passthroughKeys->keyText().contains(QStringLiteral("125"))
              && passthroughKeys->keyText().contains(QStringLiteral("126")),
          "keyboard passthrough keys keep their raw codes");
    check(passthroughKeys->keyText().contains(QStringLiteral("Ctrl"))
              && passthroughKeys->keyText().contains(QStringLiteral("Meta")),
          "keyboard passthrough keys show key names");

    const QString labelled = QStringLiteral("29, Right Ctrl(97), 左 Meta(125), 126");
    passthroughKeys->setKeyText(labelled);
    QTest::keyClick(passthroughKeys, Qt::Key_Return);
    check(passthroughKeys->keyText() != labelled,
          "a labelled key list is rewritten in the canonical format");
    check(passthroughKeys->keyText().contains(QStringLiteral("(29)"))
              && passthroughKeys->keyText().contains(QStringLiteral("(97)"))
              && passthroughKeys->keyText().contains(QStringLiteral("(125)"))
              && passthroughKeys->keyText().contains(QStringLiteral("(126)")),
          "the canonical list keeps every key code");
    check(passthroughKeys->keyText().contains(QStringLiteral("Ctrl"))
              && passthroughKeys->keyText().contains(QStringLiteral("Meta")),
          "the canonical list keeps every key name");

    passthroughKeys->setKeyText(QStringLiteral("29, 97, 125, 126, 999"));
    QTest::keyClick(passthroughKeys, Qt::Key_Return);
    check(passthroughKeys->keyText().endsWith(QStringLiteral("999")),
          "an unknown key code stays a bare number");

    passthroughKeys->setKeyText(QStringLiteral("273, 42"));
    QTest::keyClick(passthroughKeys, Qt::Key_Return);
    check(passthroughKeys->keyText().startsWith(QStringLiteral("273"))
              && !passthroughKeys->keyText().contains(QStringLiteral("273)")),
          "mouse button codes are not labelled as keyboard keys");

    const int documentedCodes[] = {1,  14, 15, 28, 29, 42, 54, 56, 57, 58, 59, 60,
                                   61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 87, 88,
                                   97, 100, 102, 103, 104, 105, 106, 107, 108, 109,
                                   110, 111, 113, 114, 115, 125, 126};
    bool everyCodeNamed = true;
    for (int code : documentedCodes)
    {
      const QString label = keyboardKeyLabel(code);
      everyCodeNamed = everyCodeNamed && label != QString::number(code)
                       && label.contains(QStringLiteral("(%1)").arg(code));
    }
    check(everyCodeNamed, "every documented key code gets a key name");
    passthroughKeys->setKeyText(QStringLiteral("29, 97, 125, 126"));
    QTest::keyClick(passthroughKeys, Qt::Key_Return);

    check(page.findChild<KeyBindingEdit*>(
              QStringLiteral("editor_profile0_keyboard_passthrough_keys"))
              == nullptr,
          "the profile does not repeat the keyboard passthrough editor");
    check(page.findChild<QLineEdit*>(QStringLiteral("editor_profile0_name")) != nullptr,
          "the profile name stays editable");

    check(page.save(), "the keyboard binding fields save");
    QFile keyFile(path);
    check(keyFile.open(QIODevice::ReadOnly | QIODevice::Text), "the saved key file is readable");
    const QString keySaved = QString::fromUtf8(keyFile.readAll());
    check(keySaved.contains(QStringLiteral("keyboard_braking_keys = [42, 54]")),
          "keyboard braking keys are saved as an integer array");
    check(keySaved.contains(QStringLiteral("keyboard_passthrough_keys = [29, 97, 125, 126]")),
          "keyboard passthrough keys are saved as an integer array");
    check(keySaved.contains(QStringLiteral("keyboard_passthrough_keys = []")),
          "the hidden profile override keeps its original empty list");
    check(keySaved.contains(QStringLiteral("[[profiles]]")),
          "the profile block survives a save from the deduplicated page");
    check(keySaved.contains(QStringLiteral("wheel_passthrough = false")),
          "the top-level wheel passthrough is saved from its own row");
    check(keySaved.contains(QStringLiteral("wheel_passthrough = true")),
          "the hidden profile override keeps its original value");
  }

  auto* brakingHeader = page.findChild<QPushButton*>(QStringLiteral("sectionHeader_braking"));
  auto* recordBraking =
      page.findChild<QToolButton*>(QStringLiteral("record_keyboard_braking_keys"));
  auto* recordPassthrough =
      page.findChild<QToolButton*>(QStringLiteral("record_keyboard_passthrough_keys"));
  auto* recordProfile =
      page.findChild<QToolButton*>(QStringLiteral("record_profile0_keyboard_passthrough_keys"));
  check(recordBraking && recordPassthrough,
        "each top-level keyboard binding field has a record button");
  check(recordProfile == nullptr, "the duplicated profile field has no record button");
  auto* removeBraking =
      page.findChild<QToolButton*>(QStringLiteral("remove_keyboard_braking_keys"));
  auto* removePassthrough =
      page.findChild<QToolButton*>(QStringLiteral("remove_keyboard_passthrough_keys"));
  auto* removeProfile =
      page.findChild<QToolButton*>(QStringLiteral("remove_profile0_keyboard_passthrough_keys"));
  check(removeBraking && removePassthrough,
        "each top-level keyboard binding field has a remove button");
  check(removeProfile == nullptr, "the duplicated profile field has no remove button");
  if (recordBraking && brakingKeys)
  {
    if (brakingHeader && !brakingHeader->isChecked())
      brakingHeader->click();

    const auto pressKey = [](QWidget* target, int key, quint32 scanCode) {
      QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier, scanCode, scanCode, 0u);
      QApplication::sendEvent(target, &press);
      QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier, scanCode, scanCode, 0u);
      QApplication::sendEvent(target, &release);
    };

    recordBraking->click();
    check(recordBraking->isChecked(), "clicking Record starts a key capture");
    pressKey(brakingKeys, Qt::Key_F13, 183);
    check(!recordBraking->isChecked(), "pressing a key ends the key capture");
    check(brakingKeys->keyText().endsWith(QStringLiteral("183")),
          "the recorded key code is appended to the list");
    check(page.isDirty(), "recording a key marks the page dirty");

    const QString afterRecord = brakingKeys->keyText();
    recordBraking->click();
    pressKey(brakingKeys, Qt::Key_Escape, 9);
    check(!recordBraking->isChecked(), "Esc cancels the key capture");
    check(brakingKeys->keyText() == afterRecord, "cancelling leaves the key list unchanged");

    recordBraking->click();
    recordBraking->click();
    check(!recordBraking->isChecked(), "clicking Record again stops the key capture");
    check(brakingKeys->keyText() == afterRecord,
          "stopping the capture leaves the key list unchanged");

    recordBraking->click();
    QMetaObject::invokeMethod(qApp, "focusChanged", Qt::DirectConnection,
                              Q_ARG(QWidget*, brakingKeys),
                              Q_ARG(QWidget*, static_cast<QWidget*>(nullptr)));
    check(!recordBraking->isChecked(), "losing focus cancels the key capture");
    check(brakingKeys->keyText() == afterRecord,
          "losing focus leaves the key list unchanged");

    recordBraking->click();
    pressKey(brakingKeys, Qt::Key_F13, 183);
    check(brakingKeys->keyText().count(QStringLiteral("183")) == 1,
          "a key that is already bound is not appended twice");

    check(page.save(), "the recorded keys are saved");
    QFile recordedFile(path);
    check(recordedFile.open(QIODevice::ReadOnly | QIODevice::Text),
          "the saved recorded key file is readable");
    const QString recordedText = QString::fromUtf8(recordedFile.readAll());
    check(recordedText.contains(QStringLiteral("keyboard_braking_keys = [42, 54, 183]")),
          "the recorded key is saved as an integer array");

    removeBraking->click();
    check(!brakingKeys->keyText().endsWith(QStringLiteral("183")),
          "Remove takes the last key out of the list");
    check(page.save(), "removing a key is saved");
    QFile removedFile(path);
    check(removedFile.open(QIODevice::ReadOnly | QIODevice::Text),
          "the saved remove file is readable");
    const QString removedText = QString::fromUtf8(removedFile.readAll());
    check(removedText.contains(QStringLiteral("keyboard_braking_keys = [42, 54]")),
          "removing a key is saved as a shorter integer array");

    check(page.findChild<KeyBindingEdit*>(
              QStringLiteral("editor_profile0_keyboard_passthrough_keys"))
              == nullptr,
          "the profile duplicates stay hidden after editing the top-level field");
    check(page.save(), "saving keeps the hidden profile override untouched");
    QFile profileFile(path);
    check(profileFile.open(QIODevice::ReadOnly | QIODevice::Text),
          "the saved profile file is readable");
    const QString profileText = QString::fromUtf8(profileFile.readAll());
    check(profileText.contains(QStringLiteral("keyboard_passthrough_keys = []")),
          "the hidden profile override is written back unchanged");

    brakingKeys->setKeyText(QString());
    QTest::keyClick(brakingKeys, Qt::Key_Return);
    check(brakingKeys->keyText().isEmpty(), "an empty key list can be committed");
    recordBraking->click();
    pressKey(brakingKeys, Qt::Key_F15, 185);
    check(brakingKeys->keyText() == QStringLiteral("185"),
          "a recorded key fills an empty key list");
    check(page.save(), "a key recorded into an empty list is saved");
    QFile emptyFile(path);
    check(emptyFile.open(QIODevice::ReadOnly | QIODevice::Text),
          "the saved empty-list file is readable");
    const QString emptyText = QString::fromUtf8(emptyFile.readAll());
    check(emptyText.contains(QStringLiteral("keyboard_braking_keys = [185]")),
          "an empty list with one recorded key is saved as a one element array");

    brakingKeys->setKeyText(QString());
    QTest::keyClick(brakingKeys, Qt::Key_Return);
    removeBraking->click();
    check(brakingKeys->keyText().isEmpty(), "removing from an empty list changes nothing");

    const int narrowPageWidth = page.width();
    QTest::qWait(80);
    auto* brakingRow = page.findChild<QWidget*>(QStringLiteral("field_keyboard_braking_keys"));
    const int emptyRowHeight = brakingRow ? brakingRow->height() : 0;
    const int narrowEditorWidth = brakingKeys->width();

    brakingKeys->setKeyText(QStringLiteral("42, 54, 183, 185, 186"));
    QTest::keyClick(brakingKeys, Qt::Key_Return);
    QTest::qWait(120);

    const auto lineCount = [](QPlainTextEdit* edit) {
      const QTextBlock block = edit->document()->firstBlock();
      return block.layout() ? block.layout()->lineCount() : 0;
    };
    const int narrowLines = lineCount(brakingKeys);
    check(narrowLines >= 2, "five keys wrap onto more than one line at 594x446");
    check(brakingKeys->horizontalScrollBar()->maximum() == 0,
          "the wrapped key list has no horizontal scroll range");
    check(brakingKeys->verticalScrollBar()->maximum() == 0,
          "the wrapped key list is not clipped vertically");
    check(brakingKeys->height() >= 2 * brakingKeys->fontMetrics().lineSpacing(),
          "the editor grows with the wrapped lines");
    check(brakingRow && brakingRow->height() > emptyRowHeight,
          "the keyboard row grows with the wrapped editor");

    page.resize(1000, 760);
    QTest::qWait(160);
    const int wideLines = lineCount(brakingKeys);
    check(wideLines >= 1 && wideLines <= narrowLines,
          "a wider window needs no more key lines");
    check(brakingKeys->width() > narrowEditorWidth && page.width() > narrowPageWidth,
          "the key editor uses the extra window width");
    check(brakingKeys->verticalScrollBar()->maximum() == 0,
          "five keys stay fully visible at 1000x760");

    page.resize(594, 446);
    QTest::qWait(160);
    check(brakingKeys->verticalScrollBar()->maximum() == 0,
          "the five key list is still fully visible after shrinking");

    check(!recordBraking->isEnabled(), "Record is disabled once five keys are bound");
    check(recordBraking->toolTip().contains(QStringLiteral("5")),
          "the Record tooltip names the five key limit");

    const auto brakingValue = [&page]() {
      const QList<Field> fields = page.document().fields();
      for (const Field& field : fields)
      {
        if (field.profile < 0 && field.meta.key == QStringLiteral("keyboard_braking_keys"))
          return field.value.toList();
      }
      return QVariantList();
    };
    check(brakingValue().size() == 5, "the five bound keys reach the document");

    brakingKeys->setKeyText(QStringLiteral("42, 54, 183, 185, 186, 188"));
    QTest::keyClick(brakingKeys, Qt::Key_Return);
    check(brakingValue().size() == 5, "a sixth typed key is rejected");
    check(page.statusMessage().contains(QStringLiteral("5")),
          "the rejection message names the five key limit");
    check(brakingKeys->property("invalid").toBool(),
          "a rejected six key list is marked invalid");

    brakingKeys->setKeyText(QStringLiteral("42, 54"));
    QTest::keyClick(brakingKeys, Qt::Key_Return);
    check(brakingValue().size() == 2 && !brakingKeys->property("invalid").toBool(),
          "a valid list clears the rejection state");
    check(recordBraking->isEnabled(), "Record becomes available below the limit");
  }

  {
    QString sixText = resourceText();
    check(sixText.contains(QStringLiteral("keyboard_braking_keys = [42, 54]")),
          "the bundled configuration has the default braking keys");
    sixText.replace(QStringLiteral("keyboard_braking_keys = [42, 54]"),
                    QStringLiteral("keyboard_braking_keys = [42, 54, 183, 185, 186, 188]"));
    QFile sixWrite(path);
    check(sixWrite.open(QIODevice::WriteOnly | QIODevice::Text), "the six key file is writable");
    sixWrite.write(sixText.toUtf8());
    sixWrite.close();

    ConfigPage six;
    check(six.load(), "a configuration with six bound keys loads");
    six.resize(594, 446);
    six.show();
    QTest::qWait(160);
    auto* sixEdit = six.findChild<KeyBindingEdit*>(QStringLiteral("editor_keyboard_braking_keys"));
    auto* sixHeader = six.findChild<QPushButton*>(QStringLiteral("sectionHeader_braking"));
    if (sixHeader && !sixHeader->isChecked())
      sixHeader->click();
    QTest::qWait(160);
    auto* sixRecord = six.findChild<QToolButton*>(QStringLiteral("record_keyboard_braking_keys"));
    check(sixEdit && sixEdit->keyText().split(QStringLiteral(", ")).size() == 6,
          "all six loaded keys are displayed");
    if (sixEdit)
    {
      check(sixEdit->verticalScrollBar()->maximum() == 0,
            "six loaded keys are not clipped");
      check(sixEdit->height() >= 2 * sixEdit->fontMetrics().lineSpacing(),
            "the six key editor grows with its wrapped lines");
    }
    check(sixRecord && !sixRecord->isEnabled(),
          "Record is disabled for six loaded keys");
    check(six.save(), "a configuration above the limit keeps saving");
    QFile sixSaved(path);
    check(sixSaved.open(QIODevice::ReadOnly | QIODevice::Text), "the six key save is readable");
    const QString sixSavedText = QString::fromUtf8(sixSaved.readAll());
    check(sixSavedText.contains(QStringLiteral("keyboard_braking_keys = [42, 54, 183, 185, 186, 188]")),
          "the six loaded keys are saved unchanged");
    six.hide();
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
