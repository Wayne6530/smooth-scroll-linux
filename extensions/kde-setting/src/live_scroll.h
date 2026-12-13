// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#pragma once

#include <QAbstractListModel>
#include <QDateTime>
#include <QElapsedTimer>
#include <QString>
#include <QVector>
#include <QWidget>

#include <memory>

class QLabel;
class QListView;
class QShowEvent;
class QHideEvent;
class QTimer;
class QToolButton;

namespace SmoothScrollSettings
{

// One immutable snapshot of the daemon's 32-byte IPC block. The daemon only
// publishes the current state, so the live list is built by sampling and
// diffing this structure; there is no event stream to subscribe to.
struct LiveScrollSample
{
  QDateTime timestamp;
  bool mapped = false;
  bool compatible = false;
  bool daemonAlive = false;
  quint32 magic = 0;
  quint32 pid = 0;
  quint32 stateBits = 0;
  quint32 scrollId = 0;
  quint32 requestedProfile = 0;
  quint32 activeProfile = 0;
  quint32 autoScrollOffset = 0;
};

struct LiveScrollRow
{
  bool event = false;
  QDateTime time;
  QString summary;
  QString detail;
  QString tooltip;
};

class LiveScrollModel : public QAbstractListModel
{
  Q_OBJECT

public:
  enum Role
  {
    IsEventRole = Qt::UserRole + 1,
    TimeTextRole,
    SummaryRole,
    DetailRole,
  };

  explicit LiveScrollModel(QObject* parent = nullptr);

  int rowCount(const QModelIndex& parent = QModelIndex()) const override;
  QVariant data(const QModelIndex& index, int role) const override;

  void appendRow(const LiveScrollRow& row);
  void clear();

  int maximumRows() const { return m_maximumRows; }
  int droppedRows() const { return m_droppedRows; }

private:
  QVector<LiveScrollRow> m_rows;
  int m_maximumRows = 2000;
  int m_droppedRows = 0;
};

// Right-hand rail of the configuration page: a bounded, append-only list of
// live samples read from the running daemon, with follow/pause behaviour that
// never rebuilds the whole view when a row arrives.
class LiveScrollPane : public QWidget
{
  Q_OBJECT

public:
  static constexpr int RowLimit = 2000;
  static constexpr int SampleIntervalMs = 50;

  explicit LiveScrollPane(QWidget* parent = nullptr);
  ~LiveScrollPane() override;

  // SMOOTH_SCROLL_SHM overrides the source with a fixture file. Tests point this
  // at a temporary file so they never connect to the host's daemon.
  static QString defaultSourcePath();

  void setSourcePath(const QString& path);
  QString sourcePath() const { return m_sourcePath; }

  LiveScrollModel* model() const { return m_model; }
  QListView* listView() const { return m_list; }
  bool isFollowing() const { return m_follow; }
  bool isOnline() const { return m_online; }
  QString stateText() const;

public Q_SLOTS:
  void pollNow();
  void setFollowing(bool following);
  void clearRows();

protected:
  void showEvent(QShowEvent* event) override;
  void hideEvent(QHideEvent* event) override;

private:
  enum class SourceState
  {
    Waiting,
    Incompatible,
    Stopped,
    Live,
  };

  void appendRow(const LiveScrollRow& row);
  void appendEvent(const QString& message);
  void appendSample(const LiveScrollSample& sample);
  void scheduleFollow();
  void updateCounts();
  void updateEmptyHint();
  void updateStateLabel(SourceState state, const LiveScrollSample& sample);
  SourceState classify(const LiveScrollSample& sample) const;
  bool reopenDue() const;

  std::unique_ptr<class LiveSourceReader> m_reader;
  LiveScrollModel* m_model = nullptr;
  QListView* m_list = nullptr;
  QLabel* m_stateLabel = nullptr;
  QLabel* m_hintLabel = nullptr;
  QLabel* m_countLabel = nullptr;
  QLabel* m_emptyLabel = nullptr;
  QToolButton* m_followButton = nullptr;
  QTimer* m_timer = nullptr;

  QString m_sourcePath;
  LiveScrollSample m_lastSample;
  quint32 m_lastPid = 0;
  QElapsedTimer m_retry;
  bool m_haveSample = false;
  bool m_online = false;
  bool m_follow = true;
  bool m_followPending = false;
  SourceState m_state = SourceState::Waiting;
};

}  // namespace SmoothScrollSettings
