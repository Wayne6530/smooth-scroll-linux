// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

#include "config_document.h"

#include <QHash>
#include <QVector>
#include <QWidget>

class QLabel;
class QListWidget;
class QPushButton;
class QSlider;
class QStackedWidget;

namespace SmoothScrollSettings
{

class ConfigPage : public QWidget
{
  Q_OBJECT

public:
  explicit ConfigPage(QWidget* parent = nullptr);

  bool load();
  bool save();
  void defaults();
  bool isDirty() const;
  QString statusMessage() const;
  ConfigDocument& document() { return m_document; }

Q_SIGNALS:
  void dirtyChanged(bool dirty);
  void saved();

private:
  struct Editor
  {
    int fieldIndex = -1;
    QWidget* row = nullptr;
    QWidget* editor = nullptr;
    QWidget* control = nullptr;
    QSlider* slider = nullptr;
    QString baseToolTip;
    QString key;
    int profile = -1;
  };

  void buildUi();
  void rebuildPages();
  void clearPages();
  QWidget* createGroupPage(const QString& title, const QVector<int>& fieldIndices, int profile);
  QWidget* createFieldRow(int fieldIndex);
  QWidget* createEditor(const Field& field, int fieldIndex);
  QSlider* createValueSlider(const Field& field, QWidget* editor, QWidget* parent);
  void applyDocumentToEditors();
  void updateDependencies();
  void updateStatus();
  void setStatus(const QString& text, bool error);
  QVariant currentValue(int fieldIndex) const;
  bool editorValue(int fieldIndex, QVariant* value) const;
  bool validateEditors(QString* error) const;
  bool valueForKey(const QString& key, int profile, QVariant* value) const;
  int fieldIndexForKey(const QString& key, int profile) const;
  QString groupTitle(const QString& group) const;

  ConfigDocument m_document;
  QVector<Editor> m_editors;
  QHash<QString, int> m_topLevelByKey;
  QLabel* m_statusLabel = nullptr;
  QLabel* m_pathLabel = nullptr;
  QListWidget* m_sectionList = nullptr;
  QStackedWidget* m_pages = nullptr;
  QPushButton* m_reloadButton = nullptr;
  QPushButton* m_defaultsButton = nullptr;
  QString m_status;
  bool m_loading = false;
  bool m_loadFailed = false;
};

}  // namespace SmoothScrollSettings