// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Wayne6530

#include "live_scroll.h"

#include "secondary_text.h"

#include <KLocalizedString>

#include <QApplication>
#include <QDateTime>
#include <QFile>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLabel>
#include <QListView>
#include <QPainter>
#include <QScrollBar>
#include <QShowEvent>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <smooth_scroll/ipc_protocol.h>

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <memory>

namespace SmoothScrollSettings
{
namespace
{

constexpr int RetryIntervalMs = 500;
constexpr int RowHeight = 38;

bool processAlive(quint32 pid)
{
  if (pid == 0)
    return false;
  if (::kill(static_cast<pid_t>(pid), 0) == 0)
    return true;
  // A different user's live daemon answers with EPERM; that still means the
  // process exists.
  return errno == EPERM;
}

QString timeText(const QDateTime& time)
{
  return time.toString(QStringLiteral("HH:mm:ss.zzz"));
}

QString directionArrow(quint32 stateBits)
{
  const bool positive = (stateBits & smooth_scroll::IPC_STATE_DIRECTION) != 0;
  if (stateBits & smooth_scroll::IPC_STATE_HORIZONTAL)
    return positive ? QStringLiteral("\u2192") : QStringLiteral("\u2190");
  return positive ? QStringLiteral("\u2191") : QStringLiteral("\u2193");
}

QStringList flagLabels(quint32 stateBits)
{
  QStringList labels;
  if (stateBits & smooth_scroll::IPC_STATE_CONNECTED)
    labels << i18nd("smooth-scroll-settings", "Connected");
  if (stateBits & smooth_scroll::IPC_STATE_KEYBOARD_PASSTHROUGH)
    labels << i18nd("smooth-scroll-settings", "Keyboard passthrough");
  if (stateBits & smooth_scroll::IPC_STATE_DRAG_VIEW)
    labels << i18nd("smooth-scroll-settings", "Drag view");
  if (stateBits & smooth_scroll::IPC_STATE_FREE_SPIN)
    labels << i18nd("smooth-scroll-settings", "Free spin");
  if (stateBits & smooth_scroll::IPC_STATE_AUTO_SCROLL)
    labels << i18nd("smooth-scroll-settings", "Auto Scroll");
  if (stateBits & smooth_scroll::IPC_STATE_DIRECT_MODE)
    labels << i18nd("smooth-scroll-settings", "Direct mode");
  if (stateBits & smooth_scroll::IPC_STATE_HORIZONTAL)
    labels << i18nd("smooth-scroll-settings", "Horizontal");
  return labels;
}

QFont smallerFont(const QFont& base, qreal delta)
{
  QFont font = base;
  const qreal size = base.pointSizeF();
  if (size > 0)
    font.setPointSizeF(std::max<qreal>(7.0, size + delta));
  return font;
}

}  // namespace

// Minimal read-only view of the daemon's state block. The page must never write to
// the segment: socket mode receives a read-only descriptor through SCM_RIGHTS from
// the authenticated control socket and maps it PROT_READ only. Fixture mode, selected
// by SMOOTH_SCROLL_SHM for tests, maps a regular file directly.
class LiveSourceReader
{
public:
  ~LiveSourceReader() { close(); }

  // Connects to the control socket, completes the handshake, and attaches the
  // daemon's read-only state descriptor.
  bool openSocket(const QString& socket_path)
  {
    close();

    const QByteArray native = QFile::encodeName(socket_path);
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
      return false;

    const timeval timeout{ 2, 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

    struct sockaddr_un address {};
    address.sun_family = AF_UNIX;
    if (static_cast<std::size_t>(native.size()) + 1 > sizeof(address.sun_path))
    {
      ::close(fd);
      return false;
    }
    std::memcpy(address.sun_path, native.constData(), native.size() + 1);
    if (::connect(fd, reinterpret_cast<struct sockaddr*>(&address), sizeof(address)) != 0)
    {
      ::close(fd);
      return false;
    }

    const smooth_scroll::IpcMessage hello{ smooth_scroll::IPC_MSG_HELLO,
                                           smooth_scroll::IPC_PROTOCOL_VERSION, 0, 0 };
    smooth_scroll::IpcMessage response{};
    if (!writeAll(fd, &hello, sizeof(hello)) || !readAll(fd, &response, sizeof(response)) ||
        response.type != smooth_scroll::IPC_MSG_READY)
    {
      ::close(fd);
      return false;
    }

    const smooth_scroll::IpcMessage attach{ smooth_scroll::IPC_MSG_ATTACH, 0, 0, 0 };
    int segment_fd = -1;
    if (!writeAll(fd, &attach, sizeof(attach)) || !receiveSegment(fd, &response, &segment_fd) ||
        response.type != smooth_scroll::IPC_MSG_ACK)
    {
      if (segment_fd >= 0)
        ::close(segment_fd);
      ::close(fd);
      return false;
    }

    void* mapping =
        ::mmap(nullptr, sizeof(smooth_scroll::SmoothScrollIPC), PROT_READ, MAP_SHARED, segment_fd, 0);
    ::close(segment_fd);
    if (mapping == MAP_FAILED)
    {
      ::close(fd);
      return false;
    }

    m_map = mapping;
    m_control_fd = fd;
    return true;
  }

  // Maps a fixture file. Only tests use this through SMOOTH_SCROLL_SHM.
  bool openFile(const QString& path)
  {
    close();

    const QByteArray native = QFile::encodeName(path);
    const int fd = ::open(native.constData(), O_RDONLY | O_CLOEXEC);
    if (fd < 0)
      return false;

    struct stat info {};
    const bool regular = ::fstat(fd, &info) == 0 && S_ISREG(info.st_mode)
        && info.st_size >= static_cast<off_t>(sizeof(smooth_scroll::SmoothScrollIPC));
    if (!regular)
    {
      ::close(fd);
      return false;
    }

    void* mapping =
        ::mmap(nullptr, sizeof(smooth_scroll::SmoothScrollIPC), PROT_READ, MAP_SHARED, fd, 0);
    ::close(fd);
    if (mapping == MAP_FAILED)
      return false;

    m_map = mapping;
    return true;
  }

  // Fixture mode when SMOOTH_SCROLL_SHM is set; the production control socket otherwise.
  bool open(const QString& source)
  {
    if (qEnvironmentVariableIsSet("SMOOTH_SCROLL_SHM"))
      return openFile(source);
    return openSocket(source);
  }

  void close()
  {
    if (m_map)
      ::munmap(m_map, sizeof(smooth_scroll::SmoothScrollIPC));
    m_map = nullptr;
    if (m_control_fd >= 0)
    {
      ::close(m_control_fd);
      m_control_fd = -1;
    }
  }

  bool isOpen() const { return m_map != nullptr; }

  void read(LiveScrollSample* sample) const
  {
    *sample = LiveScrollSample{};
    sample->timestamp = QDateTime::currentDateTime();
    if (!m_map)
      return;

    sample->mapped = true;
    const auto* ipc = static_cast<const smooth_scroll::SmoothScrollIPC*>(m_map);
    sample->magic = ipc->magic_version.load(std::memory_order_relaxed);
    if (sample->magic != smooth_scroll::IPC_MAGIC_VERSION_EXPECTED)
      return;

    sample->compatible = true;
    sample->pid = ipc->daemon_pid.load(std::memory_order_relaxed);
    sample->stateBits = ipc->state_bits.load(std::memory_order_relaxed);
    sample->scrollId = ipc->scroll_id.load(std::memory_order_relaxed);
    sample->requestedProfile = ipc->requested_profile_id.load(std::memory_order_relaxed);
    sample->autoScrollOffset = ipc->auto_scroll_offset.load(std::memory_order_relaxed);
    sample->activeProfile = ipc->active_profile_id.load(std::memory_order_relaxed);
    if (m_control_fd >= 0)
      // The control connection is the liveness proof; the daemon-written PID is
      // informational only.
      sample->daemonAlive = sample->pid != 0 && socketHealthy();
    else
      sample->daemonAlive = processAlive(sample->pid);
  }

private:
  bool socketHealthy() const
  {
    pollfd descriptor{ m_control_fd, 0, 0 };
    if (::poll(&descriptor, 1, 0) <= 0)
      return false;
    return (descriptor.revents & (POLLERR | POLLHUP | POLLNVAL)) == 0;
  }

  static bool writeAll(int fd, const void* data, std::size_t size)
  {
    const auto* bytes = static_cast<const unsigned char*>(data);
    std::size_t sent = 0;
    while (sent < size)
    {
      const ssize_t result = ::send(fd, bytes + sent, size - sent, MSG_NOSIGNAL);
      if (result > 0)
      {
        sent += static_cast<std::size_t>(result);
        continue;
      }
      if (result == -1 && errno == EINTR)
        continue;
      return false;
    }
    return true;
  }

  static bool readAll(int fd, void* data, std::size_t size)
  {
    auto* bytes = static_cast<unsigned char*>(data);
    std::size_t received = 0;
    while (received < size)
    {
      const ssize_t result = ::recv(fd, bytes + received, size - received, 0);
      if (result > 0)
      {
        received += static_cast<std::size_t>(result);
        continue;
      }
      if (result == -1 && errno == EINTR)
        continue;
      return false;
    }
    return true;
  }

  // Receives the ATTACH reply together with its SCM_RIGHTS descriptor.
  static bool receiveSegment(int fd, smooth_scroll::IpcMessage* response, int* segment_fd)
  {
    alignas(struct cmsghdr) unsigned char control[CMSG_SPACE(sizeof(int))];
    struct iovec iov{ response, sizeof(*response) };
    struct msghdr message {};
    message.msg_iov = &iov;
    message.msg_iovlen = 1;
    message.msg_control = control;
    message.msg_controllen = sizeof(control);

    ssize_t received = 0;
    while (received <= 0)
    {
      received = ::recvmsg(fd, &message, 0);
      if (received < 0 && errno == EINTR)
        continue;
      if (received <= 0)
        return false;
    }

    for (struct cmsghdr* credential = CMSG_FIRSTHDR(&message); credential;
         credential = CMSG_NXTHDR(&message, credential))
    {
      if (credential->cmsg_level == SOL_SOCKET && credential->cmsg_type == SCM_RIGHTS &&
          credential->cmsg_len == CMSG_LEN(sizeof(int)))
      {
        std::memcpy(segment_fd, CMSG_DATA(credential), sizeof(int));
        return true;
      }
    }
    return false;
  }

  void* m_map = nullptr;
  int m_control_fd = -1;
};

namespace
{

bool isEventRow(const QModelIndex& index)
{
  return index.data(LiveScrollModel::IsEventRole).toBool();
}

class LiveScrollDelegate : public QStyledItemDelegate
{
public:
  using QStyledItemDelegate::QStyledItemDelegate;

  QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
  {
    Q_UNUSED(option)
    Q_UNUSED(index)
    return QSize(160, RowHeight);
  }

  void paint(QPainter* painter, const QStyleOptionViewItem& option,
             const QModelIndex& index) const override
  {
    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);

    QStyle* style = opt.widget ? opt.widget->style() : QApplication::style();
    const bool selected = (opt.state & QStyle::State_Selected) != 0;
    const QPalette palette = opt.palette;
    const QColor primary =
        selected ? palette.color(QPalette::HighlightedText) : palette.color(QPalette::Text);
    const QColor secondary = selected ? primary : secondaryTextColor(palette);

    painter->save();
    style->drawPrimitive(QStyle::PE_PanelItemViewItem, &opt, painter, opt.widget);

    const QRect rect = opt.rect.adjusted(8, 2, -6, -2);
    const qreal pointSize = opt.font.pointSizeF();

    if (isEventRow(index))
    {
      painter->fillRect(QRect(opt.rect.left(), opt.rect.top() + 4, 2, opt.rect.height() - 8),
                        palette.color(QPalette::Link));
      painter->setFont(opt.font);
      painter->setPen(selected ? primary : palette.color(QPalette::Link));
      const QString text = index.data(LiveScrollModel::SummaryRole).toString();
      painter->drawText(rect, Qt::AlignLeft | Qt::AlignVCenter,
                        QFontMetrics(opt.font).elidedText(text, Qt::ElideRight, rect.width()));
      painter->restore();
      return;
    }

    QFont timeFont = opt.font;
    const QFont fixedFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    timeFont.setFamily(fixedFont.family());
    if (pointSize > 0)
      timeFont.setPointSizeF(std::max<qreal>(7.0, pointSize - 1.0));

    const QString time = index.data(LiveScrollModel::TimeTextRole).toString();
    const int timeWidth = QFontMetrics(timeFont).horizontalAdvance(time);
    const QRect topRect(rect.left(), rect.top(), rect.width(), 19);
    const QRect bottomRect(rect.left(), rect.top() + 19, rect.width(), rect.height() - 19);

    painter->setFont(timeFont);
    painter->setPen(secondary);
    painter->drawText(QRect(topRect.left(), topRect.top(), timeWidth, topRect.height()),
                      Qt::AlignLeft | Qt::AlignVCenter, time);

    QFont summaryFont = opt.font;
    summaryFont.setBold(true);
    const QString summary = index.data(LiveScrollModel::SummaryRole).toString();
    const int summaryWidth = std::max(0, topRect.width() - timeWidth - 6);
    painter->setFont(summaryFont);
    painter->setPen(primary);
    painter->drawText(QRect(topRect.right() - summaryWidth, topRect.top(), summaryWidth,
                            topRect.height()),
                      Qt::AlignRight | Qt::AlignVCenter,
                      QFontMetrics(summaryFont).elidedText(summary, Qt::ElideLeft, summaryWidth));

    QFont detailFont = smallerFont(opt.font, -1.0);
    const QString detail = index.data(LiveScrollModel::DetailRole).toString();
    painter->setFont(detailFont);
    painter->setPen(secondary);
    painter->drawText(bottomRect, Qt::AlignLeft | Qt::AlignTop,
                      QFontMetrics(detailFont).elidedText(detail, Qt::ElideRight,
                                                          bottomRect.width()));

    painter->restore();
  }
};

bool hasLiveChange(const LiveScrollSample& current, const LiveScrollSample& previous)
{
  return current.pid != previous.pid || current.stateBits != previous.stateBits
      || current.scrollId != previous.scrollId
      || current.requestedProfile != previous.requestedProfile
      || current.activeProfile != previous.activeProfile
      || current.autoScrollOffset != previous.autoScrollOffset;
}

}  // namespace

LiveScrollModel::LiveScrollModel(QObject* parent)
  : QAbstractListModel(parent)
{
}

int LiveScrollModel::rowCount(const QModelIndex& parent) const
{
  return parent.isValid() ? 0 : m_rows.size();
}

QVariant LiveScrollModel::data(const QModelIndex& index, int role) const
{
  if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
    return {};

  const LiveScrollRow& row = m_rows.at(index.row());
  switch (role)
  {
    case Qt::DisplayRole:
      if (row.event)
        return row.summary;
      if (row.detail.isEmpty())
        return timeText(row.time) + QStringLiteral("  ") + row.summary;
      return timeText(row.time) + QStringLiteral("  ") + row.summary + QStringLiteral("  ")
          + row.detail;
    case Qt::ToolTipRole:
      return row.tooltip;
    case LiveScrollModel::IsEventRole:
      return row.event;
    case LiveScrollModel::TimeTextRole:
      return timeText(row.time);
    case LiveScrollModel::SummaryRole:
      return row.summary;
    case LiveScrollModel::DetailRole:
      return row.detail;
    default:
      return {};
  }
}

void LiveScrollModel::appendRow(const LiveScrollRow& row)
{
  if (m_maximumRows <= 0)
    return;

  if (m_rows.size() >= m_maximumRows)
  {
    const int dropped = m_rows.size() - m_maximumRows + 1;
    beginRemoveRows(QModelIndex(), 0, dropped - 1);
    m_rows.remove(0, dropped);
    m_droppedRows += dropped;
    endRemoveRows();
  }

  const int position = m_rows.size();
  beginInsertRows(QModelIndex(), position, position);
  m_rows.push_back(row);
  endInsertRows();
}

void LiveScrollModel::clear()
{
  if (m_rows.isEmpty())
  {
    m_droppedRows = 0;
    return;
  }
  beginResetModel();
  m_rows.clear();
  m_droppedRows = 0;
  endResetModel();
}

LiveScrollPane::LiveScrollPane(QWidget* parent)
  : QWidget(parent)
  , m_reader(std::make_unique<LiveSourceReader>())
  , m_model(new LiveScrollModel(this))
  , m_sourcePath(defaultSourcePath())
{
  setObjectName(QStringLiteral("liveTestPane"));
  setMinimumWidth(160);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(6, 6, 6, 6);
  layout->setSpacing(4);

  auto* title = new QLabel(i18nd("smooth-scroll-settings", "Live scroll test"), this);
  title->setObjectName(QStringLiteral("liveTestTitle"));
  QFont titleFont = title->font();
  titleFont.setBold(true);
  titleFont.setPointSizeF(titleFont.pointSizeF() + 0.5);
  title->setFont(titleFont);
  layout->addWidget(title);

  m_hintLabel = new QLabel(
      i18nd("smooth-scroll-settings", "Samples come from the running daemon, not from the values above."),
      this);
  m_hintLabel->setObjectName(QStringLiteral("liveTestHint"));
  m_hintLabel->setWordWrap(true);
  m_hintLabel->setFont(smallerFont(m_hintLabel->font(), -1.0));
  m_hintLabel->setToolTip(i18nd("smooth-scroll-settings",
                                "Apply your changes and restart the service from the Service tab, "
                                "then scroll here to compare."));
  applySecondaryTextColor(m_hintLabel);
  layout->addWidget(m_hintLabel);

  m_stateLabel = new QLabel(this);
  m_stateLabel->setObjectName(QStringLiteral("liveTestState"));
  m_stateLabel->setWordWrap(true);
  m_stateLabel->setFont(smallerFont(m_stateLabel->font(), -1.0));
  applySecondaryTextColor(m_stateLabel);
  layout->addWidget(m_stateLabel);

  auto* controls = new QHBoxLayout;
  controls->setContentsMargins(0, 0, 0, 0);
  controls->setSpacing(4);

  m_countLabel = new QLabel(this);
  m_countLabel->setObjectName(QStringLiteral("liveTestCount"));
  m_countLabel->setFont(smallerFont(m_countLabel->font(), -1.0));
  applySecondaryTextColor(m_countLabel);
  controls->addWidget(m_countLabel, 1);

  m_followButton = new QToolButton(this);
  m_followButton->setObjectName(QStringLiteral("liveTestFollow"));
  m_followButton->setText(i18nd("smooth-scroll-settings", "Follow"));
  m_followButton->setCheckable(true);
  m_followButton->setChecked(true);
  m_followButton->setAutoRaise(true);
  m_followButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
  m_followButton->setToolTip(i18nd("smooth-scroll-settings",
                                   "Follow the newest rows; uncheck to read older samples."));
  m_followButton->setFont(smallerFont(m_followButton->font(), -1.0));
  controls->addWidget(m_followButton);

  auto* clearButton = new QToolButton(this);
  clearButton->setObjectName(QStringLiteral("liveTestClear"));
  clearButton->setText(i18nd("smooth-scroll-settings", "Clear"));
  clearButton->setAutoRaise(true);
  clearButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
  clearButton->setToolTip(i18nd("smooth-scroll-settings", "Remove all live samples."));
  clearButton->setFont(smallerFont(clearButton->font(), -1.0));
  controls->addWidget(clearButton);

  layout->addLayout(controls);

  m_emptyLabel =
      new QLabel(i18nd("smooth-scroll-settings", "Scroll to add the first sample."), this);
  m_emptyLabel->setObjectName(QStringLiteral("liveTestEmpty"));
  m_emptyLabel->setWordWrap(true);
  m_emptyLabel->setFont(smallerFont(m_emptyLabel->font(), -1.0));
  applySecondaryTextColor(m_emptyLabel);
  layout->addWidget(m_emptyLabel);

  m_list = new QListView(this);
  m_list->setObjectName(QStringLiteral("liveTestList"));
  m_list->setModel(m_model);
  m_list->setItemDelegate(new LiveScrollDelegate(m_list));
  m_list->setSelectionMode(QAbstractItemView::NoSelection);
  m_list->setEditTriggers(QAbstractItemView::NoEditTriggers);
  m_list->setUniformItemSizes(true);
  m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
  m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  m_list->setWordWrap(false);
  m_list->setFrameShape(QFrame::StyledPanel);
  m_list->setMinimumHeight(80);
  layout->addWidget(m_list, 1);

  connect(m_model, &QAbstractItemModel::rowsInserted, this, [this] {
    updateCounts();
    updateEmptyHint();
  });
  connect(m_model, &QAbstractItemModel::rowsRemoved, this, [this] {
    updateCounts();
    updateEmptyHint();
  });
  connect(m_model, &QAbstractItemModel::modelReset, this, [this] {
    updateCounts();
    updateEmptyHint();
  });
  connect(m_followButton, &QToolButton::toggled, this, &LiveScrollPane::setFollowing);
  connect(clearButton, &QToolButton::clicked, this, &LiveScrollPane::clearRows);
  connect(m_list->verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int value) {
    if (!m_follow)
      return;
    auto* bar = m_list->verticalScrollBar();
    if (bar->maximum() > 0 && value < bar->maximum())
      setFollowing(false);
  });

  m_timer = new QTimer(this);
  m_timer->setInterval(SampleIntervalMs);
  connect(m_timer, &QTimer::timeout, this, &LiveScrollPane::pollNow);

  m_retry.invalidate();
  updateCounts();
  updateEmptyHint();
  updateStateLabel(SourceState::Waiting, LiveScrollSample{});
}

LiveScrollPane::~LiveScrollPane() = default;

QString LiveScrollPane::defaultSourcePath()
{
  const QByteArray override = qgetenv("SMOOTH_SCROLL_SHM");
  if (!override.isEmpty())
    return QString::fromLocal8Bit(override);
  return QString::fromStdString(smooth_scroll::ipc_socket_path());
}

void LiveScrollPane::setSourcePath(const QString& path)
{
  if (m_sourcePath == path && m_reader->isOpen())
    return;

  m_sourcePath = path;
  m_reader->close();
  m_retry.invalidate();
  m_online = false;
  m_haveSample = false;
  m_lastPid = 0;
  m_lastSample = LiveScrollSample{};
  m_state = SourceState::Waiting;
  updateStateLabel(m_state, LiveScrollSample{});
  updateEmptyHint();
}

LiveScrollPane::SourceState LiveScrollPane::classify(const LiveScrollSample& sample) const
{
  if (!sample.mapped || sample.magic == 0)
    return SourceState::Waiting;
  if (sample.magic != smooth_scroll::IPC_MAGIC_VERSION_EXPECTED)
    return SourceState::Incompatible;
  if (!sample.daemonAlive)
    return SourceState::Stopped;
  return SourceState::Live;
}

bool LiveScrollPane::reopenDue() const
{
  return !m_retry.isValid() || m_retry.elapsed() >= RetryIntervalMs;
}

void LiveScrollPane::showEvent(QShowEvent* event)
{
  QWidget::showEvent(event);
  pollNow();
  m_timer->start();
}

void LiveScrollPane::hideEvent(QHideEvent* event)
{
  m_timer->stop();
  QWidget::hideEvent(event);
}

void LiveScrollPane::pollNow()
{
  if (!m_reader->isOpen())
  {
    if (reopenDue())
    {
      m_retry.start();
      m_reader->open(m_sourcePath);
    }
  }
  else if (!m_online && reopenDue())
  {
    // The daemon may have re-created (or replaced) the segment after a
    // restart; re-map so a stale view of the old segment cannot stick.
    m_retry.start();
    m_reader->close();
    m_reader->open(m_sourcePath);
  }

  LiveScrollSample sample;
  m_reader->read(&sample);
  const SourceState state = classify(sample);

  if (state == SourceState::Live)
  {
    if (!m_online || sample.pid != m_lastPid)
    {
      if (m_online && sample.pid != m_lastPid)
      {
        appendEvent(i18nd("smooth-scroll-settings", "The daemon restarted (PID %1 \u2192 %2).",
                          QString::number(m_lastPid), QString::number(sample.pid)));
      }
      else
      {
        appendEvent(i18nd("smooth-scroll-settings", "Connected to the daemon (PID %1).",
                          QString::number(sample.pid)));
      }
      m_online = true;
      m_lastPid = sample.pid;
      m_haveSample = false;
    }

    if (!m_haveSample || hasLiveChange(sample, m_lastSample))
    {
      appendSample(sample);
      m_lastSample = sample;
      m_haveSample = true;
    }
  }
  else if (m_online)
  {
    m_online = false;
    m_haveSample = false;
    m_lastPid = 0;
    if (state == SourceState::Waiting)
      appendEvent(i18nd("smooth-scroll-settings", "The live source became unavailable."));
    else if (state == SourceState::Incompatible)
      appendEvent(
          i18nd("smooth-scroll-settings", "The daemon reported an incompatible IPC version."));
    else
      appendEvent(
          i18nd("smooth-scroll-settings", "The daemon stopped; no new samples will be added."));
  }

  if (m_state != state)
    m_state = state;
  updateStateLabel(state, sample);
  updateEmptyHint();
}

void LiveScrollPane::setFollowing(bool following)
{
  m_follow = following;
  if (m_followButton->isChecked() != following)
  {
    const QSignalBlocker blocker(m_followButton);
    m_followButton->setChecked(following);
  }
  if (following)
    scheduleFollow();
}

void LiveScrollPane::clearRows()
{
  m_model->clear();
  m_haveSample = false;
  m_lastSample = LiveScrollSample{};
  updateCounts();
  updateEmptyHint();
}

void LiveScrollPane::scheduleFollow()
{
  if (!m_follow || m_followPending)
    return;
  m_followPending = true;
  QMetaObject::invokeMethod(
      this,
      [this] {
        m_followPending = false;
        if (m_follow)
          m_list->scrollToBottom();
      },
      Qt::QueuedConnection);
}

void LiveScrollPane::appendRow(const LiveScrollRow& row)
{
  m_model->appendRow(row);
  if (m_follow)
    scheduleFollow();
}

void LiveScrollPane::appendEvent(const QString& message)
{
  LiveScrollRow row;
  row.event = true;
  row.time = QDateTime::currentDateTime();
  row.summary = message;
  row.tooltip = message;
  appendRow(row);
}

void LiveScrollPane::appendSample(const LiveScrollSample& sample)
{
  const quint32 speed = sample.stateBits >> smooth_scroll::IPC_STATE_SPEED_SHIFT;

  LiveScrollRow row;
  row.time = sample.timestamp;
  row.summary = speed > 0 ? QString::number(speed) + QLatin1Char(' ') + directionArrow(sample.stateBits)
                          : i18nd("smooth-scroll-settings", "idle");

  QStringList detail = flagLabels(sample.stateBits);
  if (sample.requestedProfile != sample.activeProfile)
  {
    detail << i18nd("smooth-scroll-settings", "Profile %1, requested %2",
                    QString::number(sample.activeProfile),
                    QString::number(sample.requestedProfile));
  }
  else
  {
    detail << i18nd("smooth-scroll-settings", "Profile %1",
                    QString::number(sample.activeProfile));
  }

  const int16_t horizontal = smooth_scroll::autoScrollHorizontalOffset(sample.autoScrollOffset);
  const int16_t vertical = smooth_scroll::autoScrollVerticalOffset(sample.autoScrollOffset);
  if ((sample.stateBits & smooth_scroll::IPC_STATE_AUTO_SCROLL) && (horizontal != 0 || vertical != 0))
  {
    detail << i18nd("smooth-scroll-settings", "Auto Scroll offset %1, %2",
                    QString::number(horizontal), QString::number(vertical));
  }

  row.detail = detail.join(QStringLiteral(" \u00b7 "));
  row.tooltip = i18nd("smooth-scroll-settings", "PID: %1", QString::number(sample.pid))
      + QLatin1Char('\n') + row.summary + QLatin1Char('\n') + row.detail;
  appendRow(row);
}

void LiveScrollPane::updateCounts()
{
  const QString rows = QString::number(m_model->rowCount());
  const QString limit = QString::number(m_model->maximumRows());
  m_countLabel->setText(i18nd("smooth-scroll-settings", "%1 / %2", rows, limit));
  m_countLabel->setToolTip(
      i18nd("smooth-scroll-settings",
            "Rows kept: %1 of %2. Oldest rows are dropped when the list is full.", rows, limit));
}

void LiveScrollPane::updateEmptyHint()
{
  m_emptyLabel->setVisible(m_model->rowCount() == 0 && m_online);
}

void LiveScrollPane::updateStateLabel(SourceState state, const LiveScrollSample& sample)
{
  QString text;
  bool error = false;
  switch (state)
  {
    case SourceState::Live:
      text = i18nd("smooth-scroll-settings", "Live (PID %1).", QString::number(sample.pid));
      break;
    case SourceState::Waiting:
      text = i18nd("smooth-scroll-settings", "Waiting for the daemon.");
      break;
    case SourceState::Stopped:
      text = i18nd("smooth-scroll-settings", "The daemon is not running; the list is paused.");
      break;
    case SourceState::Incompatible:
      text = i18nd("smooth-scroll-settings", "The daemon uses an incompatible IPC version.");
      error = true;
      break;
  }

  if (m_stateLabel->text() != text)
  {
    m_stateLabel->setText(text);
    applyStatusTextColor(m_stateLabel, error);
    m_stateLabel->setToolTip(
        i18nd("smooth-scroll-settings",
              "Apply your changes and restart the service from the Service tab, then scroll here "
              "to compare."));
  }
}

QString LiveScrollPane::stateText() const
{
  return m_stateLabel->text();
}

}  // namespace SmoothScrollSettings
