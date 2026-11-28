// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "config_page.h"

#include "config_writer.h"
#include "secondary_text.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPoint>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>
#include <KLocalizedString>

#include <limits>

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

QString fieldObjectName(const QString& key, int profile)
{
  return profile >= 0 ? QStringLiteral("field_profile%1_%2").arg(profile).arg(key)
                      : QStringLiteral("field_%1").arg(key);
}

QString profileName(int profile)
{
  return profile >= 0 ? QStringLiteral("profile%1").arg(profile) : QString();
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

  auto* splitter = new QSplitter(Qt::Horizontal, this);
  m_sectionList = new QListWidget(splitter);
  m_sectionList->setObjectName(QStringLiteral("configSections"));
  m_sectionList->setMinimumWidth(170);
  m_sectionList->setMaximumWidth(200);
  m_pages = new QStackedWidget(splitter);
  m_pages->setObjectName(QStringLiteral("configPages"));
  splitter->addWidget(m_sectionList);
  splitter->addWidget(m_pages);
  splitter->setStretchFactor(0, 0);
  splitter->setStretchFactor(1, 1);
  splitter->setSizes(QList<int>{200, 390});
  layout->addWidget(splitter, 1);

  connect(m_sectionList, &QListWidget::currentRowChanged, m_pages, &QStackedWidget::setCurrentIndex);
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
    clearPages();
    auto* message = new QLabel(i18nd("smooth-scroll-settings",
                                     "The configuration could not be loaded: %1", error),
                               m_pages);
    message->setWordWrap(true);
    message->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_pages->addWidget(message);
    m_sectionList->clear();
    setStatus(i18nd("smooth-scroll-settings",
                    "Fix the file or restore the default configuration, then reload."),
              true);
    m_loading = false;
    m_loadFailed = true;
    emit dirtyChanged(false);
    return false;
  }

  m_loadFailed = false;
  rebuildPages();
  applyDocumentToEditors();
  updateDependencies();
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

void ConfigPage::clearPages()
{
  m_editors.clear();
  m_topLevelByKey.clear();
  while (m_pages->count() > 0)
  {
    QWidget* page = m_pages->widget(0);
    m_pages->removeWidget(page);
    page->deleteLater();
  }
  m_sectionList->clear();
}

void ConfigPage::rebuildPages()
{
  clearPages();
  const QVector<Field>& fields = m_document.fields();
  for (int index = 0; index < fields.size(); ++index)
    if (fields.at(index).profile < 0)
      m_topLevelByKey.insert(fields.at(index).meta.key, index);

  const QStringList groups = m_document.groups();
  for (const QString& group : groups)
  {
    const QVector<int> indices = m_document.fieldsInGroup(group);
    if (indices.isEmpty())
      continue;
    const QString title = groupTitle(group);
    m_pages->addWidget(createGroupPage(title, indices, -1));
    m_sectionList->addItem(title);
  }

  const QVector<Profile>& profiles = m_document.profiles();
  for (int profile = 0; profile < profiles.size(); ++profile)
  {
    const Profile& entry = profiles.at(profile);
    const QString title = i18nd("smooth-scroll-settings", "Profile: %1", entry.name);
    m_pages->addWidget(createGroupPage(title, entry.fieldIndices, profile));
    m_sectionList->addItem(title);
  }

  if (m_sectionList->count() > 0)
  {
    m_sectionList->setCurrentRow(0);
    m_pages->setCurrentIndex(0);
  }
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

QWidget* ConfigPage::createGroupPage(const QString& title, const QVector<int>& fieldIndices, int profile)
{
  auto* scroll = new QScrollArea(m_pages);
  scroll->setWidgetResizable(true);
  scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  scroll->setFrameShape(QFrame::NoFrame);

  auto* content = new QWidget(scroll);
  auto* layout = new QVBoxLayout(content);
  layout->setContentsMargins(12, 8, 20, 8);
  layout->setSpacing(10);

  auto* heading = new QLabel(title, content);
  QFont headingFont = heading->font();
  headingFont.setBold(true);
  headingFont.setPointSizeF(headingFont.pointSizeF() + 2.0);
  heading->setFont(headingFont);
  heading->setObjectName(QStringLiteral("pageHeading"));
  layout->addWidget(heading);

  for (int index : fieldIndices)
    layout->addWidget(createFieldRow(index));
  layout->addStretch(1);

  scroll->setWidget(content);
  scroll->setObjectName(QStringLiteral("scroll_%1%2").arg(title, profileName(profile)));
  return scroll;
}

QWidget* ConfigPage::createFieldRow(int fieldIndex)
{
  const Field& field = m_document.fields().at(fieldIndex);
  const FieldMeta& meta = field.meta;
  const QString labelText = localizedLabel(meta);
  const QString descriptionText = localizedDescription(meta);

  auto* row = new QWidget(m_pages);
  row->setObjectName(fieldObjectName(meta.key, field.profile));
  auto* layout = new QHBoxLayout(row);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(8);

  auto* labelWidget = new QWidget(row);
  labelWidget->setFixedWidth(132);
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
  if (slider || !meta.unit.isEmpty())
  {
    control = new QWidget(row);
    auto* controlLayout = new QHBoxLayout(control);
    controlLayout->setContentsMargins(0, 0, 0, 0);
    controlLayout->setSpacing(4);
    if (slider)
    {
      control->setMinimumWidth(160);
      control->setMaximumWidth(440);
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
    // The spacer pins the label to the left; without it a capped control
    // would let the layout center the whole row at wide widths.
    layout->addStretch(1);
    layout->addWidget(control, 3);
  }
  else
    layout->addWidget(control, 0, Qt::AlignRight | Qt::AlignVCenter);

  Editor entry;
  entry.fieldIndex = fieldIndex;
  entry.row = row;
  entry.editor = editor;
  entry.control = control;
  entry.slider = slider;
  entry.key = meta.key;
  entry.profile = field.profile;
  entry.baseToolTip = descriptionText;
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
  slider->setMinimumWidth(50);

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
        updateDependencies();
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
    const QStringList labels = preferChineseLabels() ? meta.enumLabelsZh : meta.enumLabelsEn;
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
        updateDependencies();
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
        updateDependencies();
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
        updateDependencies();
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
    const QStringList labels = preferChineseLabels() ? meta.enumLabelsZh : meta.enumLabelsEn;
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
        updateDependencies();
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
    editor->setPlaceholderText(QStringLiteral("0, 1, 2"));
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
      setStatus(i18nd("smooth-scroll-settings", "Changes are not applied yet."), false);
      emit dirtyChanged(true);
    }
  });
  return editor;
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
        line->setText(displayArray(value.toList()));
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
    rebuildPages();
    applyDocumentToEditors();
    updateDependencies();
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
  updateDependencies();
  setStatus(i18nd("smooth-scroll-settings", "Defaults restored. Click Apply to save them."), false);
  emit dirtyChanged(true);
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
