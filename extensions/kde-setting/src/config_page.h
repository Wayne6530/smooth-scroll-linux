// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

#include "config_document.h"

#include <QHash>
#include <QVariantMap>
#include <QVector>
#include <QWidget>

class QComboBox;
class QLabel;
class QPushButton;
class QScrollArea;
class QSlider;
class QResizeEvent;
class QSplitter;
class QToolButton;
class QVBoxLayout;

namespace SmoothScrollSettings
{

class KeyBindingEdit;
class LiveScrollPane;
class ScrollReportWidget;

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
    QToolButton* recordButton = nullptr;
    QToolButton* removeButton = nullptr;
  };

  void buildUi();
  void rebuildSections();
  void clearSections();
  QWidget* createSection(const QString& title, const QString& sectionId,
                         const QVector<int>& fieldIndices, int profile, bool expanded);
  QWidget* createWheelEffectRow();
  QWidget* createFieldRow(int fieldIndex);
  QWidget* createEditor(const Field& field, int fieldIndex);
  QSlider* createValueSlider(const Field& field, QWidget* editor, QWidget* parent);
  void applyDocumentToEditors();
  void syncWheelEffect();
  void setInstantPreset(bool instant);
  void refreshInstantDerivedValues();
  QVariantMap wheelEffectInputs() const;
  void updateDependencies();
  void updateStatus();
  void setStatus(const QString& text, bool error);
  QVariant currentValue(int fieldIndex) const;
  bool editorValue(int fieldIndex, QVariant* value) const;
  bool validateEditors(QString* error) const;
  bool valueForKey(const QString& key, int profile, QVariant* value) const;
  int fieldIndexForKey(const QString& key, int profile) const;
  QString groupTitle(const QString& group) const;
  void updateReport();
  void updateLiveTestVisibility(bool visible);
  void startKeyRecording(int fieldIndex);
  void removeLastKey(int fieldIndex);
  void handleFocusChanged(QWidget* old, QWidget* now);
  void stopKeyRecording();
  void cancelKeyRecording();
  void endKeyCapture();
  void commitKeyRecording(int code);
  bool eventFilter(QObject* watched, QEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  QVariantMap simulationValues(const ConfigDocument& document) const;
  void cacheDefaultValues();

  ConfigDocument m_document;
  QVector<Editor> m_editors;
  QHash<QString, int> m_topLevelByKey;
  QLabel* m_statusLabel = nullptr;
  QLabel* m_pathLabel = nullptr;
  QScrollArea* m_sectionsScroll = nullptr;
  QWidget* m_sectionsContent = nullptr;
  QVBoxLayout* m_sectionsLayout = nullptr;
  QVector<QPushButton*> m_sectionHeaders;
  ScrollReportWidget* m_report = nullptr;
  QComboBox* m_wheelEffect = nullptr;
  QToolButton* m_wheelEffectHelp = nullptr;
  QSplitter* m_splitter = nullptr;
  LiveScrollPane* m_livePane = nullptr;
  QToolButton* m_liveToggle = nullptr;
  int m_livePaneWidth = 240;
  bool m_livePanePinned = false;
  bool m_livePanePinnedWide = false;
  QPushButton* m_reloadButton = nullptr;
  QPushButton* m_defaultsButton = nullptr;
  QVariantMap m_defaultValues;
  QVariantMap m_savedSmoothValues;
  bool m_savedSmoothValuesValid = false;
  bool m_instantActive = false;
  int m_recordingField = -1;
  KeyBindingEdit* m_recordingEditor = nullptr;
  QToolButton* m_recordingButton = nullptr;
  QString m_recordingPlaceholder;
  QString m_status;
  bool m_loading = false;
  bool m_loadFailed = false;
};

}  // namespace SmoothScrollSettings