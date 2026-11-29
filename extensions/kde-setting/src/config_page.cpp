// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "config_page.h"

#include "config_writer.h"
#include "instant_scroll.h"
#include "key_code.h"
#include "live_scroll.h"
#include "scroll_report.h"
#include "secondary_text.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPoint>
#include <QPushButton>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStyle>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>
#include <KLocalizedString>

#include <cmath>
#include <limits>

namespace
{

// Three panes need roughly this much width before the report stays readable
// next to them; below it the live pane starts collapsed and the toggle is the
// explicit way to spend the space anyway.
constexpr int ThreePaneMinimumWidth = 700;
constexpr int LivePanePreferredWidth = 280;

}  // namespace

void initSmoothScrollResources()
{
  Q_INIT_RESOURCE(resources);
}

namespace SmoothScrollSettings
{
namespace
{

QString editorObjectName(const QString& key, int profile)
{
  return profile >= 0 ? QStringLiteral("editor_profile%1_%2").arg(profile).arg(key)
                      : QStringLiteral("editor_%1").arg(key);
}

QString recordObjectName(const QString& key, int profile)
{
  return profile >= 0 ? QStringLiteral("record_profile%1_%2").arg(profile).arg(key)
                      : QStringLiteral("record_%1").arg(key);
}

QString removeObjectName(const QString& key, int profile)
{
  return profile >= 0 ? QStringLiteral("remove_profile%1_%2").arg(profile).arg(key)
                      : QStringLiteral("remove_%1").arg(key);
}

QString fieldObjectName(const QString& key, int profile)
{
  return profile >= 0 ? QStringLiteral("field_profile%1_%2").arg(profile).arg(key)
                      : QStringLiteral("field_%1").arg(key);
}

QString profileName(int profile)
{
  return profile >= 0 ? QStringLiteral("profile%1").arg(profile) : QString();
}

bool isPointerButtonField(const QString& key)
{
  return key == QStringLiteral("free_spin_button")
         || key == QStringLiteral("drag_view_button")
         || key == QStringLiteral("auto_scroll_button");
}

QStringList pointerButtonLabels()
{
  return {
      i18nd("smooth-scroll-settings", "Disabled (0)"),
      i18nd("smooth-scroll-settings", "Left (272)"),
      i18nd("smooth-scroll-settings", "Right (273)"),
      i18nd("smooth-scroll-settings", "Middle (274)"),
      i18nd("smooth-scroll-settings", "Side (275)"),
      i18nd("smooth-scroll-settings", "Extra (276)"),
  };
}

QString wheelEffectDescription(bool instant)
{
  if (instant)
    return i18nd("smooth-scroll-settings",
                 "Each wheel event immediately emits the selected distance, without inertia. "
                 "Smoothing parameters are calculated automatically. Switch to smooth scrolling "
                 "to edit them. Auto Scroll and Drag View remain independently configurable.");
  return i18nd("smooth-scroll-settings", "Tune the smoothing model and inertia below.");
}

bool isKeyboardKeyField(const QString& key)
{
  return key == QStringLiteral("keyboard_braking_keys")
         || key == QStringLiteral("keyboard_passthrough_keys");
}

struct KeyboardKeyLabel
{
  int code;
  const char* label;
};

// Keep this in sync with the key code reference in config/smooth-scroll.toml.
// The label doubles as the translation msgid so the name and its code are
// always translated as one unit, exactly like pointerButtonLabels().
const KeyboardKeyLabel keyboardKeyLabels[] = {
    {1, "Esc (1)"},
    {14, "Backspace (14)"},
    {15, "Tab (15)"},
    {28, "Enter (28)"},
    {29, "Left Ctrl (29)"},
    {42, "Left Shift (42)"},
    {54, "Right Shift (54)"},
    {56, "Left Alt (56)"},
    {57, "Space (57)"},
    {58, "Caps Lock (58)"},
    {59, "F1 (59)"},
    {60, "F2 (60)"},
    {61, "F3 (61)"},
    {62, "F4 (62)"},
    {63, "F5 (63)"},
    {64, "F6 (64)"},
    {65, "F7 (65)"},
    {66, "F8 (66)"},
    {67, "F9 (67)"},
    {68, "F10 (68)"},
    {69, "Num Lock (69)"},
    {70, "Scroll Lock (70)"},
    {87, "F11 (87)"},
    {88, "F12 (88)"},
    {97, "Right Ctrl (97)"},
    {100, "Right Alt (100)"},
    {102, "Home (102)"},
    {103, "Up (103)"},
    {104, "Page Up (104)"},
    {105, "Left Arrow (105)"},
    {106, "Right Arrow (106)"},
    {107, "End (107)"},
    {108, "Down (108)"},
    {109, "Page Down (109)"},
    {110, "Insert (110)"},
    {111, "Delete (111)"},
    {113, "Mute (113)"},
    {114, "Volume Down (114)"},
    {115, "Volume Up (115)"},
    {125, "Left Meta (125)"},
    {126, "Right Meta (126)"},
};

QString keyboardKeyLabel(int code)
{
  for (const KeyboardKeyLabel& entry : keyboardKeyLabels)
  {
    if (entry.code == code)
      return i18nd("smooth-scroll-settings", entry.label);
  }
  return QString::number(code);
}

QString displayKeyArray(const QVariantList& values)
{
  QStringList parts;
  for (const QVariant& value : values)
    parts.push_back(keyboardKeyLabel(value.toInt()));
  return parts.join(QStringLiteral(", "));
}

void setKeyEditorText(QLineEdit* line, const QVariantList& values)
{
  if (!line)
    return;
  const QSignalBlocker blocker(line);
  line->setText(displayKeyArray(values));
  line->setProperty("invalid", false);
  line->setStyleSheet(QString());
}

// Accepts both the plain integer form ("42, 54") and the labelled form
// ("Left Shift (42), Right Shift (54)"), including a mix of the two. Key names
// are not validated: the label of a code may differ between translations, so
// only the bracketed code is significant.
bool parseKeyArray(const QString& text, QVariantList* values)
{
  values->clear();
  const QString trimmed = text.trimmed();
  if (trimmed.isEmpty())
    return true;

  const QStringList segments = trimmed.split(QRegularExpression(QStringLiteral("[,，]")),
                                             Qt::SkipEmptyParts);
  const QRegularExpression labelled(QStringLiteral("^(.+?)[(（]\\s*(-?[0-9]+)\\s*[)）]$"));
  for (const QString& segment : segments)
  {
    const QString part = segment.trimmed();
    if (part.isEmpty())
      continue;
    const QRegularExpressionMatch match = labelled.match(part);
    if (match.hasMatch())
    {
      bool ok = false;
      const int code = match.captured(2).toInt(&ok);
      if (!ok)
        return false;
      values->push_back(code);
      continue;
    }
    const QStringList numbers = part.split(QRegularExpression(QStringLiteral("\\s+")),
                                            Qt::SkipEmptyParts);
    for (const QString& numberText : numbers)
    {
      bool ok = false;
      const int code = numberText.toInt(&ok);
      if (!ok)
        return false;
      values->push_back(code);
    }
  }
  return true;
}

QStringList enumLabels(const FieldMeta& meta)
{
  if (isPointerButtonField(meta.key) && meta.enumValues.size() == 6)
    return pointerButtonLabels();
  return preferChineseLabels() ? meta.enumLabelsZh : meta.enumLabelsEn;
}

QString displayArray(const QVariantList& values)
{
  QStringList parts;
  for (const QVariant& value : values)
    parts.push_back(QString::number(value.toInt()));
  return parts.join(QStringLiteral(", "));
}

QString displayDevices(const QVariantList& values)
{
  QStringList parts;
  for (const QVariant& value : values)
  {
    const QVariantMap device = value.toMap();
    parts.push_back(QStringLiteral("0x%1:0x%2")
                        .arg(device.value(QStringLiteral("vendor_id")).toUInt(), 4, 16, QLatin1Char('0'))
                        .arg(device.value(QStringLiteral("product_id")).toUInt(), 4, 16, QLatin1Char('0')));
  }
  return parts.join(QStringLiteral(", "));
}

constexpr int SliderResolution = 1000;

// The slider uses a normalized 0..1000 range for floating point settings and
// a value-minimum offset for integers. This keeps enormous microsecond ranges
// usable without overflowing the slider's int domain.
int sliderPositionForValue(const FieldMeta& meta, double value)
{
  if (meta.maximum <= meta.minimum)
    return 0;
  if (meta.type == QStringLiteral("int"))
    return qBound(0,
                  qRound(value - meta.minimum),
                  qRound(meta.maximum - meta.minimum));
  const double ratio = (value - meta.minimum) / (meta.maximum - meta.minimum);
  return qBound(0, qRound(ratio * SliderResolution), SliderResolution);
}

double valueForSliderPosition(const FieldMeta& meta, int position)
{
  if (meta.type == QStringLiteral("int"))
    return meta.minimum + position;
  return meta.minimum
      + (meta.maximum - meta.minimum) * (static_cast<double>(position) / SliderResolution);
}

}  // namespace

ConfigPage::ConfigPage(QWidget* parent)
  : QWidget(parent)
{
  initSmoothScrollResources();
  buildUi();
  cacheDefaultValues();
}

void ConfigPage::buildUi()
{
  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);

  auto* intro = new QLabel(this);
  intro->setWordWrap(true);
  intro->setText(i18nd("smooth-scroll-settings",
                       "These settings are stored in the Smooth Scroll daemon configuration. "
                       "Changes take effect after the background service is restarted."));
  layout->addWidget(intro);

  auto* pathRow = new QHBoxLayout;
  m_pathLabel = new QLabel(this);
  m_pathLabel->setObjectName(QStringLiteral("configPath"));
  m_pathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
  m_pathLabel->setWordWrap(true);
  pathRow->addWidget(m_pathLabel, 1);

  m_liveToggle = new QToolButton(this);
  m_liveToggle->setObjectName(QStringLiteral("toggleLiveTest"));
  m_liveToggle->setText(i18nd("smooth-scroll-settings", "Live test"));
  m_liveToggle->setCheckable(true);
  m_liveToggle->setChecked(true);
  m_liveToggle->setToolButtonStyle(Qt::ToolButtonTextOnly);
  m_liveToggle->setToolTip(i18nd("smooth-scroll-settings", "Show or hide the live scroll test."));
  pathRow->addWidget(m_liveToggle);

  m_reloadButton = new QPushButton(i18nd("smooth-scroll-settings", "Reload"), this);
  m_reloadButton->setObjectName(QStringLiteral("reloadConfig"));
  connect(m_reloadButton, &QPushButton::clicked, this, [this] {
    if (m_document.isDirty())
    {
      const auto answer = QMessageBox::question(this,
                                                i18nd("smooth-scroll-settings", "Discard changes?"),
                                                i18nd("smooth-scroll-settings",
                                                      "Reloading discards the changes you have not applied yet."));
      if (answer != QMessageBox::Yes)
        return;
    }
    load();
  });
  pathRow->addWidget(m_reloadButton);

  m_defaultsButton = new QPushButton(i18nd("smooth-scroll-settings", "Restore Defaults"), this);
  m_defaultsButton->setObjectName(QStringLiteral("restoreDefaults"));
  connect(m_defaultsButton, &QPushButton::clicked, this, &ConfigPage::defaults);
  pathRow->addWidget(m_defaultsButton);
  layout->addLayout(pathRow);

  m_statusLabel = new QLabel(this);
  m_statusLabel->setObjectName(QStringLiteral("configStatus"));
  m_statusLabel->setWordWrap(true);
  m_statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
  layout->addWidget(m_statusLabel);

  m_splitter = new QSplitter(Qt::Horizontal, this);
  m_splitter->setObjectName(QStringLiteral("configSplitter"));

  m_sectionsScroll = new QScrollArea(m_splitter);
  m_sectionsScroll->setObjectName(QStringLiteral("configAccordion"));
  m_sectionsScroll->setWidgetResizable(true);
  m_sectionsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  m_sectionsScroll->setFrameShape(QFrame::NoFrame);
  m_sectionsScroll->setMinimumWidth(300);

  m_sectionsContent = new QWidget(m_sectionsScroll);
  m_sectionsLayout = new QVBoxLayout(m_sectionsContent);
  m_sectionsLayout->setContentsMargins(2, 2, 4, 2);
  m_sectionsLayout->setSpacing(1);
  m_sectionsScroll->setWidget(m_sectionsContent);

  auto* reportScroll = new QScrollArea(m_splitter);
  reportScroll->setObjectName(QStringLiteral("reportScroll"));
  reportScroll->setWidgetResizable(true);
  reportScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  reportScroll->setFrameShape(QFrame::NoFrame);
  reportScroll->setMinimumWidth(145);
  m_report = new ScrollReportWidget(reportScroll);
  m_report->setMinimumWidth(145);
  reportScroll->setWidget(m_report);

  m_livePane = new LiveScrollPane(m_splitter);
  m_livePane->setMinimumWidth(130);

  m_splitter->addWidget(m_sectionsScroll);
  m_splitter->addWidget(reportScroll);
  m_splitter->addWidget(m_livePane);
  m_splitter->setStretchFactor(0, 3);
  m_splitter->setStretchFactor(1, 2);
  m_splitter->setStretchFactor(2, 2);
  m_splitter->setCollapsible(0, false);
  m_splitter->setCollapsible(1, false);
  m_splitter->setCollapsible(2, false);
  m_splitter->setSizes(QList<int>{320, 210, 240});
  m_splitter->setMinimumHeight(150);
  layout->addWidget(m_splitter, 1);

  connect(m_liveToggle, &QToolButton::clicked, this, [this](bool checked) {
    m_livePanePinned = true;
    m_livePanePinnedWide = width() >= ThreePaneMinimumWidth;
    updateLiveTestVisibility(checked);
  });
}

void ConfigPage::updateLiveTestVisibility(bool visible)
{
  if (!m_livePane || !m_splitter)
    return;

  if (!visible)
  {
    // Only remember a width that actually gave the list room; collapsing at the
    // 594 px minimum must not make the pane forget its wide-window width.
    if (m_livePane->width() >= 160)
      m_livePaneWidth = m_livePane->width();
    m_livePane->hide();
    return;
  }

  m_livePane->show();
  QList<int> sizes = m_splitter->sizes();
  if (sizes.size() == 3)
  {
    sizes[2] = qMax(m_livePaneWidth, LivePanePreferredWidth);
    m_splitter->setSizes(sizes);
  }
}

void ConfigPage::resizeEvent(QResizeEvent* event)
{
  QWidget::resizeEvent(event);
  if (!m_livePane || !m_liveToggle)
    return;

  const bool wide = event->size().width() >= ThreePaneMinimumWidth;

  // A manual toggle wins while the window stays in the same width regime; once
  // it crosses the threshold the width-driven default takes over again so the
  // 594 px minimum never squeezes the accordion.
  if (m_livePanePinned && wide == m_livePanePinnedWide)
    return;
  m_livePanePinned = false;

  const bool visible = !m_livePane->isHidden();
  if (wide == visible)
    return;

  const QSignalBlocker blocker(m_liveToggle);
  m_liveToggle->setChecked(wide);
  updateLiveTestVisibility(wide);
}

bool ConfigPage::load()
{
  m_loading = true;
  const QString path = configFilePath();
  m_pathLabel->setText(i18nd("smooth-scroll-settings", "Configuration file: %1", path));

  QString error;
  bool loaded = m_document.loadFile(path, &error);
  bool usedDefaults = false;
  if (!loaded && !QFile::exists(path))
  {
    QFile fallback(QStringLiteral(":/config/smooth-scroll.toml"));
    if (fallback.open(QIODevice::ReadOnly | QIODevice::Text))
    {
      error.clear();
      loaded = m_document.loadText(QString::fromUtf8(fallback.readAll()), &error);
      usedDefaults = loaded;
    }
  }

  if (!loaded)
  {
    clearSections();
    auto* message = new QLabel(i18nd("smooth-scroll-settings",
                                     "The configuration could not be loaded: %1", error),
                               m_sectionsContent);
    message->setWordWrap(true);
    message->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    message->setContentsMargins(10, 10, 10, 10);
    m_sectionsLayout->addWidget(message);
    m_sectionsLayout->addStretch(1);
    m_report->setValues(QVariantMap(), QVariantMap());
    setStatus(i18nd("smooth-scroll-settings",
                    "Fix the file or restore the default configuration, then reload."),
              true);
    m_loading = false;
    m_loadFailed = true;
    emit dirtyChanged(false);
    return false;
  }

  m_loadFailed = false;
  rebuildSections();
  applyDocumentToEditors();
  syncWheelEffect();
  updateDependencies();
  updateReport();
  if (usedDefaults)
    setStatus(i18nd("smooth-scroll-settings",
                    "No configuration file was found. Built-in defaults are shown; Apply creates the file."),
              false);
  else
    setStatus(i18nd("smooth-scroll-settings", "Loaded %1.", path), false);
  m_loading = false;
  emit dirtyChanged(false);
  return true;
}

void ConfigPage::clearSections()
{
  endKeyCapture();
  m_editors.clear();
  m_topLevelByKey.clear();
  m_sectionHeaders.clear();
  if (!m_sectionsLayout)
    return;
  while (QLayoutItem* item = m_sectionsLayout->takeAt(0))
  {
    if (QWidget* widget = item->widget())
      delete widget;
    delete item;
  }
}

void ConfigPage::rebuildSections()
{
  clearSections();
  const QVector<Field>& fields = m_document.fields();
  for (int index = 0; index < fields.size(); ++index)
    if (fields.at(index).profile < 0)
      m_topLevelByKey.insert(fields.at(index).meta.key, index);

  const QStringList groups = m_document.groups();
  const bool hasScrollGroup = groups.contains(QStringLiteral("scroll"));
  bool expandedOne = false;
  for (const QString& group : groups)
  {
    const QVector<int> indices = m_document.fieldsInGroup(group);
    if (indices.isEmpty())
      continue;
    const bool expanded = group == QStringLiteral("scroll") || (!hasScrollGroup && !expandedOne);
    expandedOne = expandedOne || expanded;
    QWidget* section = createSection(groupTitle(group), group, indices, -1, expanded);
    m_sectionsLayout->addWidget(section);
  }

  const QVector<Profile>& profiles = m_document.profiles();
  for (int profile = 0; profile < profiles.size(); ++profile)
  {
    const Profile& entry = profiles.at(profile);
    // A profile entry overrides keys that already have a top-level row. Showing
    // both makes one setting appear twice, so keep the top-level row and skip
    // the duplicate here; the profile name and keys with no top-level row stay
    // editable.
    QVector<int> indices;
    indices.reserve(entry.fieldIndices.size());
    for (int index : entry.fieldIndices)
    {
      const Field& field = fields.at(index);
      if (field.meta.key != QStringLiteral("name")
          && m_topLevelByKey.contains(field.meta.key))
        continue;
      indices.push_back(index);
    }
    const QString title = i18nd("smooth-scroll-settings", "Profile: %1", entry.name);
    const QString id = QStringLiteral("profile%1").arg(profile);
    m_sectionsLayout->addWidget(createSection(title, id, indices, profile, false));
  }
  m_sectionsLayout->addStretch(1);
}

QString ConfigPage::groupTitle(const QString& group) const
{
  if (group == QStringLiteral("device"))
    return i18nd("smooth-scroll-settings", "Device");
  if (group == QStringLiteral("scroll"))
    return i18nd("smooth-scroll-settings", "Scrolling");
  if (group == QStringLiteral("braking"))
    return i18nd("smooth-scroll-settings", "Braking");
  if (group == QStringLiteral("drag-view"))
    return i18nd("smooth-scroll-settings", "Drag View");
  if (group == QStringLiteral("auto-scroll"))
    return i18nd("smooth-scroll-settings", "Auto Scroll");
  if (group == QStringLiteral("advanced"))
    return i18nd("smooth-scroll-settings", "Advanced");
  return group;
}

QWidget* ConfigPage::createSection(const QString& title, const QString& sectionId,
                                             const QVector<int>& fieldIndices, int profile,
                                             bool expanded)
{
  auto* section = new QWidget(m_sectionsContent);
  section->setObjectName(QStringLiteral("section_%1").arg(sectionId));
  auto* layout = new QVBoxLayout(section);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);

  auto* header = new QPushButton(title, section);
  header->setObjectName(QStringLiteral("sectionHeader_%1").arg(sectionId));
  header->setAccessibleName(title);
  header->setCheckable(true);
  header->setChecked(expanded);
  header->setFlat(true);
  header->setAutoDefault(false);
  header->setIcon(style()->standardIcon(expanded ? QStyle::SP_ArrowDown : QStyle::SP_ArrowRight));
  header->setIconSize(QSize(12, 12));
  header->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  header->setStyleSheet(QStringLiteral("QPushButton { text-align: left; padding: 5px 3px; }"));
  QFont headerFont = header->font();
  headerFont.setBold(true);
  headerFont.setPointSizeF(headerFont.pointSizeF() + 0.5);
  header->setFont(headerFont);
  layout->addWidget(header);

  auto* content = new QWidget(section);
  content->setObjectName(QStringLiteral("sectionContent_%1").arg(sectionId));
  auto* contentLayout = new QVBoxLayout(content);
  contentLayout->setContentsMargins(8, 4, 6, 8);
  contentLayout->setSpacing(8);
  for (int index : fieldIndices)
  {
    const Field& field = m_document.fields().at(index);
    contentLayout->addWidget(createFieldRow(index));
    if (profile < 0 && sectionId == QStringLiteral("scroll")
        && field.meta.key == QStringLiteral("wheel_passthrough"))
      contentLayout->addWidget(createWheelEffectRow());
  }
  content->setVisible(expanded);
  layout->addWidget(content);

  connect(header, &QPushButton::toggled, content, [header, content](bool checked) {
    content->setVisible(checked);
    header->setIcon(header->style()->standardIcon(checked ? QStyle::SP_ArrowDown
                                                          : QStyle::SP_ArrowRight));
  });

  Q_UNUSED(profile);
  m_sectionHeaders.push_back(header);
  return section;
}

QWidget* ConfigPage::createWheelEffectRow()
{
  auto* row = new QWidget(m_sectionsContent);
  row->setObjectName(QStringLiteral("wheelEffectRow"));
  auto* layout = new QHBoxLayout(row);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(8);

  auto* labelWidget = new QWidget(row);
  labelWidget->setFixedWidth(108);
  auto* labelLayout = new QHBoxLayout(labelWidget);
  labelLayout->setContentsMargins(0, 0, 0, 0);
  labelLayout->setSpacing(4);

  auto* label = new QLabel(i18nd("smooth-scroll-settings", "Wheel Effect"), labelWidget);
  label->setWordWrap(true);
  label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
  QFont labelFont = label->font();
  labelFont.setBold(true);
  label->setFont(labelFont);
  labelLayout->addWidget(label, 0, Qt::AlignTop);

  m_wheelEffectHelp = new QToolButton(labelWidget);
  m_wheelEffectHelp->setObjectName(QStringLiteral("help_wheel_effect"));
  m_wheelEffectHelp->setText(QStringLiteral("?"));
  m_wheelEffectHelp->setAutoRaise(true);
  m_wheelEffectHelp->setFixedSize(22, 22);
  m_wheelEffectHelp->setCursor(Qt::WhatsThisCursor);
  m_wheelEffectHelp->setToolTip(wheelEffectDescription(false));
  m_wheelEffectHelp->setAccessibleName(wheelEffectDescription(false));
  connect(m_wheelEffectHelp, &QToolButton::clicked, m_wheelEffectHelp, [this] {
    const QString text = wheelEffectDescription(m_instantActive);
    QToolTip::showText(m_wheelEffectHelp->mapToGlobal(
                           QPoint(m_wheelEffectHelp->width() / 2, m_wheelEffectHelp->height())),
                       text, m_wheelEffectHelp);
  });
  labelLayout->addWidget(m_wheelEffectHelp, 0, Qt::AlignTop);
  labelLayout->addStretch(1);
  layout->addWidget(labelWidget, 0, Qt::AlignTop);

  m_wheelEffect = new QComboBox(row);
  m_wheelEffect->setObjectName(QStringLiteral("editor_wheel_effect"));
  m_wheelEffect->setAccessibleName(i18nd("smooth-scroll-settings", "Wheel Effect"));
  m_wheelEffect->addItem(i18nd("smooth-scroll-settings", "Smooth scrolling"), 0);
  m_wheelEffect->addItem(i18nd("smooth-scroll-settings", "Instant scrolling"), 1);
  m_wheelEffect->setToolTip(wheelEffectDescription(false));
  connect(m_wheelEffect, &QComboBox::currentIndexChanged, this, [this](int index) {
    if (m_loading)
      return;
    setInstantPreset(m_wheelEffect->itemData(index).toInt() == 1);
  });
  layout->addWidget(m_wheelEffect, 1);
  return row;
}

QVariantMap ConfigPage::wheelEffectInputs() const
{
  QVariantMap values;
  QStringList keys = InstantScroll::managedKeys();
  keys << QStringLiteral("wheel_tick_distance")
       << QStringLiteral("tick_interval_microseconds");
  for (const QString& key : keys)
  {
    QVariant value;
    if (valueForKey(key, -1, &value))
      values.insert(key, value);
  }
  return values;
}

void ConfigPage::syncWheelEffect()
{
  if (!m_wheelEffect)
    return;
  const QVariantMap values = wheelEffectInputs();
  m_instantActive = InstantScroll::matches(values);
  {
    QSignalBlocker blocker(m_wheelEffect);
    m_wheelEffect->setCurrentIndex(m_instantActive ? 1 : 0);
  }
  const QString description = wheelEffectDescription(m_instantActive);
  m_wheelEffect->setToolTip(description);
  if (m_wheelEffectHelp)
  {
    m_wheelEffectHelp->setToolTip(description);
    m_wheelEffectHelp->setAccessibleName(description);
  }
}

void ConfigPage::setInstantPreset(bool instant)
{
  if (instant == m_instantActive)
    return;

  if (instant)
  {
    const QVariantMap current = wheelEffectInputs();
    m_savedSmoothValues = current;
    m_savedSmoothValuesValid = current.contains(QStringLiteral("smooth_mode"))
                               && current.contains(QStringLiteral("damping"))
                               && current.contains(QStringLiteral("min_deceleration"))
                               && current.contains(QStringLiteral("max_deceleration"));
    QVariantMap values = current;
    InstantScroll::apply(&values);
    for (const QString& key : InstantScroll::managedKeys())
    {
      const int index = fieldIndexForKey(key, -1);
      if (index >= 0 && values.contains(key))
        m_document.setDerivedValue(index, values.value(key));
    }
  }
  else
  {
    QVariantMap fallback = m_defaultValues;
    if (!fallback.contains(QStringLiteral("smooth_mode")))
      fallback.insert(QStringLiteral("smooth_mode"), 2);
    if (!fallback.contains(QStringLiteral("damping")))
      fallback.insert(QStringLiteral("damping"), 3.1);
    if (!fallback.contains(QStringLiteral("min_deceleration")))
      fallback.insert(QStringLiteral("min_deceleration"), 1420.0);
    if (!fallback.contains(QStringLiteral("max_deceleration")))
      fallback.insert(QStringLiteral("max_deceleration"), 6000.0);

    for (const QString& key : InstantScroll::managedKeys())
    {
      const int index = fieldIndexForKey(key, -1);
      if (index < 0)
        continue;
      QVariant value = fallback.value(key);
      if (m_savedSmoothValuesValid && m_savedSmoothValues.contains(key))
        value = m_savedSmoothValues.value(key);
      m_document.setValue(index, value);
    }
  }

  applyDocumentToEditors();
  syncWheelEffect();
  updateDependencies();
  updateReport();
  setStatus(i18nd("smooth-scroll-settings", "Changes are not applied yet."), false);
  emit dirtyChanged(true);
}

void ConfigPage::refreshInstantDerivedValues()
{
  if (!m_instantActive)
    return;
  const double rate = InstantScroll::deceleration(wheelEffectInputs());
  if (!(rate > 0) || !std::isfinite(rate))
    return;
  for (const QString& key : {QStringLiteral("min_deceleration"),
                             QStringLiteral("max_deceleration")})
  {
    const int index = fieldIndexForKey(key, -1);
    if (index >= 0)
      m_document.setDerivedValue(index, rate);
  }
}

QWidget* ConfigPage::createFieldRow(int fieldIndex)
{
  const Field& field = m_document.fields().at(fieldIndex);
  const FieldMeta& meta = field.meta;
  const QString labelText = localizedLabel(meta);
  const QString descriptionText = localizedDescription(meta);

  auto* row = new QWidget(m_sectionsContent);
  row->setObjectName(fieldObjectName(meta.key, field.profile));
  auto* layout = new QHBoxLayout(row);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(8);

  auto* labelWidget = new QWidget(row);
  labelWidget->setFixedWidth(108);
  auto* labelLayout = new QHBoxLayout(labelWidget);
  labelLayout->setContentsMargins(0, 0, 0, 0);
  labelLayout->setSpacing(4);

  auto* label = new QLabel(labelText, labelWidget);
  label->setWordWrap(true);
  label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
  QFont labelFont = label->font();
  labelFont.setBold(true);
  label->setFont(labelFont);
  labelLayout->addWidget(label, 0, Qt::AlignTop);

  if (!descriptionText.isEmpty())
  {
    auto* help = new QToolButton(labelWidget);
    help->setObjectName(QStringLiteral("help_%1%2").arg(meta.key, profileName(field.profile)));
    help->setText(QStringLiteral("?"));
    help->setAutoRaise(true);
    help->setFixedSize(22, 22);
    help->setCursor(Qt::WhatsThisCursor);
    help->setToolTip(descriptionText);
    help->setAccessibleName(descriptionText);
    connect(help, &QToolButton::clicked, help, [help, descriptionText] {
      QToolTip::showText(help->mapToGlobal(QPoint(help->width() / 2, help->height())),
                         descriptionText,
                         help);
    });
    labelLayout->addWidget(help, 0, Qt::AlignTop);
  }
  labelLayout->addStretch(1);

  layout->addWidget(labelWidget, 0, Qt::AlignTop);

  QWidget* editor = createEditor(field, fieldIndex);
  editor->setObjectName(editorObjectName(meta.key, field.profile));
  editor->setAccessibleName(labelText);
  if (!descriptionText.isEmpty())
    editor->setToolTip(descriptionText);

  QSlider* slider = createValueSlider(field, editor, row);
  QWidget* control = editor;
  QToolButton* recordButton = nullptr;
  QToolButton* removeButton = nullptr;
  if (isKeyboardKeyField(meta.key))
  {
    // The line edit stays the field editor; the button only appends the key
    // that is pressed next, so typed input and recording share one value.
    control = new QWidget(row);
    auto* controlLayout = new QHBoxLayout(control);
    controlLayout->setContentsMargins(0, 0, 0, 0);
    controlLayout->setSpacing(4);
    controlLayout->addWidget(editor, 1);

    recordButton = new QToolButton(control);
    recordButton->setObjectName(recordObjectName(meta.key, field.profile));
    recordButton->setText(i18nd("smooth-scroll-settings", "Record"));
    recordButton->setCheckable(true);
    recordButton->setAutoRaise(true);
    recordButton->setToolTip(i18nd("smooth-scroll-settings",
                                   "Click, then press the key to add it to the list. "
                                   "Esc cancels."));
    recordButton->setAccessibleName(
        i18nd("smooth-scroll-settings", "Record a key for %1", labelText));
    controlLayout->addWidget(recordButton, 0, Qt::AlignVCenter);
    connect(recordButton, &QToolButton::clicked, this, [this, fieldIndex](bool checked) {
      if (checked)
        startKeyRecording(fieldIndex);
      else
        cancelKeyRecording();
    });

    removeButton = new QToolButton(control);
    removeButton->setObjectName(removeObjectName(meta.key, field.profile));
    removeButton->setText(i18nd("smooth-scroll-settings", "Remove"));
    removeButton->setAutoRaise(true);
    removeButton->setToolTip(
        i18nd("smooth-scroll-settings", "Remove the last key from the list."));
    removeButton->setAccessibleName(
        i18nd("smooth-scroll-settings", "Remove the last key from %1", labelText));
    controlLayout->addWidget(removeButton, 0, Qt::AlignVCenter);
    connect(removeButton, &QToolButton::clicked, this,
            [this, fieldIndex] { removeLastKey(fieldIndex); });
  }
  else if (slider || !meta.unit.isEmpty())
  {
    control = new QWidget(row);
    auto* controlLayout = new QHBoxLayout(control);
    controlLayout->setContentsMargins(0, 0, 0, 0);
    controlLayout->setSpacing(4);
    if (slider)
    {
      // The control block must start at the same x as every other field row, so
      // it takes the whole remaining width instead of being capped and centred.
      control->setMinimumWidth(100);
      control->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
      controlLayout->addWidget(slider, 1);
    }
    controlLayout->addWidget(editor, 0, Qt::AlignVCenter);
    if (!meta.unit.isEmpty())
    {
      auto* unit = new QLabel(meta.unit, control);
      unit->setObjectName(QStringLiteral("unit_%1%2").arg(meta.key, profileName(field.profile)));
      applySecondaryTextColor(unit);
      controlLayout->addWidget(unit, 0, Qt::AlignVCenter);
    }
  }

  if (slider)
  {
    layout->addWidget(control, 3);
  }
  else
    layout->addWidget(control, 0, Qt::AlignLeft | Qt::AlignVCenter);

  Editor entry;
  entry.fieldIndex = fieldIndex;
  entry.row = row;
  entry.editor = editor;
  entry.control = control;
  entry.slider = slider;
  entry.key = meta.key;
  entry.profile = field.profile;
  entry.baseToolTip = descriptionText;
  entry.recordButton = recordButton;
  entry.removeButton = removeButton;
  m_editors.push_back(entry);
  return row;
}

QSlider* ConfigPage::createValueSlider(const Field& field, QWidget* editor, QWidget* parent)
{
  const FieldMeta& meta = field.meta;
  if (!meta.hasRange || meta.maximum <= meta.minimum || !meta.enumValues.isEmpty())
    return nullptr;
  if (meta.type != QStringLiteral("int") && meta.type != QStringLiteral("float"))
    return nullptr;

  auto* slider = new QSlider(Qt::Horizontal, parent);
  slider->setObjectName(QStringLiteral("slider_%1%2").arg(meta.key, profileName(field.profile)));
  slider->setAccessibleName(localizedLabel(meta));
  slider->setMinimumWidth(40);

  if (meta.type == QStringLiteral("int"))
  {
    auto* spin = qobject_cast<QSpinBox*>(editor);
    if (!spin)
    {
      delete slider;
      return nullptr;
    }
    const int span = qRound(meta.maximum - meta.minimum);
    if (span <= 0)
    {
      delete slider;
      return nullptr;
    }
    slider->setRange(0, span);
    slider->setSingleStep(qMax(1, qRound(meta.step)));
    slider->setPageStep(qMax(1, span / 10));
    connect(slider, &QSlider::valueChanged, spin, [spin, meta](int position) {
      spin->setValue(qRound(valueForSliderPosition(meta, position)));
    });
    connect(spin, &QSpinBox::valueChanged, slider, [slider, meta](int value) {
      QSignalBlocker blocker(slider);
      slider->setValue(sliderPositionForValue(meta, value));
    });
    return slider;
  }

  auto* spin = qobject_cast<QDoubleSpinBox*>(editor);
  if (!spin)
  {
    delete slider;
    return nullptr;
  }
  slider->setRange(0, SliderResolution);
  slider->setSingleStep(qMax(1,
                             qRound(meta.step / (meta.maximum - meta.minimum) * SliderResolution)));
  slider->setPageStep(SliderResolution / 10);
  connect(slider, &QSlider::valueChanged, spin, [spin, meta](int position) {
    spin->setValue(valueForSliderPosition(meta, position));
  });
  connect(spin, &QDoubleSpinBox::valueChanged, slider, [slider, meta](double value) {
    QSignalBlocker blocker(slider);
    slider->setValue(sliderPositionForValue(meta, value));
  });
  return slider;
}

QWidget* ConfigPage::createEditor(const Field& field, int fieldIndex)
{
  const FieldMeta& meta = field.meta;
  if (meta.type == QStringLiteral("bool"))
  {
    auto* editor = new QCheckBox(this);
    editor->setProperty("fieldIndex", fieldIndex);
    editor->setProperty("fieldType", meta.type);
    connect(editor, &QCheckBox::toggled, this, [this, fieldIndex] {
      if (m_loading)
        return;
      QVariant value;
      if (!editorValue(fieldIndex, &value))
        return;
      if (m_document.setValue(fieldIndex, value))
      {
        refreshInstantDerivedValues();
        syncWheelEffect();
        updateDependencies();
        updateReport();
        setStatus(i18nd("smooth-scroll-settings", "Changes are not applied yet."), false);
        emit dirtyChanged(true);
      }
    });
    return editor;
  }

  if (meta.type == QStringLiteral("int") && !meta.enumValues.isEmpty())
  {
    auto* editor = new QComboBox(this);
    editor->setProperty("fieldIndex", fieldIndex);
    editor->setProperty("fieldType", QStringLiteral("enum"));
    const QStringList labels = enumLabels(meta);
    for (int index = 0; index < meta.enumValues.size(); ++index)
    {
      const QString label = index < labels.size() ? labels.at(index)
                                                  : QString::number(meta.enumValues.at(index));
      editor->addItem(label, meta.enumValues.at(index));
    }
    connect(editor, &QComboBox::currentIndexChanged, this, [this, fieldIndex] {
      if (m_loading)
        return;
      QVariant value;
      if (!editorValue(fieldIndex, &value))
        return;
      if (m_document.setValue(fieldIndex, value))
      {
        refreshInstantDerivedValues();
        syncWheelEffect();
        updateDependencies();
        updateReport();
        setStatus(i18nd("smooth-scroll-settings", "Changes are not applied yet."), false);
        emit dirtyChanged(true);
      }
    });
    return editor;
  }

  if (meta.type == QStringLiteral("int"))
  {
    auto* editor = new QSpinBox(this);
    editor->setProperty("fieldIndex", fieldIndex);
    editor->setProperty("fieldType", meta.type);
    editor->setKeyboardTracking(false);
    editor->setRange(meta.hasRange ? static_cast<int>(meta.minimum) : std::numeric_limits<int>::min() / 2,
                     meta.hasRange ? static_cast<int>(meta.maximum) : std::numeric_limits<int>::max() / 2);
    if (meta.hasRange || meta.step > 1)
      editor->setSingleStep(qMax(1, static_cast<int>(meta.step)));
    connect(editor, &QSpinBox::valueChanged, this, [this, fieldIndex] {
      if (m_loading)
        return;
      QVariant value;
      if (!editorValue(fieldIndex, &value))
        return;
      if (m_document.setValue(fieldIndex, value))
      {
        refreshInstantDerivedValues();
        syncWheelEffect();
        updateDependencies();
        updateReport();
        setStatus(i18nd("smooth-scroll-settings", "Changes are not applied yet."), false);
        emit dirtyChanged(true);
      }
    });
    return editor;
  }

  if (meta.type == QStringLiteral("float"))
  {
    auto* editor = new QDoubleSpinBox(this);
    editor->setProperty("fieldIndex", fieldIndex);
    editor->setProperty("fieldType", meta.type);
    editor->setKeyboardTracking(false);
    editor->setDecimals(3);
    editor->setSingleStep(meta.step > 0 ? meta.step : 0.1);
    editor->setRange(meta.hasRange ? meta.minimum : -1.0e9, meta.hasRange ? meta.maximum : 1.0e9);
    connect(editor, &QDoubleSpinBox::valueChanged, this, [this, fieldIndex] {
      if (m_loading)
        return;
      QVariant value;
      if (!editorValue(fieldIndex, &value))
        return;
      if (m_document.setValue(fieldIndex, value))
      {
        refreshInstantDerivedValues();
        syncWheelEffect();
        updateDependencies();
        updateReport();
        setStatus(i18nd("smooth-scroll-settings", "Changes are not applied yet."), false);
        emit dirtyChanged(true);
      }
    });
    return editor;
  }

  if (meta.type == QStringLiteral("enum"))
  {
    auto* editor = new QComboBox(this);
    editor->setProperty("fieldIndex", fieldIndex);
    editor->setProperty("fieldType", meta.type);
    const QStringList labels = enumLabels(meta);
    for (int index = 0; index < meta.enumValues.size(); ++index)
    {
      const QString label = index < labels.size() ? labels.at(index)
                                                  : QString::number(meta.enumValues.at(index));
      editor->addItem(label, meta.enumValues.at(index));
    }
    connect(editor, &QComboBox::currentIndexChanged, this, [this, fieldIndex] {
      if (m_loading)
        return;
      QVariant value;
      if (!editorValue(fieldIndex, &value))
        return;
      if (m_document.setValue(fieldIndex, value))
      {
        refreshInstantDerivedValues();
        syncWheelEffect();
        updateDependencies();
        updateReport();
        setStatus(i18nd("smooth-scroll-settings", "Changes are not applied yet."), false);
        emit dirtyChanged(true);
      }
    });
    return editor;
  }

  auto* editor = new QLineEdit(this);
  editor->setProperty("fieldIndex", fieldIndex);
  editor->setProperty("fieldType", meta.type);
  if (meta.type == QStringLiteral("hid-device-list"))
  {
    editor->setPlaceholderText(QStringLiteral("0x046d:0xc52b, 0x05ac:0x0250"));
    editor->setToolTip(i18nd("smooth-scroll-settings",
                             "One vendor:product pair per device, separated by commas."));
  }
  else if (meta.type == QStringLiteral("int-array"))
  {
    editor->setPlaceholderText(isKeyboardKeyField(meta.key)
                                   ? displayKeyArray(QVariantList{42, 54})
                                   : QStringLiteral("0, 1, 2"));
  }
  connect(editor, &QLineEdit::textChanged, this, [this, fieldIndex, editor] {
    if (m_loading)
      return;
    QVariant value;
    if (!editorValue(fieldIndex, &value))
    {
      editor->setProperty("invalid", true);
      editor->setStyleSheet(QStringLiteral("border: 1px solid #da4453;"));
      return;
    }
    editor->setProperty("invalid", false);
    editor->setStyleSheet(QString());
    if (m_document.setValue(fieldIndex, value))
    {
      updateDependencies();
      updateReport();
      setStatus(i18nd("smooth-scroll-settings", "Changes are not applied yet."), false);
      emit dirtyChanged(true);
    }
  });
  if (isKeyboardKeyField(meta.key))
  {
    // Rewrite the text with canonical key labels only when editing ends, so the
    // cursor never jumps while the user is typing.
    connect(editor, &QLineEdit::editingFinished, this, [this, fieldIndex, editor] {
      if (m_loading)
        return;
      QVariant value;
      if (!editorValue(fieldIndex, &value))
        return;
      const QString canonical = displayKeyArray(value.toList());
      if (canonical == editor->text())
        return;
      QSignalBlocker blocker(editor);
      editor->setText(canonical);
    });
  }
  return editor;
}

void ConfigPage::startKeyRecording(int fieldIndex)
{
  if (fieldIndex < 0 || fieldIndex >= m_document.fields().size())
    return;

  const Editor* entry = nullptr;
  for (const Editor& candidate : m_editors)
  {
    if (candidate.fieldIndex == fieldIndex)
    {
      entry = &candidate;
      break;
    }
  }
  if (!entry || !entry->recordButton || !isKeyboardKeyField(entry->key))
    return;
  auto* line = qobject_cast<QLineEdit*>(entry->editor);
  if (!line)
    return;
  if (m_recordingField == fieldIndex)
    return;

  cancelKeyRecording();

  m_recordingField = fieldIndex;
  m_recordingEditor = line;
  m_recordingButton = entry->recordButton;
  m_recordingPlaceholder = line->placeholderText();

  line->installEventFilter(this);
  line->setPlaceholderText(i18nd("smooth-scroll-settings",
                                 "Press the key to bind... (Esc cancels)"));
  {
    const QSignalBlocker blocker(m_recordingButton);
    m_recordingButton->setChecked(true);
  }
  line->setFocus(Qt::OtherFocusReason);
  // The grab only covers this application; desktop shortcuts such as Meta or
  // Ctrl combinations are still handled by the window manager.
  line->grabKeyboard();
  connect(qApp, &QApplication::focusChanged, this, &ConfigPage::handleFocusChanged,
          Qt::UniqueConnection);
  setStatus(i18nd("smooth-scroll-settings",
                  "Recording %1: press the key to bind, or press Esc to cancel.",
                  localizedLabel(m_document.fields().at(fieldIndex).meta)),
            false);
}

void ConfigPage::stopKeyRecording()
{
  m_recordingField = -1;
  if (m_recordingEditor)
    m_recordingEditor->setPlaceholderText(m_recordingPlaceholder);
  if (m_recordingButton)
  {
    const QSignalBlocker blocker(m_recordingButton);
    m_recordingButton->setChecked(false);
  }
}

void ConfigPage::cancelKeyRecording()
{
  const bool wasRecording = m_recordingField >= 0;
  stopKeyRecording();
  endKeyCapture();
  if (wasRecording)
    setStatus(i18nd("smooth-scroll-settings", "Key recording cancelled."), false);
}

void ConfigPage::endKeyCapture()
{
  disconnect(qApp, &QApplication::focusChanged, this, &ConfigPage::handleFocusChanged);
  if (m_recordingEditor)
  {
    m_recordingEditor->removeEventFilter(this);
    if (QWidget::keyboardGrabber() == m_recordingEditor)
      m_recordingEditor->releaseKeyboard();
  }
  m_recordingField = -1;
  m_recordingEditor = nullptr;
  m_recordingButton = nullptr;
  m_recordingPlaceholder.clear();
}

void ConfigPage::commitKeyRecording(int code)
{
  if (m_recordingField < 0 || code <= 0)
    return;

  const int fieldIndex = m_recordingField;
  QVariantList values = m_document.fields().at(fieldIndex).value.toList();
  const QString label = keyboardKeyLabel(code);
  if (values.contains(code))
  {
    stopKeyRecording();
    setStatus(i18nd("smooth-scroll-settings", "%1 is already in the list.", label), false);
    return;
  }

  values.push_back(code);
  if (!m_document.setValue(fieldIndex, values))
  {
    stopKeyRecording();
    return;
  }
  setKeyEditorText(m_recordingEditor, values);
  updateDependencies();
  updateReport();
  setStatus(i18nd("smooth-scroll-settings", "Added %1.", label), false);
  emit dirtyChanged(true);
  // Keep the grab and the event filter until the key is released so that key
  // repeat cannot leak characters into the line edit after the commit.
  stopKeyRecording();
}

void ConfigPage::removeLastKey(int fieldIndex)
{
  if (fieldIndex < 0 || fieldIndex >= m_document.fields().size())
    return;

  const Field& field = m_document.fields().at(fieldIndex);
  if (!isKeyboardKeyField(field.meta.key))
    return;
  if (m_recordingField == fieldIndex)
    cancelKeyRecording();

  QVariantList values = field.value.toList();
  if (values.isEmpty())
    return;

  const int removed = values.takeLast().toInt();
  if (!m_document.setValue(fieldIndex, values))
    return;
  for (const Editor& entry : m_editors)
  {
    if (entry.fieldIndex == fieldIndex)
    {
      setKeyEditorText(qobject_cast<QLineEdit*>(entry.editor), values);
      break;
    }
  }
  updateDependencies();
  updateReport();
  setStatus(i18nd("smooth-scroll-settings", "Removed %1.", keyboardKeyLabel(removed)), false);
  emit dirtyChanged(true);
}

void ConfigPage::handleFocusChanged(QWidget* old, QWidget* now)
{
  if (m_recordingField < 0 || old != m_recordingEditor)
    return;
  // Focus moves to the recording controls of this row are part of the flow:
  // the Record button toggles the capture off and Remove edits the list.
  if (now && now == m_recordingButton)
    return;
  for (const Editor& entry : m_editors)
  {
    if (entry.fieldIndex == m_recordingField && now && now == entry.removeButton)
      return;
  }
  cancelKeyRecording();
}

bool ConfigPage::eventFilter(QObject* watched, QEvent* event)
{
  if (watched != m_recordingEditor)
    return QWidget::eventFilter(watched, event);

  switch (event->type())
  {
  case QEvent::KeyPress:
  {
    auto* keyEvent = static_cast<QKeyEvent*>(event);
    if (keyEvent->isAutoRepeat())
      return true;
    if (m_recordingField < 0)
      return true;  // the key that finished the recording is still held down
    if (keyEvent->key() == Qt::Key_Escape)
    {
      cancelKeyRecording();
      return true;
    }
    const int code = evdevKeyCodeForEvent(*keyEvent,
                                          sessionKeyCodeSource(QGuiApplication::platformName()));
    if (code <= 0)
    {
      setStatus(i18nd("smooth-scroll-settings",
                      "That key cannot be bound. Press another key, or press Esc to cancel."),
                true);
      return true;
    }
    commitKeyRecording(code);
    return true;
  }
  case QEvent::KeyRelease:
    if (m_recordingField < 0)
      endKeyCapture();
    return true;
  case QEvent::ShortcutOverride:
    // Keep application shortcuts such as Ctrl+C from stealing the key.
    event->accept();
    return true;
  default:
    break;
  }
  return QWidget::eventFilter(watched, event);
}

QVariant ConfigPage::currentValue(int fieldIndex) const
{
  return m_document.fields().at(fieldIndex).value;
}

bool ConfigPage::editorValue(int fieldIndex, QVariant* value) const
{
  const Field& field = m_document.fields().at(fieldIndex);
  const FieldMeta& meta = field.meta;
  QWidget* editor = nullptr;
  for (const Editor& entry : m_editors)
    if (entry.fieldIndex == fieldIndex)
      editor = entry.editor;
  if (!editor)
    return false;

  if (meta.type == QStringLiteral("bool"))
  {
    *value = static_cast<QCheckBox*>(editor)->isChecked();
    return true;
  }
  if (meta.type == QStringLiteral("int") && !meta.enumValues.isEmpty())
  {
    auto* combo = static_cast<QComboBox*>(editor);
    if (combo->currentIndex() < 0)
      return false;
    *value = combo->currentData();
    return true;
  }
  if (meta.type == QStringLiteral("int"))
  {
    *value = static_cast<QSpinBox*>(editor)->value();
    return true;
  }
  if (meta.type == QStringLiteral("float"))
  {
    *value = static_cast<QDoubleSpinBox*>(editor)->value();
    return true;
  }
  if (meta.type == QStringLiteral("enum"))
  {
    auto* combo = static_cast<QComboBox*>(editor);
    if (combo->currentIndex() < 0)
      return false;
    *value = combo->currentData();
    return true;
  }

  auto* line = static_cast<QLineEdit*>(editor);
  const QString text = line->text().trimmed();
  if (meta.type == QStringLiteral("string"))
  {
    *value = line->text();
    return true;
  }
  if (meta.type == QStringLiteral("int-array"))
  {
    QVariantList values;
    if (isKeyboardKeyField(meta.key))
    {
      if (!parseKeyArray(text, &values))
        return false;
      *value = values;
      return true;
    }
    if (!text.isEmpty())
    {
      const QStringList parts = text.split(QRegularExpression(QStringLiteral("[,\\s]+")), Qt::SkipEmptyParts);
      for (const QString& part : parts)
      {
        bool ok = false;
        const int number = part.toInt(&ok);
        if (!ok)
          return false;
        values.push_back(number);
      }
    }
    *value = values;
    return true;
  }
  if (meta.type == QStringLiteral("hid-device-list"))
  {
    QVariantList devices;
    if (!text.isEmpty())
    {
      const QRegularExpression entryPattern(QStringLiteral(
          "^\\s*(0[xX][0-9a-fA-F]+|[0-9]+)\\s*[:/]\\s*(0[xX][0-9a-fA-F]+|[0-9]+)\\s*$"));
      for (const QString& part : text.split(',', Qt::SkipEmptyParts))
      {
        const QRegularExpressionMatch match = entryPattern.match(part);
        if (!match.hasMatch())
          return false;
        bool vendorOk = false;
        bool productOk = false;
        const QString vendorText = match.captured(1);
        const QString productText = match.captured(2);
        const uint vendor = vendorText.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive)
                                ? vendorText.mid(2).toUInt(&vendorOk, 16)
                                : vendorText.toUInt(&vendorOk, 10);
        const uint product = productText.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive)
                                 ? productText.mid(2).toUInt(&productOk, 16)
                                 : productText.toUInt(&productOk, 10);
        if (!vendorOk || !productOk || vendor > 0xffff || product > 0xffff)
          return false;
        devices.push_back(QVariantMap{{QStringLiteral("vendor_id"), vendor},
                                      {QStringLiteral("product_id"), product}});
      }
    }
    *value = devices;
    return true;
  }
  return false;
}

void ConfigPage::applyDocumentToEditors()
{
  m_loading = true;
  for (const Editor& entry : m_editors)
  {
    const Field& field = m_document.fields().at(entry.fieldIndex);
    const QVariant value = field.value;
    QWidget* editor = entry.editor;
    const QString type = field.meta.type;
    if (type == QStringLiteral("bool"))
    {
      QSignalBlocker blocker(editor);
      static_cast<QCheckBox*>(editor)->setChecked(value.toBool());
    }
    else if (type == QStringLiteral("int") && !field.meta.enumValues.isEmpty())
    {
      auto* combo = static_cast<QComboBox*>(editor);
      QSignalBlocker blocker(editor);
      const int index = combo->findData(value.toInt());
      if (index >= 0)
        combo->setCurrentIndex(index);
    }
    else if (type == QStringLiteral("int"))
    {
      QSignalBlocker blocker(editor);
      static_cast<QSpinBox*>(editor)->setValue(value.toInt());
    }
    else if (type == QStringLiteral("float"))
    {
      QSignalBlocker blocker(editor);
      static_cast<QDoubleSpinBox*>(editor)->setValue(value.toDouble());
    }
    else if (type == QStringLiteral("enum"))
    {
      auto* combo = static_cast<QComboBox*>(editor);
      QSignalBlocker blocker(editor);
      const int index = combo->findData(value.toInt());
      if (index >= 0)
        combo->setCurrentIndex(index);
    }
    else
    {
      auto* line = static_cast<QLineEdit*>(editor);
      QSignalBlocker blocker(editor);
      if (type == QStringLiteral("int-array"))
        line->setText(isKeyboardKeyField(field.meta.key) ? displayKeyArray(value.toList())
                                                         : displayArray(value.toList()));
      else if (type == QStringLiteral("hid-device-list"))
        line->setText(displayDevices(value.toList()));
      else
        line->setText(value.toString());
      line->setProperty("invalid", false);
      line->setStyleSheet(QString());
    }
    if (entry.slider)
    {
      QSignalBlocker blocker(entry.slider);
      entry.slider->setValue(sliderPositionForValue(field.meta, value.toDouble()));
    }
  }
  m_loading = false;
}

bool ConfigPage::valueForKey(const QString& key, int profile, QVariant* value) const
{
  const int index = fieldIndexForKey(key, profile);
  if (index < 0)
    return false;
  *value = m_document.fields().at(index).value;
  return true;
}

int ConfigPage::fieldIndexForKey(const QString& key, int profile) const
{
  const QVector<Field>& fields = m_document.fields();
  if (profile >= 0)
  {
    for (int index = 0; index < fields.size(); ++index)
      if (fields.at(index).profile == profile && fields.at(index).meta.key == key)
        return index;
  }
  const auto topLevel = m_topLevelByKey.constFind(key);
  if (topLevel != m_topLevelByKey.constEnd())
    return topLevel.value();
  return -1;
}

void ConfigPage::updateDependencies()
{
  for (const Editor& entry : m_editors)
  {
    const Field& field = m_document.fields().at(entry.fieldIndex);
    bool disabled = false;
    QString reason;
    const bool instantHidden = m_instantActive && entry.profile < 0
                               && InstantScroll::disabledKeys().contains(entry.key);
    if (instantHidden)
    {
      disabled = true;
      reason = i18nd("smooth-scroll-settings",
                     "Calculated automatically or unused in instant scrolling mode. "
                     "Switch to smooth scrolling to edit.");
    }
    if (!field.meta.dependsOn.isEmpty())
    {
      QVariant dependency;
      if (valueForKey(field.meta.dependsOn, entry.profile, &dependency) && !dependency.toBool())
      {
        disabled = true;
        const FieldMeta* meta = &field.meta;
        if (const FieldMeta* dependencyMeta = m_document.metadataFor(field.meta.dependsOn))
          meta = dependencyMeta;
        reason = i18nd("smooth-scroll-settings", "Requires %1.", localizedLabel(*meta));
      }
    }
    if (!field.meta.disabledWhen.isEmpty() && !disabled)
    {
      QVariant dependency;
      if (valueForKey(field.meta.disabledWhen, entry.profile, &dependency) && dependency.toBool())
      {
        disabled = true;
        const FieldMeta* meta = &field.meta;
        if (const FieldMeta* dependencyMeta = m_document.metadataFor(field.meta.disabledWhen))
          meta = dependencyMeta;
        reason = i18nd("smooth-scroll-settings", "Unavailable while %1 is enabled.", localizedLabel(*meta));
      }
    }
    QWidget* control = entry.control ? entry.control : entry.editor;
    const QString tip = disabled ? reason : entry.baseToolTip;
    control->setEnabled(!disabled);
    control->setToolTip(tip);
    entry.editor->setToolTip(tip);
    if (entry.row)
      entry.row->setVisible(!instantHidden);
  }

  if (m_wheelEffect)
  {
    QVariant passthrough;
    const bool disabled = valueForKey(QStringLiteral("wheel_passthrough"), -1, &passthrough)
                          && passthrough.toBool();
    m_wheelEffect->setEnabled(!disabled);
    QString tip = wheelEffectDescription(m_instantActive);
    if (disabled)
    {
      const FieldMeta* meta = m_document.metadataFor(QStringLiteral("wheel_passthrough"));
      tip = i18nd("smooth-scroll-settings", "Unavailable while %1 is enabled.",
                  meta ? localizedLabel(*meta) : QStringLiteral("wheel_passthrough"));
    }
    m_wheelEffect->setToolTip(tip);
    if (m_wheelEffectHelp)
      m_wheelEffectHelp->setToolTip(wheelEffectDescription(m_instantActive));
  }
}

bool ConfigPage::validateEditors(QString* error) const
{
  for (const Editor& entry : m_editors)
  {
    QVariant value;
    if (!editorValue(entry.fieldIndex, &value))
    {
      if (error)
        *error = i18nd("smooth-scroll-settings", "The value of %1 is invalid.",
                       localizedLabel(m_document.fields().at(entry.fieldIndex).meta));
      return false;
    }
  }
  return true;
}

bool ConfigPage::save()
{
  QString error;
  if (!validateEditors(&error))
  {
    setStatus(error, true);
    return false;
  }
  const QString path = configFilePath();
  const QString text = m_document.serialize();
  if (!saveConfigWithPrivileges(path, text, &error))
  {
    setStatus(i18nd("smooth-scroll-settings", "Saving failed: %1", error), true);
    return false;
  }

  QString reloadError;
  if (!m_document.loadText(text, &reloadError))
  {
    setStatus(i18nd("smooth-scroll-settings", "The file was saved, but reloading it failed: %1", reloadError), true);
    return false;
  }
  applyDocumentToEditors();
  syncWheelEffect();
  updateDependencies();
  setStatus(i18nd("smooth-scroll-settings",
                  "Saved. Restart the background service to apply the new settings."),
            false);
  emit dirtyChanged(false);
  emit saved();
  return true;
}

void ConfigPage::defaults()
{
  QFile file(QStringLiteral(":/config/smooth-scroll.toml"));
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
  {
    setStatus(i18nd("smooth-scroll-settings", "Built-in defaults are not available."), true);
    return;
  }
  ConfigDocument defaultsDocument;
  QString error;
  if (!defaultsDocument.loadText(QString::fromUtf8(file.readAll()), &error))
  {
    setStatus(i18nd("smooth-scroll-settings", "Built-in defaults are invalid: %1", error), true);
    return;
  }

  if (m_loadFailed)
  {
    // The file could not be parsed, so there are no editors to update. Replace
    // the broken document with the complete built-in defaults instead.
    m_document = defaultsDocument;
    for (int index = 0; index < m_document.fields().size(); ++index)
      m_document.setValue(index, m_document.fields().at(index).value);
    m_loadFailed = false;
    rebuildSections();
    applyDocumentToEditors();
    syncWheelEffect();
    updateDependencies();
    updateReport();
    setStatus(i18nd("smooth-scroll-settings", "Defaults restored. Click Apply to save them."), false);
    emit dirtyChanged(true);
    return;
  }

  for (int index = 0; index < m_document.fields().size(); ++index)
  {
    const Field& field = m_document.fields().at(index);
    const QVector<Field>& defaults = defaultsDocument.fields();
    for (const Field& defaultField : defaults)
    {
      if (defaultField.profile == field.profile && defaultField.meta.key == field.meta.key)
      {
        m_document.setValue(index, defaultField.value);
        break;
      }
    }
  }
  applyDocumentToEditors();
  syncWheelEffect();
  updateDependencies();
  updateReport();
  setStatus(i18nd("smooth-scroll-settings", "Defaults restored. Click Apply to save them."), false);
  emit dirtyChanged(true);
}

QVariantMap ConfigPage::simulationValues(const ConfigDocument& document) const
{
  static const QStringList keys = {
      QStringLiteral("wheel_passthrough"),
      QStringLiteral("smooth_mode"),
      QStringLiteral("wheel_tick_distance"),
      QStringLiteral("tick_interval_microseconds"),
      QStringLiteral("min_deceleration"),
      QStringLiteral("max_deceleration"),
      QStringLiteral("initial_speed"),
      QStringLiteral("speed_factor"),
      QStringLiteral("speed_smooth_window_microseconds"),
      QStringLiteral("max_speed_change_lowerbound"),
      QStringLiteral("min_speed_change_upperbound"),
      QStringLiteral("min_speed_change_ratio"),
      QStringLiteral("max_speed_change_ratio"),
      QStringLiteral("damping"),
      QStringLiteral("use_reverse_scroll_braking"),
      QStringLiteral("max_reverse_scroll_braking_microseconds"),
      QStringLiteral("max_reverse_scroll_braking_times"),
      QStringLiteral("reverse_scroll_intent_window_microseconds"),
  };

  QVariantMap values;
  for (const Field& field : document.fields())
  {
    if (field.profile < 0 && keys.contains(field.meta.key))
      values.insert(field.meta.key, field.value);
  }
  return values;
}

void ConfigPage::cacheDefaultValues()
{
  QFile file(QStringLiteral(":/config/smooth-scroll.toml"));
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    return;
  ConfigDocument defaults;
  QString error;
  if (defaults.loadText(QString::fromUtf8(file.readAll()), &error))
    m_defaultValues = simulationValues(defaults);
}

void ConfigPage::updateReport()
{
  if (m_report)
    m_report->setValues(simulationValues(m_document), m_defaultValues);
}

bool ConfigPage::isDirty() const
{
  return m_document.isDirty();
}

QString ConfigPage::statusMessage() const
{
  return m_status;
}

void ConfigPage::setStatus(const QString& text, bool error)
{
  m_status = text;
  m_statusLabel->setText(text);
  applyStatusTextColor(m_statusLabel, error);
}

}  // namespace SmoothScrollSettings
