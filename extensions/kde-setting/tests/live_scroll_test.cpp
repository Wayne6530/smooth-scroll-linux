// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "live_scroll.h"
#include "secondary_text.h"

#include <smooth_scroll/ipc_protocol.h>

#include <QApplication>
#include <QFile>
#include <QLabel>
#include <QListView>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTextStream>
#include <QToolButton>

#include <unistd.h>

#include <cstddef>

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

bool createSegment(const QString& path)
{
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly))
    return false;
  return file.resize(static_cast<qint64>(sizeof(smooth_scroll::SmoothScrollIPC)));
}

bool writeWord(const QString& path, int offset, quint32 value)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadWrite) || !file.seek(offset))
    return false;
  return file.write(reinterpret_cast<const char*>(&value), sizeof(value))
      == static_cast<qint64>(sizeof(value));
}

QVariant lastValue(LiveScrollModel* model, int role)
{
  if (!model || model->rowCount() == 0)
    return {};
  return model->data(model->index(model->rowCount() - 1), role);
}

}  // namespace

int main(int argc, char** argv)
{
  // The assertions below inspect the English source strings; pin the locale so
  // an installed translation cannot change the expected wording.
  qputenv("LC_ALL", "C");
  qputenv("LANGUAGE", "C");

  QApplication application(argc, argv);

  QTemporaryDir directory;
  check(directory.isValid(), "temporary directory exists");
  if (!directory.isValid())
    return 1;

  const QString path = directory.filePath(QStringLiteral("smooth-scroll-ipc"));
  check(createSegment(path), "a temporary IPC segment can be created");
  qputenv("SMOOTH_SCROLL_SHM", path.toUtf8());
  check(LiveScrollPane::defaultSourcePath() == path, "SMOOTH_SCROLL_SHM redirects the source");

  LiveScrollPane pane;
  pane.setSourcePath(path);
  pane.resize(240, 420);
  pane.show();
  QTest::qWait(30);

  LiveScrollModel* model = pane.model();
  QListView* list = pane.listView();
  auto* follow = pane.findChild<QToolButton*>(QStringLiteral("liveTestFollow"));
  auto* clear = pane.findChild<QToolButton*>(QStringLiteral("liveTestClear"));
  auto* count = pane.findChild<QLabel*>(QStringLiteral("liveTestCount"));
  auto* state = pane.findChild<QLabel*>(QStringLiteral("liveTestState"));
  auto* empty = pane.findChild<QLabel*>(QStringLiteral("liveTestEmpty"));

  check(model != nullptr, "the live model exists");
  check(list != nullptr, "the live list exists");
  check(follow && clear && count && state && empty, "the live pane controls exist");
  if (!model || !list || !follow || !clear || !count || !state || !empty)
    return 1;

  // An all-zero segment is an IPC block that a daemon has not initialised yet.
  pane.pollNow();
  check(model->rowCount() == 0, "an uninitialised segment adds no samples");
  check(pane.stateText().contains(QStringLiteral("Waiting")), "the pane waits for the daemon");
  check(!pane.isOnline(), "an uninitialised segment is not online");
  check(empty->isHidden(), "the empty hint waits for a live source");

  const int magicOffset = static_cast<int>(offsetof(smooth_scroll::SmoothScrollIPC, magic_version));
  const int pidOffset = static_cast<int>(offsetof(smooth_scroll::SmoothScrollIPC, daemon_pid));
  const int stateOffset = static_cast<int>(offsetof(smooth_scroll::SmoothScrollIPC, state_bits));
  const int scrollOffset = static_cast<int>(offsetof(smooth_scroll::SmoothScrollIPC, scroll_id));
  const int requestedOffset =
      static_cast<int>(offsetof(smooth_scroll::SmoothScrollIPC, requested_profile_id));
  const int autoOffset =
      static_cast<int>(offsetof(smooth_scroll::SmoothScrollIPC, auto_scroll_offset));
  const int activeOffset =
      static_cast<int>(offsetof(smooth_scroll::SmoothScrollIPC, active_profile_id));

  check(writeWord(path, magicOffset, 0xdeadbeefu), "the magic can be written");
  pane.pollNow();
  check(model->rowCount() == 0, "an incompatible daemon adds no samples");
  check(pane.stateText().contains(QStringLiteral("incompatible")),
        "an incompatible IPC version is reported");

  // A live daemon with an idle snapshot publishes a connection event plus the
  // first sample.
  check(writeWord(path, magicOffset, smooth_scroll::IPC_MAGIC_VERSION_EXPECTED), "magic is live");
  check(writeWord(path, pidOffset, static_cast<quint32>(getpid())), "the pid is live");
  check(writeWord(path, stateOffset, 0), "the state is idle");
  pane.pollNow();
  check(pane.isOnline(), "a live pid marks the source online");
  check(model->rowCount() == 2, "connecting logs one event and one sample");
  check(model->data(model->index(0), LiveScrollModel::IsEventRole).toBool(),
        "the first row is the connection event");
  check(model->data(model->index(0), Qt::DisplayRole)
            .toString()
            .contains(QString::number(getpid())),
        "the connection event carries the pid");
  check(model->data(model->index(1), LiveScrollModel::SummaryRole).toString()
            == QStringLiteral("idle"),
        "the first sample is idle");
  check(model->data(model->index(1), LiveScrollModel::DetailRole)
            .toString()
            .contains(QStringLiteral("Profile 0")),
        "the sample carries the active profile");
  check(state->text().contains(QString::number(getpid())), "the state label shows the pid");
  check(empty->isHidden(), "the empty hint hides once samples arrive");
  check(state->palette().color(QPalette::WindowText)
            == secondaryTextColor(state->window()->palette()),
        "recovering from an incompatible version clears the error colour");

  // Speed, direction, flags and profile requests are all part of the row.
  check(writeWord(path, scrollOffset, 7), "the scroll id advances");
  check(writeWord(path, requestedOffset, 1), "a profile is requested");
  check(writeWord(path, activeOffset, 0), "the old profile is still active");
  check(writeWord(path, stateOffset,
                  smooth_scroll::IPC_STATE_CONNECTED | smooth_scroll::IPC_STATE_DIRECTION
                      | (1200u << smooth_scroll::IPC_STATE_SPEED_SHIFT)),
        "an upward scroll is published");
  pane.pollNow();
  check(model->rowCount() == 3, "a changed snapshot adds exactly one row");
  check(lastValue(model, LiveScrollModel::SummaryRole).toString().contains(QStringLiteral("1200")),
        "the row carries the speed");
  check(lastValue(model, LiveScrollModel::SummaryRole).toString().contains(QStringLiteral("\u2191")),
        "the row carries the direction");
  check(lastValue(model, LiveScrollModel::DetailRole).toString().contains(QStringLiteral("Connected")),
        "the row carries the state flags");
  check(lastValue(model, LiveScrollModel::DetailRole)
            .toString()
            .contains(QStringLiteral("requested 1")),
        "the row distinguishes the requested profile");

  const int unchangedRows = model->rowCount();
  pane.pollNow();
  check(model->rowCount() == unchangedRows, "an unchanged snapshot repeats no row");

  // A clean shutdown publishes pid zero.
  check(writeWord(path, pidOffset, 0), "the daemon stops");
  pane.pollNow();
  check(!pane.isOnline(), "pid zero takes the pane offline");
  check(model->data(model->index(model->rowCount() - 1), LiveScrollModel::IsEventRole).toBool(),
        "going offline logs an event");
  check(lastValue(model, LiveScrollModel::SummaryRole)
            .toString()
            .contains(QStringLiteral("stopped")),
        "the offline event explains the stop");
  const int offlineRows = model->rowCount();
  pane.pollNow();
  check(model->rowCount() == offlineRows, "a continued outage does not repeat the event");

  // Coming back with a different live pid is a connection, then a restart once
  // the original pid returns.
  const quint32 otherPid = getppid() > 0 ? static_cast<quint32>(getppid()) : 1u;
  check(writeWord(path, pidOffset, otherPid), "another daemon is live");
  pane.pollNow();
  check(pane.isOnline(), "a live pid reconnects the pane");
  const int connectedRows = model->rowCount();
  check(connectedRows == offlineRows + 2, "reconnecting logs an event and a fresh sample");
  check(model->data(model->index(connectedRows - 2), LiveScrollModel::IsEventRole).toBool(),
        "the reconnection event is the second-to-last row");
  check(model->data(model->index(connectedRows - 2), LiveScrollModel::SummaryRole)
            .toString()
            .contains(QStringLiteral("Connected")),
        "reconnecting logs a connection event");
  check(writeWord(path, pidOffset, static_cast<quint32>(getpid())), "the daemon restarts");
  pane.pollNow();
  check(model->rowCount() == connectedRows + 2, "a restart logs an event and a fresh sample");
  check(model->data(model->index(connectedRows), LiveScrollModel::SummaryRole)
            .toString()
            .contains(QStringLiteral("restarted")),
        "the restart event names the pid change");

  // The model is bounded: 2000 rows, oldest first.
  pane.setFollowing(true);
  pane.clearRows();
  check(model->rowCount() == 0, "clearing removes every row");
  check(count->text() == QStringLiteral("0 / 2000"), "the bound is visible after clearing");

  pane.hide();
  for (int index = 1; index <= 2005; ++index)
  {
    writeWord(path, scrollOffset, static_cast<quint32>(index));
    writeWord(path, stateOffset,
              smooth_scroll::IPC_STATE_CONNECTED | smooth_scroll::IPC_STATE_DIRECTION
                  | (static_cast<quint32>(index) << smooth_scroll::IPC_STATE_SPEED_SHIFT));
    pane.pollNow();
  }
  check(model->rowCount() == 2000, "the live model stays at its row limit");
  check(model->droppedRows() == 5, "the oldest five rows were dropped");
  check(count->text() == QStringLiteral("2000 / 2000"), "the count shows current and limit");
  check(model->data(model->index(0), LiveScrollModel::SummaryRole)
            .toString()
            .startsWith(QStringLiteral("6")),
        "the oldest surviving row is the sixth sample");

  // Follow / pause behaviour. Selecting a row is disabled, but the scrollbar is
  // still a normal user control.
  pane.show();
  pane.setFollowing(true);
  pane.clearRows();
  check(empty->isVisible(), "the empty hint appears for an online empty list");
  pane.grab().save(QStringLiteral("/tmp/live-empty.png"));
  for (int index = 1; index <= 80; ++index)
  {
    writeWord(path, scrollOffset, static_cast<quint32>(index));
    writeWord(path, stateOffset,
              smooth_scroll::IPC_STATE_CONNECTED | smooth_scroll::IPC_STATE_DIRECTION
                  | (static_cast<quint32>(index) << smooth_scroll::IPC_STATE_SPEED_SHIFT));
    pane.pollNow();
  }
  QTest::qWait(60);
  QScrollBar* bar = list->verticalScrollBar();
  check(bar->maximum() > 0, "eighty rows make the live list scrollable");
  check(pane.isFollowing(), "the pane follows by default");
  check(bar->value() == bar->maximum(), "following keeps the newest row visible");

  bar->setValue(0);
  check(!pane.isFollowing(), "scrolling up pauses the follow");
  check(!follow->isChecked(), "scrolling up unchecks the follow button");
  const int pausedRows = model->rowCount();
  writeWord(path, scrollOffset, 999);
  writeWord(path, stateOffset,
            smooth_scroll::IPC_STATE_CONNECTED
                | (2000u << smooth_scroll::IPC_STATE_SPEED_SHIFT));
  pane.pollNow();
  QTest::qWait(20);
  check(model->rowCount() == pausedRows + 1, "a paused list still appends");
  check(bar->value() == 0, "a paused list leaves the scroll position alone");

  follow->click();
  QTest::qWait(40);
  check(pane.isFollowing(), "the follow button resumes following");
  check(follow->isChecked(), "resuming checks the follow button");
  check(bar->value() == bar->maximum(), "resuming jumps back to the newest row");

  clear->click();
  check(model->rowCount() == 0, "the clear button empties the list");
  check(model->droppedRows() == 0, "clearing resets the dropped-row count");
  pane.pollNow();
  check(model->rowCount() == 1, "a fresh sample follows the clear");

  // A missing segment keeps the pane waiting without inventing rows.
  pane.setSourcePath(directory.filePath(QStringLiteral("missing-ipc")));
  pane.pollNow();
  check(!pane.isOnline(), "a missing segment is offline");
  check(pane.stateText().contains(QStringLiteral("Waiting")), "a missing segment shows the wait");
  check(model->rowCount() == 1, "a missing segment does not invent rows");

  if (failures == 0)
    QTextStream(stdout) << "live_scroll_test: OK\n";
  return failures == 0 ? 0 : 1;
}
