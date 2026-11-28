// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "config_document.h"

#include <QFile>
#include <QLocale>
#include <QRegularExpression>
#include <QVariantList>
#include <QVariantMap>
#include <cmath>

namespace SmoothScrollSettings
{
namespace
{

QString annotationValue(const QHash<QString, QString>& values, const QString& key)
{
  return values.value(key).trimmed();
}

FieldMeta metaFromAnnotations(const QHash<QString, QString>& values, const QString& key)
{
  FieldMeta meta;
  meta.key = key;
  meta.group = annotationValue(values, "group");
  if (meta.group.isEmpty())
    meta.group = "general";
  meta.labelEn = annotationValue(values, "label-en");
  meta.labelZh = annotationValue(values, "label-zh");
  meta.descEn = annotationValue(values, "desc-en");
  meta.descZh = annotationValue(values, "desc-zh");
  meta.type = annotationValue(values, "type");
  meta.unit = annotationValue(values, "unit");
  meta.disabledWhen = annotationValue(values, "disabled-when");
  meta.dependsOn = annotationValue(values, "depends-on");
  if (values.contains("min"))
  {
    meta.minimum = annotationValue(values, "min").toDouble();
    meta.hasRange = true;
  }
  if (values.contains("max"))
  {
    meta.maximum = annotationValue(values, "max").toDouble();
    meta.hasRange = true;
  }
  if (values.contains("step"))
    meta.step = annotationValue(values, "step").toDouble();
  if (meta.step <= 0)
    meta.step = 1;

  const QStringList enumValues = annotationValue(values, "enum").split('|', Qt::SkipEmptyParts);
  const QStringList labelsEn = annotationValue(values, "enum-labels-en").split('|', Qt::SkipEmptyParts);
  const QStringList labelsZh = annotationValue(values, "enum-labels-zh").split('|', Qt::SkipEmptyParts);
  for (const QString& entry : enumValues)
  {
    bool ok = false;
    const int number = entry.trimmed().toInt(&ok);
    if (ok)
      meta.enumValues.push_back(number);
  }
  const auto parseLabels = [](const QStringList& labels) {
    QStringList result;
    for (const QString& entry : labels)
    {
      const qsizetype equals = entry.indexOf('=');
      result.push_back(equals >= 0 ? entry.mid(equals + 1).trimmed() : entry.trimmed());
    }
    return result;
  };
  meta.enumLabelsEn = parseLabels(labelsEn);
  meta.enumLabelsZh = parseLabels(labelsZh);
  return meta;
}

QString stripQuotes(QString raw)
{
  raw = raw.trimmed();
  if (raw.size() >= 2 && raw.startsWith('"') && raw.endsWith('"'))
  {
    raw = raw.mid(1, raw.size() - 2);
    raw.replace("\\\"", "\"");
    raw.replace("\\\\", "\\");
    raw.replace("\\n", "\n");
  }
  return raw;
}

bool parseHexOrDecimal(const QString& text, uint* value)
{
  const QString trimmed = text.trimmed();
  bool ok = false;
  if (trimmed.startsWith("0x", Qt::CaseInsensitive))
    *value = trimmed.mid(2).toUInt(&ok, 16);
  else
    *value = trimmed.toUInt(&ok, 10);
  return ok;
}

}  // namespace

bool ConfigDocument::loadFile(const QString& path, QString* error)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
  {
    if (error)
      *error = QStringLiteral("Cannot read %1: %2").arg(path, file.errorString());
    return false;
  }
  const QString text = QString::fromUtf8(file.readAll());
  const bool loaded = loadText(text, error);
  if (loaded)
    m_sourcePath = path;
  return loaded;
}

bool ConfigDocument::loadText(const QString& text, QString* error)
{
  m_lines = text.split('\n');
  m_fields.clear();
  m_profiles.clear();
  m_metadata.clear();
  m_sourcePath.clear();

  if (m_lines.size() <= 1 && m_lines.value(0).trimmed().isEmpty())
  {
    if (error)
      *error = QStringLiteral("The configuration file is empty.");
    return false;
  }
  return parse(error);
}

bool ConfigDocument::parse(QString* error)
{
  const QRegularExpression annotationPattern(QStringLiteral("^\\s*#\\s*@([A-Za-z0-9_-]+)\\s*:\\s*(.*?)\\s*$"));
  const QRegularExpression keyPattern(QStringLiteral("^([A-Za-z_][A-Za-z0-9_]*)\\s*=\\s*(.*)$"));
  const QRegularExpression profilePattern(QStringLiteral("^\\s*\\[\\[profiles\\]\\]\\s*$"));

  QHash<QString, QString> pending;
  int currentProfile = -1;
  int currentProfileHeader = -1;
  bool sawConfigVersion = false;

  for (int index = 0; index < m_lines.size(); ++index)
  {
    const QString& line = m_lines[index];
    const QRegularExpressionMatch annotationMatch = annotationPattern.match(line);
    if (annotationMatch.hasMatch())
    {
      pending.insert(annotationMatch.captured(1), annotationMatch.captured(2));
      continue;
    }

    if (profilePattern.match(line).hasMatch())
    {
      if (currentProfile >= 0)
        m_profiles[currentProfile].headerLine = currentProfileHeader;
      Profile profile;
      profile.headerLine = index;
      currentProfile = m_profiles.size();
      currentProfileHeader = index;
      m_profiles.push_back(profile);
      pending.clear();
      continue;
    }

    const QRegularExpressionMatch keyMatch = keyPattern.match(line);
    if (!keyMatch.hasMatch())
    {
      if (!line.trimmed().startsWith('#'))
        pending.clear();
      continue;
    }

    const QString key = keyMatch.captured(1);
    QString raw = keyMatch.captured(2);
    const int rawStart = keyMatch.capturedStart(2);
    while (!raw.isEmpty() && raw.endsWith(' ') )
      raw.chop(1);

    Field field;
    field.meta = metaFromAnnotations(pending, key);
    field.profile = currentProfile;
    field.line = index;
    field.valueStart = rawStart;
    field.valueLength = raw.size();

    if (currentProfile < 0)
    {
      if (field.meta.type.isEmpty() || field.meta.labelEn.isEmpty())
      {
        pending.clear();
        continue;
      }
      m_metadata.insert(key, field.meta);
    }
    else
    {
      if (field.meta.type.isEmpty())
      {
        const auto inherited = m_metadata.constFind(key);
        if (inherited != m_metadata.constEnd())
          field.meta = inherited.value();
      }
      if (field.meta.type.isEmpty() && key == QStringLiteral("name"))
      {
        field.meta.key = key;
        field.meta.group = QStringLiteral("profiles");
        field.meta.type = QStringLiteral("string");
        field.meta.labelEn = QStringLiteral("Profile name");
        field.meta.labelZh = QStringLiteral("配置名称");
      }
      if (field.meta.type.isEmpty())
      {
        pending.clear();
        continue;
      }
    }

    if (!parseValue(field.meta, raw, &field.value, nullptr))
    {
      pending.clear();
      continue;
    }

    const int fieldIndex = m_fields.size();
    m_fields.push_back(field);
    if (currentProfile >= 0)
    {
      m_profiles[currentProfile].fieldIndices.push_back(fieldIndex);
      if (key == QStringLiteral("name"))
        m_profiles[currentProfile].name = field.value.toString();
    }
    if (field.meta.key == QStringLiteral("config_version"))
      sawConfigVersion = true;
    pending.clear();
  }

  if (!sawConfigVersion)
  {
    // @config_version is attached to no key, so inspect the raw header instead.
    for (const QString& line : m_lines)
    {
      if (line.contains(QStringLiteral("@config_version:")))
      {
        sawConfigVersion = true;
        break;
      }
    }
  }
  if (!sawConfigVersion)
  {
    if (error)
      *error = QStringLiteral("This file does not look like a Smooth Scroll configuration file.");
    return false;
  }
  if (m_fields.isEmpty())
  {
    if (error)
      *error = QStringLiteral("No editable settings were found in this configuration file.");
    return false;
  }
  return true;
}

bool ConfigDocument::parseValue(const FieldMeta& meta, const QString& raw, QVariant* value, QString* error) const
{
  const QString trimmed = raw.trimmed();
  if (meta.type == QStringLiteral("bool"))
  {
    if (trimmed != QStringLiteral("true") && trimmed != QStringLiteral("false"))
    {
      if (error)
        *error = QStringLiteral("%1 is not a boolean.").arg(meta.key);
      return false;
    }
    *value = trimmed == QStringLiteral("true");
    return true;
  }
  if (meta.type == QStringLiteral("int"))
  {
    bool ok = false;
    const qlonglong number = trimmed.toLongLong(&ok);
    if (!ok)
    {
      if (error)
        *error = QStringLiteral("%1 is not an integer.").arg(meta.key);
      return false;
    }
    *value = number;
    return true;
  }
  if (meta.type == QStringLiteral("float"))
  {
    bool ok = false;
    const double number = trimmed.toDouble(&ok);
    if (!ok || !std::isfinite(number))
    {
      if (error)
        *error = QStringLiteral("%1 is not a number.").arg(meta.key);
      return false;
    }
    *value = number;
    return true;
  }
  if (meta.type == QStringLiteral("string"))
  {
    *value = stripQuotes(trimmed);
    return true;
  }
  if (meta.type == QStringLiteral("int-array"))
  {
    if (!trimmed.startsWith('[') || !trimmed.endsWith(']'))
    {
      if (error)
        *error = QStringLiteral("%1 is not an array.").arg(meta.key);
      return false;
    }
    QVariantList values;
    const QString content = trimmed.mid(1, trimmed.size() - 2).trimmed();
    if (!content.isEmpty())
    {
      for (const QString& part : content.split(',', Qt::SkipEmptyParts))
      {
        bool ok = false;
        const int number = part.trimmed().toInt(&ok);
        if (!ok)
        {
          if (error)
            *error = QStringLiteral("%1 contains a non-integer value.").arg(meta.key);
          return false;
        }
        values.push_back(number);
      }
    }
    *value = values;
    return true;
  }
  if (meta.type == QStringLiteral("hid-device-list"))
  {
    if (!trimmed.startsWith('[') || !trimmed.endsWith(']'))
    {
      if (error)
        *error = QStringLiteral("%1 is not an array.").arg(meta.key);
      return false;
    }
    QVariantList devices;
    const QRegularExpression entryPattern(QStringLiteral("\\{([^}]*)\\}"));
    const QRegularExpression idPattern(
        QStringLiteral("(vendor_id|product_id)\\s*=\\s*(0[xX][0-9a-fA-F]+|[0-9]+)"));
    auto entry = entryPattern.globalMatch(trimmed);
    while (entry.hasNext())
    {
      const QString body = entry.next().captured(1);
      uint vendor = 0;
      uint product = 0;
      bool hasVendor = false;
      bool hasProduct = false;
      auto id = idPattern.globalMatch(body);
      while (id.hasNext())
      {
        const auto match = id.next();
        uint parsed = 0;
        if (!parseHexOrDecimal(match.captured(2), &parsed))
          continue;
        if (match.captured(1) == QStringLiteral("vendor_id"))
        {
          vendor = parsed;
          hasVendor = true;
        }
        else
        {
          product = parsed;
          hasProduct = true;
        }
      }
      if (!hasVendor || !hasProduct)
      {
        if (error)
          *error = QStringLiteral("%1 contains an invalid device entry.").arg(meta.key);
        return false;
      }
      QVariantMap device;
      device.insert(QStringLiteral("vendor_id"), vendor);
      device.insert(QStringLiteral("product_id"), product);
      devices.push_back(device);
    }
    *value = devices;
    return true;
  }

  if (error)
    *error = QStringLiteral("%1 uses an unsupported type: %2").arg(meta.key, meta.type);
  return false;
}

QString ConfigDocument::serializeValue(const Field& field, QString* error) const
{
  const FieldMeta& meta = field.meta;
  if (meta.type == QStringLiteral("bool"))
    return field.value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
  if (meta.type == QStringLiteral("int"))
    return QString::number(field.value.toLongLong());
  if (meta.type == QStringLiteral("float"))
  {
    QString number = QString::number(field.value.toDouble(), 'g', 12);
    if (!number.contains('.') && !number.contains('e') && !number.contains('E'))
      number += QStringLiteral(".0");
    return number;
  }
  if (meta.type == QStringLiteral("string"))
  {
    QString escaped = field.value.toString();
    escaped.replace('\\', QStringLiteral("\\\\"));
    escaped.replace('"', QStringLiteral("\\\""));
    return QStringLiteral("\"%1\"").arg(escaped);
  }
  if (meta.type == QStringLiteral("int-array"))
  {
    QStringList parts;
    for (const QVariant& item : field.value.toList())
      parts.push_back(QString::number(item.toInt()));
    return QStringLiteral("[%1]").arg(parts.join(QStringLiteral(", ")));
  }
  if (meta.type == QStringLiteral("hid-device-list"))
  {
    QStringList entries;
    for (const QVariant& item : field.value.toList())
    {
      const QVariantMap device = item.toMap();
      entries.push_back(QStringLiteral("{ vendor_id = 0x%1, product_id = 0x%2 }")
                            .arg(device.value(QStringLiteral("vendor_id")).toUInt(), 4, 16, QLatin1Char('0'))
                            .arg(device.value(QStringLiteral("product_id")).toUInt(), 4, 16, QLatin1Char('0')));
    }
    return QStringLiteral("[%1]").arg(entries.join(QStringLiteral(", ")));
  }
  if (error)
    *error = QStringLiteral("Unsupported setting type: %1").arg(meta.type);
  return {};
}

QString ConfigDocument::serialize() const
{
  QStringList output = m_lines;
  for (const Field& field : m_fields)
  {
    if (!field.dirty || field.line < 0 || field.line >= output.size())
      continue;
    QString line = output[field.line];
    QString error;
    const QString value = serializeValue(field, &error);
    if (value.isNull())
      continue;
    line.replace(field.valueStart, field.valueLength, value);
    output[field.line] = line;
  }
  return output.join('\n');
}

bool ConfigDocument::setValue(int index, const QVariant& value)
{
  if (index < 0 || index >= m_fields.size())
    return false;
  Field& field = m_fields[index];
  if (field.meta.hasRange && (field.meta.type == QStringLiteral("int") ||
                              field.meta.type == QStringLiteral("float")))
  {
    bool ok = false;
    const double number = value.toDouble(&ok);
    if (!ok || number < field.meta.minimum || number > field.meta.maximum)
      return false;
  }
  if (field.meta.type == QStringLiteral("int") && !field.meta.enumValues.isEmpty())
  {
    bool ok = false;
    const int number = value.toInt(&ok);
    if (!ok || !field.meta.enumValues.contains(number))
      return false;
  }
  Field candidate = field;
  candidate.value = value;
  QString error;
  serializeValue(candidate, &error);
  if (!error.isEmpty())
    return false;
  field.value = value;
  field.dirty = true;
  return true;
}

bool ConfigDocument::setDerivedValue(int index, const QVariant& value)
{
  if (index < 0 || index >= m_fields.size())
    return false;
  Field& field = m_fields[index];
  Field candidate = field;
  candidate.value = value;
  QString error;
  serializeValue(candidate, &error);
  if (!error.isEmpty())
    return false;
  field.value = value;
  field.dirty = true;
  return true;
}

QStringList ConfigDocument::groups() const
{
  QStringList result;
  for (const Field& field : m_fields)
  {
    if (field.profile < 0 && !field.meta.group.isEmpty() && !result.contains(field.meta.group))
      result.push_back(field.meta.group);
  }
  return result;
}

QVector<int> ConfigDocument::fieldsInGroup(const QString& group) const
{
  QVector<int> result;
  for (int index = 0; index < m_fields.size(); ++index)
  {
    if (m_fields[index].profile < 0 && m_fields[index].meta.group == group)
      result.push_back(index);
  }
  return result;
}

const FieldMeta* ConfigDocument::metadataFor(const QString& key) const
{
  const auto iterator = m_metadata.constFind(key);
  return iterator == m_metadata.constEnd() ? nullptr : &iterator.value();
}

bool ConfigDocument::isDirty() const
{
  for (const Field& field : m_fields)
  {
    if (field.dirty)
      return true;
  }
  return false;
}

bool preferChineseLabels()
{
  const QString language = qEnvironmentVariable("LANGUAGE");
  if (!language.isEmpty())
    return language.split(':').first().startsWith(QStringLiteral("zh"), Qt::CaseInsensitive);
  return QLocale::system().language() == QLocale::Chinese;
}

QString localizedLabel(const FieldMeta& meta, bool chinese)
{
  if (chinese && !meta.labelZh.isEmpty())
    return meta.labelZh;
  if (!meta.labelEn.isEmpty())
    return meta.labelEn;
  return meta.key;
}

QString localizedDescription(const FieldMeta& meta, bool chinese)
{
  if (chinese && !meta.descZh.isEmpty())
    return meta.descZh;
  return meta.descEn;
}

QString defaultConfigResourcePath()
{
  return QStringLiteral(":/config/smooth-scroll.toml");
}

QString displayValue(const Field& field)
{
  const FieldMeta& meta = field.meta;
  if (meta.type == QStringLiteral("bool"))
    return field.value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
  if (meta.type == QStringLiteral("int"))
    return QString::number(field.value.toLongLong());
  if (meta.type == QStringLiteral("float"))
    return QString::number(field.value.toDouble(), 'g', 12);
  if (meta.type == QStringLiteral("string"))
    return field.value.toString();
  if (meta.type == QStringLiteral("int-array"))
  {
    QStringList parts;
    for (const QVariant& item : field.value.toList())
      parts.push_back(QString::number(item.toInt()));
    return parts.join(QStringLiteral(", "));
  }
  if (meta.type == QStringLiteral("hid-device-list"))
  {
    QStringList parts;
    for (const QVariant& item : field.value.toList())
    {
      const QVariantMap device = item.toMap();
      parts.push_back(QStringLiteral("%1:%2")
                          .arg(device.value(QStringLiteral("vendor_id")).toUInt(), 4, 16, QLatin1Char('0'))
                          .arg(device.value(QStringLiteral("product_id")).toUInt(), 4, 16, QLatin1Char('0')));
    }
    return parts.join(QStringLiteral(", "));
  }
  return field.value.toString();
}

}  // namespace SmoothScrollSettings