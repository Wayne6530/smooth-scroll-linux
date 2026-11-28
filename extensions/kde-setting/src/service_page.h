// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

#include "service_state.h"

#include <QPointer>
#include <QVariantList>
#include <QWidget>

class QDBusMessage;

class QCheckBox;
class QEvent;
class QHideEvent;
class QGroupBox;
class QLabel;
class QPlainTextEdit;
class QProcess;
class QPushButton;
class QResizeEvent;
class QShowEvent;
class QTimer;

namespace SmoothScrollSettings
{

class ServicePage : public QWidget
{
  Q_OBJECT

public:
  explicit ServicePage(QWidget* parent = nullptr);

  bool refresh(bool quiet = false);
  QString unitName() const;

protected:
  void resizeEvent(QResizeEvent* event) override;
  void showEvent(QShowEvent* event) override;
  void hideEvent(QHideEvent* event) override;
  bool eventFilter(QObject* watched, QEvent* event) override;

private:
  void buildUi();
  void watchHost();
  void scheduleLogVisibilityUpdate();
  void updateLogVisibility();
  void refreshLog();
  void setLogText(const QString& text);
  void setBusy(bool busy, bool quiet = false);
  void applyState();
  void setState(ServiceState state, const QString& detail);
  void setMessage(const QString& message, bool error);
  void runUnitAction(const QString& method, const QString& successMessage);
  void setAutostart(bool enabled);
  bool callManager(const QString& method, const QVariantList& arguments, QDBusMessage* reply,
                   QString* errorName, QString* errorMessage, int timeoutMs = 30000);
  void handleCallError(const QString& method, const QString& errorName, const QString& errorMessage);

  QLabel* m_stateLabel = nullptr;
  QLabel* m_detailLabel = nullptr;
  QLabel* m_messageLabel = nullptr;
  QLabel* m_configNote = nullptr;
  QGroupBox* m_logBox = nullptr;
  QPlainTextEdit* m_logView = nullptr;
  QProcess* m_logProcess = nullptr;
  QTimer* m_logTimer = nullptr;
  QPushButton* m_startButton = nullptr;
  QPushButton* m_stopButton = nullptr;
  QPushButton* m_restartButton = nullptr;
  QPushButton* m_refreshButton = nullptr;
  QCheckBox* m_autostart = nullptr;
  QTimer* m_timer = nullptr;
  QPointer<QWidget> m_watchedHost;
  bool m_logUpdateScheduled = false;

  ServiceState m_state = ServiceState::Unknown;
  QString m_unitPath;
  QString m_activeState;
  QString m_unitFileState;
  bool m_busy = false;
  bool m_autostartBusy = false;
};

}  // namespace SmoothScrollSettings