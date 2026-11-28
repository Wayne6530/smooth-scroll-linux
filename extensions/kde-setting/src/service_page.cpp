// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "service_page.h"

#include "config_writer.h"
#include "secondary_text.h"

#include <QCheckBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollBar>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QTextCursor>
#include <QTimer>
#include <QVBoxLayout>
#include <KLocalizedString>

namespace SmoothScrollSettings
{
namespace
{

const QString ServiceName = QStringLiteral("org.freedesktop.systemd1");
const QString ManagerPath = QStringLiteral("/org/freedesktop/systemd1");
const QString ManagerInterface = QStringLiteral("org.freedesktop.systemd1.Manager");
const QString UnitName = QStringLiteral("smooth-scroll.service");
constexpr int ActionTimeoutMs = 120000;
constexpr int MinimumLogPanelHeight = 30;
constexpr int MaximumLogPanelHeight = 480;
constexpr int MinimumLogPageHeight = 312;
constexpr int LogRefreshIntervalMs = 10000;

QString stateText(ServiceState state)
{
  switch (state)
  {
  case ServiceState::Running:
    return i18nd("smooth-scroll-settings", "Running");
  case ServiceState::Stopped:
    return i18nd("smooth-scroll-settings", "Stopped");
  case ServiceState::NotInstalled:
    return i18nd("smooth-scroll-settings", "Not installed");
  case ServiceState::PermissionDenied:
    return i18nd("smooth-scroll-settings", "Permission denied");
  case ServiceState::Unknown:
    break;
  }
  return i18nd("smooth-scroll-settings", "Unknown");
}

QString activeStateText(const QString& state)
{
  if (state == QStringLiteral("failed"))
    return i18nd("smooth-scroll-settings", "Failed");
  return stateText(serviceStateFromActiveState(state, true));
}

QString autostartStateText(const QString& state)
{
  return state == QStringLiteral("enabled") ? i18nd("smooth-scroll-settings", "Enabled")
                                            : i18nd("smooth-scroll-settings", "Disabled");
}

QString unitFileStateText(const QString& state)
{
  if (state == QStringLiteral("static"))
    return i18nd("smooth-scroll-settings", "Static");
  if (state == QStringLiteral("masked"))
    return i18nd("smooth-scroll-settings", "Masked");
  return state;
}

}  // namespace

ServicePage::ServicePage(QWidget* parent)
  : QWidget(parent)
{
  buildUi();

  m_logProcess = new QProcess(this);
  connect(m_logProcess, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus status) {
    if (!m_logView)
      return;
    const QString output = QString::fromUtf8(m_logProcess->readAllStandardOutput()).trimmed();
    const QString errors = QString::fromUtf8(m_logProcess->readAllStandardError()).trimmed();
    const QString defaultPlaceholder = i18nd("smooth-scroll-settings", "No log entries.");
    const bool noEntries = output.isEmpty() || output == QStringLiteral("-- No entries --");
    if (status != QProcess::NormalExit || exitCode != 0)
    {
      if (!output.isEmpty())
      {
        setLogText(output);
        return;
      }
      const QString detail = errors.isEmpty()
                               ? i18nd("smooth-scroll-settings", "journalctl exited with code %1.",
                                       QString::number(exitCode))
                               : errors;
      setLogText(i18nd("smooth-scroll-settings", "The service log could not be read: %1", detail));
      return;
    }
    if (noEntries)
    {
      if (errors.contains(QStringLiteral("not seeing messages")) ||
          errors.contains(QStringLiteral("insufficient permissions"), Qt::CaseInsensitive))
      {
        setLogText(i18nd("smooth-scroll-settings",
                         "The system journal is not readable by the current user. "
                         "Add the user to the systemd-journal group and log in again."));
      }
      else
      {
        setLogText(QString());
      }
      return;
    }
    m_logView->setPlaceholderText(defaultPlaceholder);
    setLogText(output);
  });
  connect(m_logProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
    if (error != QProcess::FailedToStart || !m_logView)
      return;
    setLogText(i18nd("smooth-scroll-settings",
                     "The service log could not be read: journalctl is not available."));
  });
  m_logTimer = new QTimer(this);
  m_logTimer->setInterval(LogRefreshIntervalMs);
  connect(m_logTimer, &QTimer::timeout, this, &ServicePage::refreshLog);

  refresh();
  m_timer = new QTimer(this);
  m_timer->setInterval(5000);
  connect(m_timer, &QTimer::timeout, this, [this] { refresh(true); });
  m_timer->start();
}

QString ServicePage::unitName() const
{
  return UnitName;
}

void ServicePage::buildUi()
{
  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);

  auto* serviceBox = new QGroupBox(i18nd("smooth-scroll-settings", "Background service"), this);
  serviceBox->setObjectName(QStringLiteral("servicePage"));
  auto* serviceLayout = new QVBoxLayout(serviceBox);

  m_stateLabel = new QLabel(serviceBox);
  m_stateLabel->setObjectName(QStringLiteral("serviceStatus"));
  QFont stateFont = m_stateLabel->font();
  stateFont.setBold(true);
  m_stateLabel->setFont(stateFont);
  serviceLayout->addWidget(m_stateLabel);

  m_detailLabel = new QLabel(serviceBox);
  m_detailLabel->setObjectName(QStringLiteral("serviceDetail"));
  m_detailLabel->setWordWrap(true);
  m_detailLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
  serviceLayout->addWidget(m_detailLabel);

  auto* buttons = new QHBoxLayout;
  m_startButton = new QPushButton(i18nd("smooth-scroll-settings", "Start"), serviceBox);
  m_startButton->setObjectName(QStringLiteral("startService"));
  connect(m_startButton, &QPushButton::clicked, this, [this] {
    runUnitAction(QStringLiteral("StartUnit"), i18nd("smooth-scroll-settings", "The service was started."));
  });
  buttons->addWidget(m_startButton);

  m_stopButton = new QPushButton(i18nd("smooth-scroll-settings", "Stop"), serviceBox);
  m_stopButton->setObjectName(QStringLiteral("stopService"));
  connect(m_stopButton, &QPushButton::clicked, this, [this] {
    const auto answer = QMessageBox::question(this,
                                              i18nd("smooth-scroll-settings", "Stop Smooth Scroll?"),
                                              i18nd("smooth-scroll-settings",
                                                    "Stopping the service disables smooth scrolling until it is started again."));
    if (answer != QMessageBox::Yes)
      return;
    runUnitAction(QStringLiteral("StopUnit"), i18nd("smooth-scroll-settings", "The service was stopped."));
  });
  buttons->addWidget(m_stopButton);

  m_restartButton = new QPushButton(i18nd("smooth-scroll-settings", "Restart"), serviceBox);
  m_restartButton->setObjectName(QStringLiteral("restartService"));
  connect(m_restartButton, &QPushButton::clicked, this, [this] {
    runUnitAction(QStringLiteral("RestartUnit"),
                  i18nd("smooth-scroll-settings", "The service was restarted with the current configuration."));
  });
  buttons->addWidget(m_restartButton);

  m_refreshButton = new QPushButton(i18nd("smooth-scroll-settings", "Refresh"), serviceBox);
  m_refreshButton->setObjectName(QStringLiteral("refreshService"));
  connect(m_refreshButton, &QPushButton::clicked, this, &ServicePage::refresh);
  buttons->addWidget(m_refreshButton);
  buttons->addStretch(1);
  serviceLayout->addLayout(buttons);

  m_autostart = new QCheckBox(i18nd("smooth-scroll-settings", "Start automatically at boot"), serviceBox);
  m_autostart->setObjectName(QStringLiteral("autostartService"));
  m_startButton->setEnabled(false);
  m_stopButton->setEnabled(false);
  m_restartButton->setEnabled(false);
  m_autostart->setEnabled(false);
  connect(m_autostart, &QCheckBox::clicked, this, [this](bool checked) {
    if (m_autostartBusy)
      return;
    setAutostart(checked);
  });
  serviceLayout->addWidget(m_autostart);

  m_messageLabel = new QLabel(serviceBox);
  m_messageLabel->setObjectName(QStringLiteral("errorMessage"));
  m_messageLabel->setWordWrap(true);
  m_messageLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
  serviceLayout->addWidget(m_messageLabel);
  layout->addWidget(serviceBox);

  m_configNote = new QLabel(this);
  m_configNote->setObjectName(QStringLiteral("configNote"));
  m_configNote->setWordWrap(true);
  m_configNote->setText(i18nd("smooth-scroll-settings",
                              "The daemon reads %1 only at startup. Use Restart after changing the configuration.",
                              configFilePath()));
  applySecondaryTextColor(m_configNote);
  layout->addWidget(m_configNote);

  m_logBox = new QGroupBox(this);
  m_logBox->setObjectName(QStringLiteral("serviceLogBox"));
  m_logBox->setMinimumHeight(MinimumLogPanelHeight);
  m_logBox->setMaximumHeight(MaximumLogPanelHeight);
  auto* logLayout = new QHBoxLayout(m_logBox);
  logLayout->setContentsMargins(6, 1, 6, 1);
  logLayout->setSpacing(6);

  auto* logTitle = new QLabel(i18nd("smooth-scroll-settings", "Service log"), m_logBox);
  logTitle->setObjectName(QStringLiteral("serviceLogTitle"));
  QFont titleFont = logTitle->font();
  titleFont.setBold(true);
  logTitle->setFont(titleFont);
  logLayout->addWidget(logTitle, 0, Qt::AlignTop | Qt::AlignLeft);

  m_logView = new QPlainTextEdit(m_logBox);
  m_logView->setObjectName(QStringLiteral("serviceLog"));
  m_logView->setReadOnly(true);
  m_logView->setUndoRedoEnabled(false);
  m_logView->setMaximumBlockCount(400);
  m_logView->setMinimumHeight(24);
  m_logView->setMaximumHeight(MaximumLogPanelHeight);
  m_logView->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
  m_logView->setPlaceholderText(i18nd("smooth-scroll-settings", "No log entries."));
  m_logView->setAccessibleName(i18nd("smooth-scroll-settings", "Service log"));
  logLayout->addWidget(m_logView, 1);

  layout->addWidget(m_logBox);
  layout->addStretch(1);
  m_logBox->setVisible(false);
}

void ServicePage::resizeEvent(QResizeEvent* event)
{
  QWidget::resizeEvent(event);
  updateLogVisibility();
}

void ServicePage::showEvent(QShowEvent* event)
{
  QWidget::showEvent(event);
  watchHost();
  scheduleLogVisibilityUpdate();
  refreshLog();
}

void ServicePage::hideEvent(QHideEvent* event)
{
  if (m_logTimer)
    m_logTimer->stop();
  QWidget::hideEvent(event);
}

bool ServicePage::eventFilter(QObject* watched, QEvent* event)
{
  if (watched == m_watchedHost &&
      (event->type() == QEvent::Resize || event->type() == QEvent::Show))
    scheduleLogVisibilityUpdate();
  return QWidget::eventFilter(watched, event);
}

void ServicePage::watchHost()
{
  QWidget* host = window();
  if (host == this || host == m_watchedHost)
    return;
  if (m_watchedHost)
    m_watchedHost->removeEventFilter(this);
  m_watchedHost = host;
  if (m_watchedHost)
    m_watchedHost->installEventFilter(this);
}

void ServicePage::scheduleLogVisibilityUpdate()
{
  if (m_logUpdateScheduled)
    return;
  m_logUpdateScheduled = true;
  QTimer::singleShot(0, this, [this]() {
    m_logUpdateScheduled = false;
    updateLogVisibility();
  });
}

void ServicePage::updateLogVisibility()
{
  if (!m_logBox)
    return;

  if (layout())
    layout()->activate();
  const QRect visible = visibleRegion().boundingRect();
  const int visibleHeight = visible.isValid() && !visible.isEmpty() ? visible.height() : height();
  const int noteBottom = m_configNote ? m_configNote->geometry().bottom() + 1 : 0;
  const int availableHeight = visibleHeight - noteBottom - 4;
  const bool pageVisible = isVisible();
  const bool shouldShow = visibleHeight >= MinimumLogPageHeight &&
                          (!pageVisible || noteBottom <= 0 ||
                           availableHeight >= MinimumLogPanelHeight);
  const bool wasHidden = m_logBox->isHidden();
  if (shouldShow && pageVisible)
  {
    const int panelHeight = noteBottom > 0
                                ? qBound(MinimumLogPanelHeight, availableHeight, MaximumLogPanelHeight)
                                : qBound(MinimumLogPanelHeight, visibleHeight - 8, MaximumLogPanelHeight);
    if (m_logBox->height() != panelHeight)
      m_logBox->setFixedHeight(panelHeight);
  }
  if (shouldShow == wasHidden)
    m_logBox->setVisible(shouldShow);

  if (!shouldShow || !isVisible())
  {
    if (m_logTimer)
      m_logTimer->stop();
    return;
  }

  if (m_logTimer && !m_logTimer->isActive())
    m_logTimer->start();
  if (wasHidden)
    refreshLog();
}

void ServicePage::refreshLog()
{
  if (!m_logBox || !m_logView || !m_logProcess)
    return;
  if (m_logBox->isHidden() || !isVisible())
    return;
  if (m_logProcess->state() != QProcess::NotRunning)
    return;

  m_logProcess->start(QStringLiteral("journalctl"),
                      {QStringLiteral("--no-pager"), QStringLiteral("-u"), unitName(),
                       QStringLiteral("-n"), QStringLiteral("80"),
                       QStringLiteral("--output=short-iso")});
}

void ServicePage::setLogText(const QString& text)
{
  if (!m_logView)
    return;

  QScrollBar* bar = m_logView->verticalScrollBar();
  const bool atEnd = bar->value() >= bar->maximum();
  m_logView->setPlainText(text);
  if (!text.isEmpty() && atEnd)
  {
    m_logView->moveCursor(QTextCursor::End);
    m_logView->ensureCursorVisible();
  }
}

bool ServicePage::callManager(const QString& method, const QVariantList& arguments, QDBusMessage* reply,
                              QString* errorName, QString* errorMessage, int timeoutMs)
{
  QDBusMessage message = QDBusMessage::createMethodCall(ServiceName, ManagerPath, ManagerInterface, method);
  message.setArguments(arguments);
  // systemd checks this D-Bus flag before asking PolicyKit to start an
  // interactive authentication agent. Without it, StartUnit/StopUnit return
  // "Interactive authentication required" immediately instead of showing the
  // password dialog.
  message.setInteractiveAuthorizationAllowed(true);
  *reply = QDBusConnection::systemBus().call(message, QDBus::BlockWithGui, timeoutMs);
  if (reply->type() == QDBusMessage::ErrorMessage)
  {
    *errorName = reply->errorName();
    *errorMessage = reply->errorMessage();
    return false;
  }
  return true;
}

bool ServicePage::refresh(bool quiet)
{
  if (m_busy)
    return false;
  if (!quiet)
    refreshLog();
  setBusy(true, quiet);
  if (!quiet)
    setMessage(QString(), false);
  m_unitPath.clear();
  m_unitFileState.clear();
  m_activeState.clear();

  if (!QDBusConnection::systemBus().isConnected())
  {
    setState(ServiceState::Unknown,
             i18nd("smooth-scroll-settings", "The system D-Bus is not available."));
    setBusy(false, quiet);
    return false;
  }

  QDBusMessage reply;
  QString errorName;
  QString errorMessage;
  if (!callManager(QStringLiteral("LoadUnit"), {UnitName}, &reply, &errorName, &errorMessage))
  {
    handleCallError(QStringLiteral("LoadUnit"), errorName, errorMessage);
    setBusy(false, quiet);
    return false;
  }

  m_unitPath = reply.arguments().value(0).value<QDBusObjectPath>().path();
  if (m_unitPath.isEmpty())
  {
    setState(ServiceState::NotInstalled,
             i18nd("smooth-scroll-settings", "%1 is not installed.", UnitName));
    setBusy(false, quiet);
    return false;
  }

  if (!callManager(QStringLiteral("GetUnitFileState"), {UnitName}, &reply, &errorName, &errorMessage))
  {
    handleCallError(QStringLiteral("GetUnitFileState"), errorName, errorMessage);
    setBusy(false, quiet);
    return false;
  }
  m_unitFileState = reply.arguments().value(0).toString();

  QDBusMessage property = QDBusMessage::createMethodCall(
      ServiceName, m_unitPath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
  property.setArguments({QStringLiteral("org.freedesktop.systemd1.Unit"), QStringLiteral("ActiveState")});
  reply = QDBusConnection::systemBus().call(property, QDBus::BlockWithGui, 30000);
  if (reply.type() == QDBusMessage::ErrorMessage)
  {
    handleCallError(QStringLiteral("Get"), reply.errorName(), reply.errorMessage());
    setBusy(false, quiet);
    return false;
  }
  m_activeState = reply.arguments().value(0).value<QDBusVariant>().variant().toString();

  const QString detail = i18nd("smooth-scroll-settings", "Unit state: %1 · Autostart: %2",
                               activeStateText(m_activeState), autostartStateText(m_unitFileState));
  setState(serviceStateFromActiveState(m_activeState, true), detail);
  setBusy(false, quiet);
  return true;
}

void ServicePage::handleCallError(const QString& method, const QString& errorName, const QString& errorMessage)
{
  if (isMissingUnitError(errorName))
  {
    setState(ServiceState::NotInstalled, i18nd("smooth-scroll-settings", "%1 is not installed.", UnitName));
    return;
  }
  if (isAuthorizationError(errorName))
  {
    setState(ServiceState::PermissionDenied,
             i18nd("smooth-scroll-settings",
                   "Authorization was cancelled or denied. The service state was not changed."));
    setMessage(errorMessage, true);
    return;
  }
  QString detail = errorMessage;
  if (detail.isEmpty())
    detail = i18nd("smooth-scroll-settings", "The systemd request %1 failed.", method);
  setState(ServiceState::Unknown, detail);
  setMessage(detail, true);
}

void ServicePage::setState(ServiceState state, const QString& detail)
{
  m_state = state;
  m_stateLabel->setText(stateText(state));
  m_detailLabel->setText(detail);

  if (m_unitFileState == QStringLiteral("static") || m_unitFileState == QStringLiteral("masked"))
  {
    m_autostart->setToolTip(i18nd("smooth-scroll-settings",
                                  "This unit cannot be enabled or disabled because its file state is %1.",
                                  unitFileStateText(m_unitFileState)));
  }
  else
  {
    m_autostart->setToolTip(QString());
  }

  m_autostartBusy = true;
  {
    QSignalBlocker blocker(m_autostart);
    m_autostart->setChecked(m_unitFileState == QStringLiteral("enabled"));
  }
  m_autostartBusy = false;

  applyState();
}

void ServicePage::applyState()
{
  const bool installed = m_state == ServiceState::Running || m_state == ServiceState::Stopped;
  m_startButton->setEnabled(!m_busy && installed && m_state == ServiceState::Stopped);
  m_stopButton->setEnabled(!m_busy && installed && m_state == ServiceState::Running);
  m_restartButton->setEnabled(!m_busy && installed);
  m_refreshButton->setEnabled(!m_busy);

  const bool autostartAllowed = !m_busy && installed &&
                                m_unitFileState != QStringLiteral("static") &&
                                m_unitFileState != QStringLiteral("masked");
  m_autostart->setEnabled(autostartAllowed);
}

void ServicePage::setBusy(bool busy, bool quiet)
{
  m_busy = busy;
  applyState();
  if (busy && !quiet)
  {
    m_stateLabel->setText(i18nd("smooth-scroll-settings", "Checking…"));
    m_detailLabel->setText(i18nd("smooth-scroll-settings", "Contacting systemd…"));
  }
}

void ServicePage::setMessage(const QString& message, bool error)
{
  m_messageLabel->setText(message);
  applyStatusTextColor(m_messageLabel, error);
}

void ServicePage::runUnitAction(const QString& method, const QString& successMessage)
{
  if (m_busy)
    return;
  setBusy(true);
  setMessage(QString(), false);

  QDBusMessage reply;
  QString errorName;
  QString errorMessage;
  if (!callManager(method, {UnitName, QStringLiteral("replace")}, &reply, &errorName, &errorMessage,
                   ActionTimeoutMs))
  {
    handleCallError(method, errorName, errorMessage);
    setBusy(false);
    return;
  }
  setBusy(false);
  if (refresh())
    setMessage(successMessage, false);
}

void ServicePage::setAutostart(bool enabled)
{
  if (m_busy || m_autostartBusy)
    return;
  if (!enabled)
  {
    const auto answer = QMessageBox::question(
        this,
        i18nd("smooth-scroll-settings", "Disable Smooth Scroll at boot?"),
        i18nd("smooth-scroll-settings",
              "The background service will no longer start automatically when the computer starts."));
    if (answer != QMessageBox::Yes)
    {
      QSignalBlocker blocker(m_autostart);
      m_autostart->setChecked(true);
      return;
    }
  }

  m_autostartBusy = true;
  setBusy(true, true);
  setMessage(QString(), false);

  QDBusMessage reply;
  QString errorName;
  QString errorMessage;
  bool ok = false;
  if (enabled)
  {
    ok = callManager(QStringLiteral("EnableUnitFiles"),
                     {QStringList{UnitName}, false, true}, &reply, &errorName, &errorMessage, ActionTimeoutMs);
  }
  else
  {
    ok = callManager(QStringLiteral("DisableUnitFiles"), {QStringList{UnitName}, false}, &reply, &errorName,
                     &errorMessage, ActionTimeoutMs);
  }

  m_autostartBusy = false;
  setBusy(false, true);
  if (!ok)
  {
    {
      QSignalBlocker blocker(m_autostart);
      m_autostart->setChecked(m_unitFileState == QStringLiteral("enabled"));
    }
    handleCallError(enabled ? QStringLiteral("EnableUnitFiles") : QStringLiteral("DisableUnitFiles"), errorName,
                    errorMessage);
    if (!errorMessage.isEmpty())
      setMessage(errorMessage, true);
    return;
  }

  if (refresh())
  {
    setMessage(enabled ? i18nd("smooth-scroll-settings", "The service will start automatically at boot.")
                       : i18nd("smooth-scroll-settings", "The service will no longer start automatically at boot."),
               false);
  }
}

}  // namespace SmoothScrollSettings