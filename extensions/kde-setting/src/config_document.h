// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

#include <QHash>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVector>

namespace SmoothScrollSettings
{

struct FieldMeta
{
  QString key;
  QString group;
  QString labelEn;
  QString labelZh;
  QString descEn;
  QString descZh;
  QString type;
  QString unit;
  QString disabledWhen;
  QString dependsOn;
  double minimum = 0;
  double maximum = 0;
  double step = 1;
  bool hasRange = false;
  QVector<int> enumValues;
  QStringList enumLabelsEn;
  QStringList enumLabelsZh;
};

struct Field
{
  FieldMeta meta;
  QVariant value;
  int line = -1;
  int continuationLines = 0;
  int valueStart = 0;
  int valueLength = 0;
  int profile = -1;
  bool dirty = false;
};

struct Profile
{
  QString name;
  int headerLine = -1;
  QVector<int> fieldIndices;
};

// Edits a smooth-scroll.toml file in place. Comments, ordering, blank lines and
// unknown keys are preserved; only values changed through setValue() are rewritten.
class ConfigDocument
{
public:
  bool loadFile(const QString& path, QString* error);
  bool loadText(const QString& text, QString* error);
  QString serialize() const;

  const QVector<Field>& fields() const { return m_fields; }
  QVector<Field>& fields() { return m_fields; }
  const QVector<Profile>& profiles() const { return m_profiles; }
  QStringList groups() const;
  QVector<int> fieldsInGroup(const QString& group) const;
  const FieldMeta* metadataFor(const QString& key) const;
  bool setValue(int index, const QVariant& value);
  // Writes a derived preset value without the metadata range/enum checks.
  // Used where the documented configuration intentionally stores computed
  // values outside the editor ranges (instant scrolling deceleration).
  bool setDerivedValue(int index, const QVariant& value);

  bool isDirty() const;
  bool isEmpty() const { return m_lines.isEmpty(); }
  QString sourcePath() const { return m_sourcePath; }

private:
  bool parse(QString* error);
  QString serializeValue(const Field& field, QString* error) const;
  bool parseValue(const FieldMeta& meta, const QString& raw, QVariant* value, QString* error) const;

  QStringList m_lines;
  QVector<Field> m_fields;
  QVector<Profile> m_profiles;
  QHash<QString, FieldMeta> m_metadata;
  QString m_sourcePath;
};

bool preferChineseLabels();
QString localizedLabel(const FieldMeta& meta, bool chinese = preferChineseLabels());
QString localizedDescription(const FieldMeta& meta, bool chinese = preferChineseLabels());
QString defaultConfigResourcePath();
QString displayValue(const Field& field);
bool isDeviceRuleArray(const QString& text);
QString deviceFilterTextError(const QString& text);

}  // namespace SmoothScrollSettings