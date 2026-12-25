// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "MediaServer.h"

#include "../Pane.h"
#include "../ProgramImages.h"
#include "../app/InstanceSocket.h"
#include "../config/Settings.h"
#include "../control/Control.h"
#include "../control/SocketTables.h"

#include <ImageDecoder.h>

#include <AfterglowProto/Graphics.h>
#include <AfterglowProto/Random.h>
#include <AfterglowProto/Remote.h>
#include <AfterglowProto/Socket.h>
#include <AfterglowProto/Text.h>

#include <PhosphorIpc/IpcRouter.h>

#include <QFile>
#include <QLoggingCategory>
#include <QMetaObject>
#include <QProcess>
#include <QScopeGuard>
#include <QSocketNotifier>
#include <QThreadPool>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstring>
#include <limits>
#include <mutex>
#include <utility>

#include <fcntl.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <unistd.h>

#if defined(__FreeBSD__)
#include <sys/ucred.h>
#endif

Q_LOGGING_CATEGORY(lcMedia, "afterglow.media", QtInfoMsg)

namespace Afterglow {

namespace Media = AfterglowProto::Media;
namespace Remote = AfterglowProto::Remote;

namespace {

QString g_processMediaSocketPath;

constexpr qsizetype MaxHostLength = qsizetype(Remote::MaxHostLength);
constexpr qsizetype MaxSshOptions = qsizetype(Remote::MaxOptions);
constexpr std::size_t MaxWriteBufferBytes = 2u * 1024u * 1024u;
constexpr std::size_t MaxReadChunkBytes = 64u * 1024u;
constexpr int MaxControlFdsPerMsg = 16;

bool cleanText(const QString& text)
{
    return AfterglowProto::isCleanText(text.toStdString());
}

bool forwardable(const QString& path)
{
    return path.startsWith(QLatin1Char('/')) && !path.contains(QLatin1Char(':')) && !path.contains(QLatin1Char('\\'))
        && cleanText(path);
}

bool constantTimeEqual(const Media::Token& a, const Media::Token& b) noexcept
{
    volatile std::uint8_t diff = 0;
    for (std::size_t i = 0; i < Media::TokenBytes; ++i) {
        diff = static_cast<std::uint8_t>(diff | static_cast<std::uint8_t>(a[i] ^ b[i]));
    }
    return diff == 0;
}

bool verifyPeerSameUid(int fd)
{
    const uid_t myUid = ::getuid();
#if defined(__linux__)
    struct ucred cred{};
    socklen_t len = sizeof(cred);
    if (::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0) {
        return false;
    }
    return cred.uid == myUid;
#elif defined(__FreeBSD__)
    struct xucred cred{};
    socklen_t len = sizeof(cred);
    if (::getsockopt(fd, SOL_LOCAL, LOCAL_PEERCRED, &cred, &len) != 0) {
        return false;
    }
    return cred.cr_version == XUCRED_VERSION && cred.cr_uid == myUid;
#else
    (void)fd;
    (void)myUid;
    return false;
#endif
}

int createListeningUnixSocket(const QString& path, QString* error)
{
    const QByteArray encoded = QFile::encodeName(path);
    struct sockaddr_un addr{};
    if (encoded.isEmpty() || std::size_t(encoded.size()) >= sizeof(addr.sun_path)) {
        if (error) {
            *error = QStringLiteral("socket path is too long: %1").arg(path);
        }
        return -1;
    }
    int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        if (error) {
            *error = QStringLiteral("socket() failed: %1").arg(qt_error_string(errno));
        }
        return -1;
    }
    ::unlink(encoded.constData());
#if defined(__linux__)
    // Set socket mode before bind on Linux to eliminate any permission window.
    (void)::fchmod(fd, 0600);
#endif
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, encoded.constData(), std::size_t(encoded.size()) + 1);
    if (::bind(fd, reinterpret_cast<const struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        if (error) {
            *error = QStringLiteral("bind(%1) failed: %2").arg(path, qt_error_string(errno));
        }
        ::close(fd);
        return -1;
    }
    if (::chmod(encoded.constData(), 0600) != 0) {
        if (error) {
            *error = QStringLiteral("chmod(%1) failed: %2").arg(path, qt_error_string(errno));
        }
        ::unlink(encoded.constData());
        ::close(fd);
        return -1;
    }
    if (::listen(fd, 32) != 0) {
        if (error) {
            *error = QStringLiteral("listen(%1) failed: %2").arg(path, qt_error_string(errno));
        }
        ::unlink(encoded.constData());
        ::close(fd);
        return -1;
    }
    return fd;
}

void closeAllFds(std::vector<int>& fds)
{
    for (int fd : fds) {
        if (fd >= 0) {
            ::close(fd);
        }
    }
    fds.clear();
}

std::string remoteMediaSocketPath(const QString& directory, const QString& sessionId)
{
    std::string dir = directory.toStdString();
    while (dir.size() > 1 && dir.back() == '/') {
        dir.pop_back();
    }
    return dir + "/afterglow-media-" + sessionId.toStdString() + ".sock";
}

bool defaultDecodeCompressed(std::string_view bytes, std::uint32_t& width, std::uint32_t& height,
                             std::vector<std::uint8_t>& rgba, int cancelFd)
{
    AfterglowMux::ImageDecoder* dec = ProgramImages::decoder();
    if (!dec || bytes.empty()) {
        return false;
    }
    if (bytes.size() >= 8 && std::memcmp(bytes.data(), "\x89PNG\r\n\x1a\n", 8) == 0) {
        return dec->decode(bytes, AfterglowMux::ImageFormats::Png, width, height, rgba, cancelFd);
    }
    const bool isJpeg = bytes.size() >= 3 && std::uint8_t(bytes[0]) == 0xFFu && std::uint8_t(bytes[1]) == 0xD8u
        && std::uint8_t(bytes[2]) == 0xFFu;
    const bool isWebp = bytes.size() >= 12 && std::memcmp(bytes.data(), "RIFF", 4) == 0
        && std::memcmp(bytes.data() + 8, "WEBP", 4) == 0;
    if (!isJpeg && !isWebp) {
        return false;
    }
    std::vector<AfterglowMux::DecodedFrame> frames;
    if (!dec->decodeFrames(bytes, AfterglowMux::ImageDecoder::MaxBytes, frames, cancelFd) || frames.empty()) {
        return false;
    }
    width = frames.front().width;
    height = frames.front().height;
    rgba = std::move(frames.front().rgba);
    return true;
}

MediaServer::PaneOps makeControlOps(Control& control)
{
    MediaServer::PaneOps ops;
    ops.allocateMediaId = [&control](quint32 paneId, std::uint32_t candidate) -> std::uint32_t {
        Pane* pane = control.findPane(paneId);
        return pane ? pane->allocateMediaId(candidate) : 0;
    };
    ops.installMediaImage = [&control](quint32 paneId, std::uint32_t imageId, AfterglowVt::ImageFrame frame,
                                       std::uint64_t graceMs) -> bool {
        Pane* pane = control.findPane(paneId);
        return pane ? pane->installMediaImage(imageId, std::move(frame), graceMs) : false;
    };
    ops.removeMediaImage = [&control](quint32 paneId, std::uint32_t imageId) -> bool {
        Pane* pane = control.findPane(paneId);
        return pane ? pane->removeMediaImage(imageId) : false;
    };
    ops.notifyMediaFrameReady = [&control](quint32 paneId) {
        if (Pane* pane = control.findPane(paneId)) {
            pane->notifyMediaFrameReady();
        }
    };
    ops.cellSizePx = [&control](quint32 paneId) -> std::pair<std::uint16_t, std::uint16_t> {
        Pane* pane = control.findPane(paneId);
        return pane ? pane->cellSizePx() : std::pair<std::uint16_t, std::uint16_t>{0, 0};
    };
    ops.graphicsQuotaBytes = [&control](quint32 paneId) -> std::size_t {
        Pane* pane = control.findPane(paneId);
        return pane ? pane->graphicsQuotaBytes() : AfterglowVt::GraphicsStore::DefaultQuota;
    };
    ops.setMediaAnswer = [&control](quint32 paneId, const Media::DiscoveryAnswer& answer, bool remote) -> bool {
        return control.setMediaSocket(paneId, answer, remote);
    };
    ops.paneSshForwardEnabled = [&control](quint32 paneId) -> bool {
        const Settings s = control.paneSettings(paneId);
        return s.media.enabled && s.media.sshForward;
    };
    ops.runsIn = [&control](quint32 paneId, qint64 pid, bool overlay) -> bool {
        return control.runsIn(paneId, pid, overlay);
    };
    return ops;
}

constexpr std::uint32_t MaxMediaDimPx =
    std::min<std::uint32_t>(Media::DefaultMaxDimPx, std::uint32_t(AfterglowProto::GraphicsMaxSide));
constexpr int MaxAcceptsPerTick = 16;
constexpr int MaxReadsPerTick = 16;
constexpr std::size_t WriteBufCompactThreshold = 64u * 1024u;

} // namespace

struct MediaServer::PaneEntry
{
    Media::Token token{};
    std::string tokenHex;
    int activeFds = 0;
    int activePools = 0;
    std::size_t poolBytes = 0;
    bool visible = true;
};

struct MediaServer::MappedPool
{
    void* addr = nullptr;
    std::size_t sizeBytes = 0;

    ~MappedPool()
    {
        if (addr && addr != MAP_FAILED && sizeBytes > 0) {
            ::munmap(addr, sizeBytes);
            addr = nullptr;
        }
    }
};

class MediaServer::LiveVideoSource final : public AfterglowVt::LiveImageSource
{
public:
    LiveVideoSource(QPointer<MediaServer> server, quint64 connId, std::uint32_t streamId)
        : m_server(std::move(server))
        , m_connId(connId)
        , m_streamId(streamId)
    {
    }

    std::uint64_t publish(std::shared_ptr<const MappedPool> pool, std::uint64_t offset, std::uint32_t width,
                          std::uint32_t height, std::uint32_t stride, std::uint64_t frameId)
    {
        std::uint64_t dropped = 0;
        {
            std::lock_guard lock(m_mutex);
            if (m_invalidated) {
                return frameId;
            }
            if (!m_acquired && m_current.frameId != 0) {
                dropped = m_current.frameId;
            }
            const std::uint64_t nextGen = m_generation.load(std::memory_order_relaxed) + 1;
            m_current.rgba = static_cast<const std::uint8_t*>(pool->addr) + offset;
            m_current.width = width;
            m_current.height = height;
            m_current.stride = stride;
            m_current.generation = nextGen;
            m_current.frameId = frameId;
            m_current.mappingKeepAlive = std::move(pool);
            m_acquired = false;
            m_generation.store(nextGen, std::memory_order_release);
        }
        return dropped;
    }

    void invalidate()
    {
        std::lock_guard lock(m_mutex);
        m_invalidated = true;
        m_server.clear();
        m_current = {};
        m_acquired = true;
        m_generation.store(0, std::memory_order_release);
    }

    std::uint64_t generation() const noexcept override
    {
        return m_generation.load(std::memory_order_acquire);
    }

    Snapshot acquireLatest() const override
    {
        std::lock_guard lock(m_mutex);
        if (m_invalidated || !m_current.rgba) {
            return {};
        }
        Snapshot out = m_current;
        if (m_acquired) {
            out.frameId = 0;
        } else {
            m_acquired = true;
        }
        return out;
    }

    void onFrameConsumed(std::uint64_t frameId) override
    {
        if (frameId == 0) {
            return;
        }
        std::lock_guard lock(m_mutex);
        if (m_acquired && m_current.frameId == frameId) {
            // Release mappingKeepAlive and drop the raw slot pointer now that the client
            // will reclaim this ring slot; keep m_generation intact for cached textures.
            m_current.rgba = nullptr;
            m_current.frameId = 0;
            m_current.mappingKeepAlive.reset();
        }
        if (m_invalidated || !m_server) {
            return;
        }
        const QPointer<MediaServer> server = m_server;
        const quint64 connId = m_connId;
        const std::uint32_t streamId = m_streamId;
        QMetaObject::invokeMethod(
            server,
            [server, connId, streamId, frameId] {
                if (server) {
                    server->releaseVideoFrame(connId, streamId, frameId);
                }
            },
            Qt::QueuedConnection);
    }

private:
    mutable std::mutex m_mutex;
    QPointer<MediaServer> m_server;
    quint64 m_connId = 0;
    std::uint32_t m_streamId = 0;
    std::atomic<std::uint64_t> m_generation{0};
    Snapshot m_current;
    mutable bool m_acquired = true;
    bool m_invalidated = false;
};

struct MediaServer::DecodeJob
{
    quint64 id = 0;
    quint32 paneId = 0;
    QString remoteSessionId;
    std::atomic<bool> cancelled{false};
    AfterglowProto::UniqueFd cancelFd{::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)};

    void cancel()
    {
        if (!cancelled.exchange(true, std::memory_order_acq_rel) && cancelFd.valid()) {
            const std::uint64_t one = 1;
            (void)!::write(cancelFd.get(), &one, sizeof(one));
        }
    }
};

struct MediaServer::UploadStream
{
    std::uint32_t streamId = 0;
    std::uint32_t imageId = 0;
    Media::MediaKind kind = Media::MediaKind::Image;
    Media::Codec codec = Media::Codec::Png;
    std::uint16_t flags = 0;
    std::uint32_t widthPx = 0;
    std::uint32_t heightPx = 0;
    std::size_t expectedRgbaBytes = 0;
    std::uint32_t remainingCredit = 0;
    std::vector<std::uint8_t> accumulated;
    bool decoding = false;
    bool finished = false;
    std::shared_ptr<DecodeJob> decodeJob;
    std::shared_ptr<LiveVideoSource> liveSource;
};

struct MediaServer::ClientConnection
{
    quint64 id = 0;
    int fd = -1;
    bool isRemote = false;
    QString remoteSessionId;
    bool authenticated = false;
    quint32 paneId = 0;
    std::uint32_t nextStreamId = 1;
    Media::FrameReader reader{true, Media::DefaultLocalMaxInlineBytes};
    std::vector<int> pendingFds;
    std::vector<std::uint8_t> writeBuf;
    std::size_t writeOffset = 0;
    bool closeAfterWrite = false;
    std::unique_ptr<QSocketNotifier> readNotifier;
    std::unique_ptr<QSocketNotifier> writeNotifier;
    QHash<std::uint32_t, UploadStream> streams;
    QHash<std::uint32_t, std::shared_ptr<MappedPool>> pools;

    ~ClientConnection()
    {
        readNotifier.reset();
        writeNotifier.reset();
        closeAllFds(pendingFds);
        if (fd >= 0) {
            ::close(fd);
            fd = -1;
        }
    }
};

struct MediaServer::RemoteSession
{
    QString sessionId;
    quint32 pane = 0;
    qint64 openerPid = -1;
    quint64 order = 0;
    bool overlay = false;
    QString host;
    QString localSocket;
    QString remotePath;
    QStringList ssh;
    QString destination;
    Media::Token token{};
    std::string tokenHex;
    int listenFd = -1;
    int lockFd = -1;
    int pidfd = -1;
    std::unique_ptr<QSocketNotifier> acceptNotifier;
    std::unique_ptr<QSocketNotifier> pidNotifier;
    Media::DiscoveryAnswer answer;
    bool answering = false;

    void closeListener()
    {
        acceptNotifier.reset();
        if (listenFd >= 0) {
            ::close(listenFd);
            listenFd = -1;
        }
        if (!localSocket.isEmpty()) {
            QFile::remove(localSocket);
            if (lockFd >= 0) {
                InstanceSocket::unlock(localSocket, lockFd);
                lockFd = -1;
            }
            localSocket.clear();
        }
    }

    ~RemoteSession()
    {
        closeListener();
        pidNotifier.reset();
        if (pidfd >= 0) {
            ::close(pidfd);
            pidfd = -1;
        }
    }
};

MediaServer::MediaServer(Control& control, SettingsStore& settings, QObject* parent)
    : QObject(parent)
    , m_settings(settings)
    , m_ops(makeControlOps(control))
    , m_decode(&defaultDecodeCompressed)
    , m_runtimeDir(InstanceSocket::runtimeDirectory())
    , m_isProcessServer(true)
    , m_decodePool(std::make_unique<QThreadPool>())
{
    m_decodePool->setMaxThreadCount(4);
    // A window makes a pane before it puts it in a split or a tab, and
    // Control finds a pane only there (also for its OSC 24569 answer).
    // Queued, the registration comes once the split or the tab is made: no
    // event loop runs between the two. A hello from the pane's program comes
    // later. The server accepts the connection in one pass of the loop and
    // reads it in a later pass.
    connect(
        &control, &Control::paneCreated, this,
        [this, &control](quint32 id) {
            if (Pane* p = control.findPane(id); p && !p->isSessionPane() && p->hasMediaToken()) {
                registerPane(id, p->mediaToken());
                setPaneVisible(id, p->isSeen());
                connect(p, &Pane::seenChanged, this, [this, id](bool seen) {
                    setPaneVisible(id, seen);
                });
            }
        },
        Qt::QueuedConnection);
    connect(&control, &Control::paneClosed, this, &MediaServer::unregisterPane);
    connect(&control, &Control::paneMoved, this, &MediaServer::applySettings);
    connect(&control, &Control::windowProfileChanged, this, &MediaServer::applySettings);
    initConnections();
}

MediaServer::MediaServer(SettingsStore& settings, PaneOps ops, QString runtimeDir, QObject* parent)
    : QObject(parent)
    , m_settings(settings)
    , m_ops(std::move(ops))
    , m_decode(&defaultDecodeCompressed)
    , m_runtimeDir(std::move(runtimeDir))
    , m_isProcessServer(false)
    , m_decodePool(std::make_unique<QThreadPool>())
{
    m_decodePool->setMaxThreadCount(4);
    initConnections();
}

MediaServer::~MediaServer()
{
    for (const auto& job : std::as_const(m_inflightDecodes)) {
        if (job) {
            job->cancel();
        }
    }
    if (m_decodePool) {
        m_decodePool->waitForDone();
    }
    m_inflightDecodes.clear();
    const QStringList remoteIds = m_remoteSessions.keys();
    for (const QString& id : remoteIds) {
        closeRemoteSession(id, true);
    }
    std::vector<quint64> connIds;
    connIds.reserve(m_connections.size());
    for (const auto& [cid, _] : m_connections) {
        connIds.push_back(cid);
    }
    for (quint64 cid : connIds) {
        closeConnection(cid);
    }
    m_activeUploadsTotal = 0;
    m_activeFdsTotal = 0;
    m_activePoolsTotal = 0;
    m_activePoolBytesTotal = 0;
    stopLocalListener();
}

QString MediaServer::processPath()
{
    return g_processMediaSocketPath;
}

void MediaServer::initConnections()
{
    connect(&m_settings, &SettingsStore::changed, this, &MediaServer::applySettings);
    connect(&m_settings, &SettingsStore::profileChanged, this, &MediaServer::applySettings);
    applySettings();
}

void MediaServer::setDecoder(DecodeFn decoder)
{
    m_decode = decoder ? std::move(decoder) : DecodeFn(&defaultDecodeCompressed);
}

bool MediaServer::runsIn(quint32 pane, qint64 pid, bool overlay) const
{
    return m_ops.runsIn ? m_ops.runsIn(pane, pid, overlay) : false;
}

void MediaServer::applySettings()
{
    const bool enabled = m_settings.settings().media.enabled;
    if (enabled && m_localListenFd < 0) {
        startLocalListener();
    } else if (!enabled && m_localListenFd >= 0) {
        std::vector<quint64> ids;
        ids.reserve(m_connections.size());
        for (const auto& [id, _] : m_connections) {
            ids.push_back(id);
        }
        for (quint64 id : ids) {
            closeConnection(id);
        }
        stopLocalListener();
    }

    const QStringList remoteIds = m_remoteSessions.keys();
    for (const QString& id : remoteIds) {
        const auto it = m_remoteSessions.constFind(id);
        if (it == m_remoteSessions.cend()) {
            continue;
        }
        const bool allowed = enabled && (!m_ops.paneSshForwardEnabled || m_ops.paneSshForwardEnabled(it.value()->pane));
        if (!allowed) {
            closeRemoteSession(id, true);
        }
    }

    const QList<quint32> paneIds = m_panes.keys();
    for (quint32 paneId : paneIds) {
        refreshPaneAnswer(paneId);
    }
}

void MediaServer::startLocalListener()
{
    if (m_localListenFd >= 0 || m_runtimeDir.isEmpty()) {
        return;
    }
    const auto suffix = AfterglowProto::randomHex(8);
    if (!suffix) {
        qCWarning(lcMedia) << "failed to generate random suffix for local media socket";
        return;
    }
    const QString path = m_runtimeDir
        + QStringLiteral("/afterglow-media-%1-%2.sock").arg(::getpid()).arg(QString::fromStdString(*suffix));
    const int lock = InstanceSocket::lock(path);
    if (lock < 0) {
        qCWarning(lcMedia) << "cannot lock local media socket" << path;
        return;
    }
    QString err;
    const int fd = createListeningUnixSocket(path, &err);
    if (fd < 0) {
        InstanceSocket::unlock(path, lock);
        qCWarning(lcMedia).noquote() << "cannot start local media listener:" << err;
        return;
    }
    m_localListenFd = fd;
    m_localLockFd = lock;
    m_localSocketPath = path;
    if (m_isProcessServer) {
        g_processMediaSocketPath = path;
    }
    auto* notifier = new QSocketNotifier(m_localListenFd, QSocketNotifier::Read, this);
    connect(notifier, &QSocketNotifier::activated, this, [this] {
        acceptConnection(m_localListenFd, {});
    });
    m_localAcceptNotifier.reset(notifier);
}

void MediaServer::stopLocalListener()
{
    m_localAcceptNotifier.reset();
    if (m_localListenFd >= 0) {
        ::close(m_localListenFd);
        m_localListenFd = -1;
    }
    if (!m_localSocketPath.isEmpty()) {
        QFile::remove(m_localSocketPath);
        if (m_localLockFd >= 0) {
            InstanceSocket::unlock(m_localSocketPath, m_localLockFd);
            m_localLockFd = -1;
        }
        if (m_isProcessServer && g_processMediaSocketPath == m_localSocketPath) {
            g_processMediaSocketPath.clear();
        }
        m_localSocketPath.clear();
    }
}

void MediaServer::registerPane(quint32 paneId, const Media::Token& token)
{
    PaneEntry entry;
    entry.token = token;
    entry.tokenHex = Media::tokenToHex(token);
    m_panes.insert(paneId, std::move(entry));
    refreshPaneAnswer(paneId);
}

void MediaServer::unregisterPane(quint32 paneId)
{
    std::vector<quint64> connIds;
    connIds.reserve(m_connections.size());
    for (const auto& [cid, _] : m_connections) {
        connIds.push_back(cid);
    }
    for (quint64 cid : connIds) {
        const auto it = m_connections.find(cid);
        if (it != m_connections.end() && it->second->authenticated && it->second->paneId == paneId) {
            if (!it->second->streams.isEmpty()) {
                const auto payload = Media::encodeClose(Media::Close{Media::CloseReason::PaneClosed});
                sendFrame(*it->second, Media::MessageType::Close, 0, 0, payload);
            }
            closeConnection(cid);
        }
    }
    const QStringList remoteIds = m_remoteSessions.keys();
    for (const QString& sid : remoteIds) {
        const auto it = m_remoteSessions.constFind(sid);
        if (it != m_remoteSessions.cend() && it.value()->pane == paneId) {
            closeRemoteSession(sid, true);
        }
    }
    for (const auto& job : std::as_const(m_inflightDecodes)) {
        if (job && job->paneId == paneId) {
            job->cancel();
        }
    }
    m_panes.remove(paneId);
}

void MediaServer::setPaneVisible(quint32 paneId, bool visible)
{
    auto pit = m_panes.find(paneId);
    if (pit == m_panes.end() || pit->visible == visible) {
        return;
    }
    pit->visible = visible;

    const auto payload = Media::encodeControl(Media::ControlMessage{
        Media::ControlKind::Visibility,
        std::uint32_t(visible ? Media::VisibilityState::Visible : Media::VisibilityState::Hidden),
    });
    std::vector<std::pair<quint64, std::uint32_t>> targets;
    for (const auto& [cid, conn] : m_connections) {
        if (!conn->authenticated || conn->paneId != paneId) {
            continue;
        }
        for (const auto& stream : std::as_const(conn->streams)) {
            if (!stream.finished && stream.kind == Media::MediaKind::Video) {
                targets.emplace_back(cid, stream.streamId);
            }
        }
    }
    for (const auto& [cid, sid] : targets) {
        const auto cit = m_connections.find(cid);
        if (cit != m_connections.end() && cit->second->streams.contains(sid)) {
            sendFrame(*cit->second, Media::MessageType::Control, sid, 0, payload);
        }
    }
    if (visible && !targets.empty() && m_ops.notifyMediaFrameReady) {
        m_ops.notifyMediaFrameReady(paneId);
    }
}

bool MediaServer::sshForwardEnabled() const
{
    if (!m_settings.settings().media.enabled) {
        return false;
    }
    if (m_settings.settings().media.sshForward) {
        return true;
    }
    for (const std::shared_ptr<SettingsStore>& profile : m_settings.liveProfiles()) {
        if (profile && profile->settings().media.sshForward) {
            return true;
        }
    }
    return false;
}

bool MediaServer::paneSshForwardEnabled(quint32 paneId) const
{
    if (!m_settings.settings().media.enabled || !m_panes.contains(paneId)) {
        return false;
    }
    if (m_ops.paneSshForwardEnabled) {
        return m_ops.paneSshForwardEnabled(paneId);
    }
    return m_settings.settings().media.sshForward;
}

QString MediaServer::openRemoteSession(const RemoteRequest& request, RemoteOpened& out)
{
    out = {};
    if (!m_settings.settings().media.enabled) {
        return QStringLiteral("sideband media is off (Media.enabled)");
    }
    if (request.overlay) {
        return QStringLiteral("overlay panes do not support forwarded sideband media sockets");
    }
    if (!m_panes.contains(request.pane)) {
        return QStringLiteral("no pane %1").arg(request.pane);
    }
    if (m_ops.paneSshForwardEnabled && !m_ops.paneSshForwardEnabled(request.pane)) {
        return QStringLiteral("remote media forwarding is off (Media.sshForward)");
    }
    if (request.pid <= 0 || request.pid > INT_MAX) {
        return QStringLiteral("a process ID is a whole number from 1");
    }
    if (request.host.isEmpty() || request.host.size() > MaxHostLength || !cleanText(request.host)) {
        return QStringLiteral("the host is 1 to %1 characters of text with no control characters").arg(MaxHostLength);
    }
    if (!forwardable(request.directory)) {
        return QStringLiteral(
            "the remote directory must be an absolute path of text with no ':', '\\' and control characters");
    }
    if (request.ssh.size() > MaxSshOptions) {
        return QStringLiteral("ssh takes at most %1 options here").arg(MaxSshOptions);
    }
    if (request.destination.isEmpty() || request.destination.startsWith(QLatin1Char('-'))) {
        return QStringLiteral("the ssh destination must not be empty or start with '-'");
    }
    if (m_remoteSessions.size() >= MaxRemoteSessionsTotal) {
        return QStringLiteral("afterglow has %1 remote media sessions already").arg(MaxRemoteSessionsTotal);
    }
    const auto ofPane = std::count_if(m_remoteSessions.cbegin(), m_remoteSessions.cend(), [&](const auto& s) {
        return s->pane == request.pane;
    });
    if (ofPane >= MaxRemoteSessionsPerPane) {
        return QStringLiteral("pane %1 has %2 remote media sessions already")
            .arg(request.pane)
            .arg(MaxRemoteSessionsPerPane);
    }

    const auto sessionHex = AfterglowProto::randomHex(Remote::TokenBytes);
    Media::Token remoteTok{};
    if (!sessionHex || !AfterglowProto::randomBytes(remoteTok.data(), remoteTok.size())) {
        return QStringLiteral("the kernel gave no random bytes for the media token");
    }

    auto session = std::make_shared<RemoteSession>();
    session->sessionId = QString::fromStdString(*sessionHex);
    session->pane = request.pane;
    session->openerPid = request.openerPid;
    session->order = ++m_remoteOrder;
    session->overlay = request.overlay;
    session->host = request.host;
    session->ssh = request.ssh;
    session->destination = request.destination;
    session->token = remoteTok;
    session->tokenHex = Media::tokenToHex(remoteTok);
    session->pidfd = int(::syscall(SYS_pidfd_open, pid_t(request.pid), 0));
    if (session->pidfd < 0) {
        return QStringLiteral("no process %1: %2").arg(request.pid).arg(qt_error_string(errno));
    }

    const std::string remotePath = remoteMediaSocketPath(request.directory, session->sessionId);
    session->remotePath = QString::fromStdString(remotePath);

    if (remotePath.size() > Remote::MaxPathBytes) {
        session->answer = Media::DiscoveryAnswer{{}, {}, Media::DiscoveryError::Length};
        session->answering = true;
    } else {
        if (m_runtimeDir.isEmpty()) {
            return QStringLiteral("XDG_RUNTIME_DIR is not set, so there is no private place for the media socket");
        }
        const QString local = m_runtimeDir + QStringLiteral("/afterglow-media-ssh-%1.sock").arg(session->sessionId);
        if (std::size_t(QFile::encodeName(local).size()) > AfterglowProto::MaxSocketPathBytes) {
            return QStringLiteral("the local media socket path %1 is too long").arg(local);
        }
        if (!forwardable(local)) {
            return QStringLiteral("XDG_RUNTIME_DIR %1 has a ':', a '\\' or a control character").arg(m_runtimeDir);
        }
        session->lockFd = InstanceSocket::lock(local);
        if (session->lockFd < 0) {
            return QStringLiteral("cannot lock %1.lock").arg(local);
        }
        session->localSocket = local;
        QString err;
        session->listenFd = createListeningUnixSocket(local, &err);
        if (session->listenFd < 0) {
            return err;
        }
        session->acceptNotifier = std::make_unique<QSocketNotifier>(session->listenFd, QSocketNotifier::Read);
        const QString sid = session->sessionId;
        const int listenFd = session->listenFd;
        connect(session->acceptNotifier.get(), &QSocketNotifier::activated, this, [this, listenFd, sid] {
            acceptConnection(listenFd, sid);
        });
        session->answer = Media::DiscoveryAnswer{remotePath, session->tokenHex, Media::DiscoveryError::Off};
    }

    session->pidNotifier = std::make_unique<QSocketNotifier>(session->pidfd, QSocketNotifier::Read);
    const QString sid = session->sessionId;
    connect(
        session->pidNotifier.get(), &QSocketNotifier::activated, this,
        [this, sid] {
            closeRemoteSession(sid, true);
        },
        Qt::QueuedConnection);

    m_remoteSessions.insert(session->sessionId, session);
    if (session->answering) {
        refreshPaneAnswer(request.pane);
    }

    out.sessionId = session->sessionId;
    out.socket = session->localSocket;
    out.path = session->remotePath;
    if (session->answer.path.empty()) {
        out.error = QString::fromLatin1(Media::discoveryErrorName(session->answer.error));
    }
    return {};
}

QString MediaServer::remoteForwarded(const QString& sessionId, qint64 callerPid)
{
    const std::shared_ptr<RemoteSession> session = m_remoteSessions.value(sessionId);
    if (!session) {
        return QStringLiteral("no remote media socket %1: its session has ended").arg(sessionId);
    }
    if (callerPid > 0
        && ((session->openerPid > 0 && callerPid != session->openerPid)
            || (session->openerPid <= 0 && !runsIn(session->pane, callerPid, session->overlay)))) {
        return QStringLiteral("only the process that opened remote media socket %1 may confirm it").arg(sessionId);
    }
    if (session->localSocket.isEmpty()) {
        return QStringLiteral("remote media socket %1 is closed").arg(sessionId);
    }
    if (!session->answering) {
        session->answering = true;
        refreshPaneAnswer(session->pane);
    }
    return {};
}

QString MediaServer::remoteFailed(const QString& sessionId, const QString& reason, qint64 callerPid)
{
    const std::shared_ptr<RemoteSession> session = m_remoteSessions.value(sessionId);
    if (!session) {
        return QStringLiteral("no remote media socket %1").arg(sessionId);
    }
    if (callerPid > 0
        && ((session->openerPid > 0 && callerPid != session->openerPid)
            || (session->openerPid <= 0 && !runsIn(session->pane, callerPid, session->overlay)))) {
        return QStringLiteral("only the process that opened remote media socket %1 may report failure").arg(sessionId);
    }
    if (reason != QLatin1String("forward")) {
        return QStringLiteral("the reason of a failed forward is forward");
    }
    if (session->localSocket.isEmpty()) {
        return QStringLiteral("remote media socket %1 has no forward").arg(sessionId);
    }
    // Close active connections for this session and its listener.
    std::vector<quint64> connIds;
    connIds.reserve(m_connections.size());
    for (const auto& [cid, _] : m_connections) {
        connIds.push_back(cid);
    }
    for (quint64 cid : connIds) {
        const auto it = m_connections.find(cid);
        if (it != m_connections.end() && it->second->remoteSessionId == sessionId) {
            closeConnection(cid);
        }
    }
    session->closeListener();
    session->answer = Media::DiscoveryAnswer{{}, {}, Media::DiscoveryError::Forward};
    session->answering = true;
    refreshPaneAnswer(session->pane);
    return {};
}

void MediaServer::closeRemoteSession(const QString& sessionId, bool sendCancel)
{
    const std::shared_ptr<RemoteSession> session = m_remoteSessions.take(sessionId);
    if (!session) {
        return;
    }
    std::vector<quint64> connIds;
    connIds.reserve(m_connections.size());
    for (const auto& [cid, _] : m_connections) {
        connIds.push_back(cid);
    }
    for (quint64 cid : connIds) {
        const auto it = m_connections.find(cid);
        if (it != m_connections.end() && it->second->remoteSessionId == sessionId) {
            closeConnection(cid);
        }
    }
    if (sendCancel && !session->localSocket.isEmpty()) {
        cancelRemoteForward(*session);
    }
    session->closeListener();
    refreshPaneAnswer(session->pane);
}

void MediaServer::cancelRemoteForward(const RemoteSession& session) const
{
    QProcess ssh;
    ssh.setProgram(m_sshProgram);
    ssh.setArguments(session.ssh
                     + QStringList{QStringLiteral("-O"), QStringLiteral("cancel"), QStringLiteral("-R"),
                                   session.remotePath + QLatin1Char(':') + session.localSocket, QStringLiteral("--"),
                                   session.destination});
    ssh.setStandardInputFile(QProcess::nullDevice());
    ssh.setStandardOutputFile(QProcess::nullDevice());
    ssh.setStandardErrorFile(QProcess::nullDevice());
    if (!ssh.startDetached()) {
        qCWarning(lcMedia) << "cannot run" << m_sshProgram << "to cancel a remote media forward";
    }
}

void MediaServer::refreshPaneAnswer(quint32 paneId)
{
    if (!m_ops.setMediaAnswer) {
        return;
    }
    const RemoteSession* newest = nullptr;
    for (const auto& session : std::as_const(m_remoteSessions)) {
        if (!session->overlay && session->pane == paneId && session->answering
            && (!newest || session->order > newest->order)) {
            newest = session.get();
        }
    }

    Media::DiscoveryAnswer localAnswer{{}, {}, Media::DiscoveryError::Off};
    if (m_settings.settings().media.enabled && !m_localSocketPath.isEmpty()) {
        const auto it = m_panes.constFind(paneId);
        if (it != m_panes.cend() && !it.value().tokenHex.empty()) {
            const std::string path = QFile::encodeName(m_localSocketPath).toStdString();
            if (path.size() <= Remote::MaxPathBytes) {
                localAnswer.path = path;
                localAnswer.token = it.value().tokenHex;
            } else {
                localAnswer.error = Media::DiscoveryError::Length;
            }
        }
    }

    const Media::DiscoveryAnswer paneAnswer = newest ? newest->answer : localAnswer;
    m_ops.setMediaAnswer(paneId, paneAnswer, newest != nullptr);
}

void MediaServer::acceptConnection(int listenFd, const QString& remoteSessionId)
{
    for (int accepted = 0; accepted < MaxAcceptsPerTick; ++accepted) {
#if defined(__linux__)
        const int clientFd = ::accept4(listenFd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
#else
        const int clientFd = ::accept(listenFd, nullptr, nullptr);
        if (clientFd >= 0) {
            const int flags = ::fcntl(clientFd, F_GETFL, 0);
            if (flags >= 0) {
                (void)::fcntl(clientFd, F_SETFL, flags | O_NONBLOCK);
            }
            (void)::fcntl(clientFd, F_SETFD, FD_CLOEXEC);
        }
#endif
        if (clientFd < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }

        if (!verifyPeerSameUid(clientFd)) {
            ::close(clientFd);
            continue;
        }

        const bool isRemote = !remoteSessionId.isEmpty();
        if (isRemote) {
            int countForSession = 0;
            for (const auto& [_, c] : m_connections) {
                if (c->remoteSessionId == remoteSessionId) {
                    ++countForSession;
                }
            }
            if (countForSession >= MaxConnectionsPerSshSession) {
                ::close(clientFd);
                continue;
            }
        } else {
            int localCount = 0;
            for (const auto& [_, c] : m_connections) {
                if (!c->isRemote) {
                    ++localCount;
                }
            }
            if (localCount >= MaxLocalConnections) {
                ::close(clientFd);
                continue;
            }
        }

        auto conn = std::make_unique<ClientConnection>();
        conn->id = m_nextConnId++;
        conn->fd = clientFd;
        conn->isRemote = isRemote;
        conn->remoteSessionId = remoteSessionId;
        conn->reader =
            Media::FrameReader(true, isRemote ? Media::DefaultSshCreditWindowBytes : Media::DefaultLocalMaxInlineBytes);

        const quint64 cid = conn->id;
        conn->readNotifier = std::make_unique<QSocketNotifier>(clientFd, QSocketNotifier::Read);
        connect(conn->readNotifier.get(), &QSocketNotifier::activated, this, [this, cid] {
            onClientReadable(cid);
        });
        conn->writeNotifier = std::make_unique<QSocketNotifier>(clientFd, QSocketNotifier::Write);
        conn->writeNotifier->setEnabled(false);
        connect(conn->writeNotifier.get(), &QSocketNotifier::activated, this, [this, cid] {
            onClientWritable(cid);
        });
        m_connections.emplace(cid, std::move(conn));
    }
}

void MediaServer::onClientReadable(quint64 connId)
{
    const auto it = m_connections.find(connId);
    if (it == m_connections.end()) {
        return;
    }
    ClientConnection* conn = it->second.get();
    if (conn->closeAfterWrite) {
        return;
    }

    std::array<std::uint8_t, MaxReadChunkBytes> buf{};
    alignas(struct cmsghdr) char cmsgBuf[CMSG_SPACE(sizeof(int) * MaxControlFdsPerMsg)]{};

    for (int reads = 0; reads < MaxReadsPerTick; ++reads) {
        struct iovec iov{};
        iov.iov_base = buf.data();
        iov.iov_len = buf.size();

        struct msghdr msg{};
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        msg.msg_control = cmsgBuf;
        msg.msg_controllen = sizeof(cmsgBuf);

        int flags = 0;
#ifdef MSG_CMSG_CLOEXEC
        flags |= MSG_CMSG_CLOEXEC;
#endif
        const ssize_t n = ::recvmsg(conn->fd, &msg, flags);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            }
            closeConnection(connId);
            return;
        }
        if (n == 0) {
            closeConnection(connId);
            return;
        }

        // Collect any SCM_RIGHTS file descriptors attached to this read.
        for (struct cmsghdr* cmsg = CMSG_FIRSTHDR(&msg); cmsg != nullptr; cmsg = CMSG_NXTHDR(&msg, cmsg)) {
            if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SCM_RIGHTS) {
                const std::size_t dataLen = cmsg->cmsg_len > CMSG_LEN(0) ? cmsg->cmsg_len - CMSG_LEN(0) : 0;
                const std::size_t fdCount = dataLen / sizeof(int);
                for (std::size_t i = 0; i < fdCount; ++i) {
                    int receivedFd = -1;
                    std::memcpy(&receivedFd, CMSG_DATA(cmsg) + i * sizeof(int), sizeof(int));
                    if (receivedFd >= 0) {
#ifndef MSG_CMSG_CLOEXEC
                        (void)::fcntl(receivedFd, F_SETFD, FD_CLOEXEC);
#endif
                        conn->pendingFds.push_back(receivedFd);
                    }
                }
            }
        }

        if ((msg.msg_flags & MSG_CTRUNC) != 0) {
            closeAllFds(conn->pendingFds);
            sendError(*conn, 0, 0, Media::ErrorCode::Eproto, "ancillary control data truncated", true);
            return;
        }

        // Remote sockets never allow file descriptors under any circumstance.
        if (conn->isRemote && !conn->pendingFds.empty()) {
            closeAllFds(conn->pendingFds);
            sendError(*conn, 0, 0, Media::ErrorCode::Eproto, "file descriptors are not permitted on remote sockets",
                      true);
            return;
        }

        // Reject unauthenticated FDs or more than one queued FD immediately to prevent RLIMIT_NOFILE exhaustion.
        if (!conn->authenticated && !conn->pendingFds.empty()) {
            closeAllFds(conn->pendingFds);
            sendError(*conn, 0, 0, Media::ErrorCode::Eproto, "file descriptors require MEDIA_HELLO", true);
            return;
        }
        if (conn->pendingFds.size() > 1) {
            closeAllFds(conn->pendingFds);
            sendError(*conn, 0, 0, Media::ErrorCode::Eproto, "at most one file descriptor per frame", true);
            return;
        }

        conn->reader.feed(buf.data(), std::size_t(n));

        Media::Frame frame;
        while (true) {
            const auto status = conn->reader.next(frame);
            if (status == Media::FrameReader::Status::NeedMore) {
                break;
            }
            if (status == Media::FrameReader::Status::ProtocolError) {
                closeAllFds(conn->pendingFds);
                sendError(*conn, 0, 0, Media::ErrorCode::Eproto, "malformed media frame or preface", true);
                return;
            }
            std::vector<int> frameFds;
            if ((frame.header.flags & Media::FrameFlag::HasFds) != 0) {
                frameFds = std::move(conn->pendingFds);
                conn->pendingFds.clear();
            } else if (!conn->pendingFds.empty()) {
                closeAllFds(conn->pendingFds);
                sendError(*conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Eproto,
                          "unexpected file descriptor on frame without HAS_FDS", true);
                return;
            }
            handleFrame(*conn, frame, frameFds);
            closeAllFds(frameFds);
            // Connection may have been closed or marked for close.
            if (!m_connections.contains(connId) || conn->closeAfterWrite) {
                return;
            }
        }
    }
}

void MediaServer::onClientWritable(quint64 connId)
{
    const auto it = m_connections.find(connId);
    if (it == m_connections.end()) {
        return;
    }
    ClientConnection* conn = it->second.get();
    while (conn->writeOffset < conn->writeBuf.size()) {
        const std::size_t remaining = conn->writeBuf.size() - conn->writeOffset;
        int flags = 0;
#ifdef MSG_NOSIGNAL
        flags |= MSG_NOSIGNAL;
#endif
        const ssize_t n = ::send(conn->fd, conn->writeBuf.data() + conn->writeOffset, remaining, flags);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                if (conn->writeOffset >= WriteBufCompactThreshold && conn->writeOffset >= conn->writeBuf.size() / 2) {
                    conn->writeBuf.erase(conn->writeBuf.begin(),
                                         conn->writeBuf.begin() + std::ptrdiff_t(conn->writeOffset));
                    conn->writeOffset = 0;
                }
                return;
            }
            closeConnection(connId);
            return;
        }
        if (n == 0) {
            closeConnection(connId);
            return;
        }
        conn->writeOffset += std::size_t(n);
    }
    conn->writeBuf.clear();
    conn->writeOffset = 0;
    conn->writeNotifier->setEnabled(false);
    if (conn->closeAfterWrite) {
        closeConnection(connId);
    }
}

void MediaServer::handleFrame(ClientConnection& conn, const Media::Frame& frame, std::vector<int>& fds)
{
    if ((frame.header.flags & Media::FrameFlag::HasFds) != 0 && frame.header.type != Media::MessageType::Data
        && frame.header.type != Media::MessageType::PoolCreate) {
        closeAllFds(fds);
        sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Eproto,
                  "file descriptors are only valid on MEDIA_DATA and MEDIA_POOL_CREATE");
        return;
    }

    switch (frame.header.type) {
    case Media::MessageType::Hello:
        handleHello(conn, frame);
        break;
    case Media::MessageType::Open:
        handleOpen(conn, frame);
        break;
    case Media::MessageType::Data:
        handleData(conn, frame, fds);
        break;
    case Media::MessageType::PoolCreate:
        handlePoolCreate(conn, frame, fds);
        break;
    case Media::MessageType::PoolDestroy:
        handlePoolDestroy(conn, frame);
        break;
    case Media::MessageType::Frame:
        handleVideoFrame(conn, frame);
        break;
    case Media::MessageType::Close:
        handleClose(conn, frame);
        break;
    default:
        sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Eproto,
                  "unexpected client message type");
        break;
    }
}

std::optional<quint32> MediaServer::authenticateToken(const Media::Token& candidate,
                                                      const QString& remoteSessionId) const
{
    if (!remoteSessionId.isEmpty()) {
        const auto it = m_remoteSessions.constFind(remoteSessionId);
        if (it == m_remoteSessions.cend()) {
            return std::nullopt;
        }
        if (constantTimeEqual(it.value()->token, candidate)) {
            return it.value()->pane;
        }
        return std::nullopt;
    }
    std::optional<quint32> matched;
    for (auto it = m_panes.constBegin(); it != m_panes.constEnd(); ++it) {
        if (constantTimeEqual(it.value().token, candidate)) {
            matched = it.key();
        }
    }
    return matched;
}

void MediaServer::handleHello(ClientConnection& conn, const Media::Frame& frame)
{
    if (conn.authenticated) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Eproto, "duplicate MEDIA_HELLO", true);
        return;
    }
    const auto hello = Media::decodeHello(frame.payload.data(), frame.payload.size());
    if (!hello) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Einval, "invalid MEDIA_HELLO payload", true);
        return;
    }
    if (hello->protocolVersion != Media::ProtocolVersion) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Eunsup, "unsupported media protocol version", true);
        return;
    }
    const auto paneId = authenticateToken(hello->paneToken, conn.remoteSessionId);
    if (!paneId) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Eperm, "invalid pane capability token", true);
        return;
    }
    conn.authenticated = true;
    conn.paneId = *paneId;

    const auto cell = m_ops.cellSizePx ? m_ops.cellSizePx(conn.paneId) : std::pair<std::uint16_t, std::uint16_t>{0, 0};
    Media::Capabilities caps;
    caps.protocolVersion = Media::ProtocolVersion;
    caps.transportFlags = conn.isRemote
        ? Media::TransportFlag::Inline
        : (Media::TransportFlag::Inline | Media::TransportFlag::Memfd | Media::TransportFlag::Pool);
    caps.maxInlineBytes = conn.isRemote ? std::uint32_t(Media::DefaultSshCreditWindowBytes)
                                        : std::uint32_t(Media::DefaultLocalMaxInlineBytes);
    caps.maxDimPx = MaxMediaDimPx;
    caps.supportedCodecs = Media::CodecBit::AllV1;
    caps.cellWidthPx = cell.first;
    caps.cellHeightPx = cell.second;
    sendFrame(conn, Media::MessageType::Capabilities, 0, frame.header.seq, Media::encodeCapabilities(caps));
}

int MediaServer::activeUploadsForPane(quint32 paneId) const
{
    int count = 0;
    for (const auto& [_, c] : m_connections) {
        if (c->authenticated && c->paneId == paneId) {
            for (const auto& s : std::as_const(c->streams)) {
                if (!s.finished && !s.decoding) {
                    ++count;
                }
            }
        }
    }
    for (const auto& job : std::as_const(m_inflightDecodes)) {
        if (job && job->paneId == paneId) {
            ++count;
        }
    }
    return count;
}

int MediaServer::activeUploadsForRemoteSession(const QString& sessionId) const
{
    int count = 0;
    for (const auto& [_, c] : m_connections) {
        if (c->remoteSessionId == sessionId) {
            for (const auto& s : std::as_const(c->streams)) {
                if (!s.finished && !s.decoding) {
                    ++count;
                }
            }
        }
    }
    for (const auto& job : std::as_const(m_inflightDecodes)) {
        if (job && job->remoteSessionId == sessionId) {
            ++count;
        }
    }
    return count;
}

void MediaServer::handleOpen(ClientConnection& conn, const Media::Frame& frame)
{
    if (!conn.authenticated) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Eperm, "MEDIA_HELLO required before MEDIA_OPEN", true);
        return;
    }
    const auto open = Media::decodeOpen(frame.payload.data(), frame.payload.size());
    if (!open) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Einval, "invalid MEDIA_OPEN payload");
        return;
    }
    if (open->widthPx > MaxMediaDimPx || open->heightPx > MaxMediaDimPx) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Efbig, "image dimensions exceed maximum");
        return;
    }
    if (open->kind == Media::MediaKind::Video) {
        if (conn.isRemote) {
            sendError(conn, 0, frame.header.seq, Media::ErrorCode::Eunsup,
                      "video streaming is only supported on local sockets");
            return;
        }
        if (open->codec != Media::Codec::Rgba8) {
            sendError(conn, 0, frame.header.seq, Media::ErrorCode::Eunsup, "video streams require RGBA8 codec");
            return;
        }
        if ((open->flags & Media::OpenFlag::PersistOnClose) != 0) {
            sendError(conn, 0, frame.header.seq, Media::ErrorCode::Einval,
                      "PERSIST_ON_CLOSE is not supported for video streams");
            return;
        }
        if (open->widthPx == 0 || open->heightPx == 0) {
            sendError(conn, 0, frame.header.seq, Media::ErrorCode::Einval, "video streams require non-zero dimensions");
            return;
        }
        std::uint64_t frameBytes = 0;
        if (!Media::checkedBufferBounds(MaxPoolBytesPerPane, 0, std::uint64_t(open->widthPx) * 4u, open->heightPx,
                                        &frameBytes)) {
            sendError(conn, 0, frame.header.seq, Media::ErrorCode::Efbig, "video frame exceeds maximum pool size");
            return;
        }
        if (m_activeUploadsTotal >= MaxUploadsTotal || activeUploadsForPane(conn.paneId) >= MaxUploadsPerPane) {
            sendError(conn, 0, frame.header.seq, Media::ErrorCode::Enospc, "active stream quota exceeded");
            return;
        }
        std::uint32_t candidate = 0;
        (void)AfterglowProto::randomBytes(&candidate, sizeof(candidate));
        if (candidate == 0) {
            candidate = 1;
        }
        const std::uint32_t imageId = m_ops.allocateMediaId ? m_ops.allocateMediaId(conn.paneId, candidate) : 0;
        if (imageId == 0) {
            sendError(conn, 0, frame.header.seq, Media::ErrorCode::Enoent, "pane is no longer available");
            return;
        }
        const std::uint32_t streamId = conn.nextStreamId++;
        auto source = std::make_shared<LiveVideoSource>(QPointer<MediaServer>(this), conn.id, streamId);
        AfterglowVt::ImageFrame img;
        img.width = open->widthPx;
        img.height = open->heightPx;
        img.liveSource = source;
        const bool installed = m_ops.installMediaImage
            && m_ops.installMediaImage(conn.paneId, imageId, std::move(img),
                                       AfterglowVt::GraphicsStore::DefaultMediaGraceMs);
        if (!installed) {
            source->invalidate();
            sendError(conn, 0, frame.header.seq, Media::ErrorCode::Enospc, "cannot install live video image");
            return;
        }
        UploadStream stream;
        stream.streamId = streamId;
        stream.imageId = imageId;
        stream.kind = Media::MediaKind::Video;
        stream.codec = open->codec;
        stream.flags = open->flags;
        stream.widthPx = open->widthPx;
        stream.heightPx = open->heightPx;
        stream.expectedRgbaBytes = std::size_t(frameBytes);
        stream.liveSource = std::move(source);
        conn.streams.insert(streamId, std::move(stream));
        ++m_activeUploadsTotal;

        const quint64 connId = conn.id;
        const quint32 paneId = conn.paneId;
        Media::OpenOk ok{streamId, imageId, 0};
        sendFrame(conn, Media::MessageType::OpenOk, streamId, frame.header.seq, Media::encodeOpenOk(ok));
        if (const auto cit = m_connections.find(connId); cit != m_connections.end()) {
            const auto pit = m_panes.constFind(paneId);
            if (pit != m_panes.cend() && !pit->visible) {
                const auto ctrl = Media::encodeControl(Media::ControlMessage{
                    Media::ControlKind::Visibility, std::uint32_t(Media::VisibilityState::Hidden)});
                sendFrame(*cit->second, Media::MessageType::Control, streamId, 0, ctrl);
            }
        }
        return;
    }
    std::size_t expectedRgba = 0;
    const std::size_t paneQuota =
        m_ops.graphicsQuotaBytes ? m_ops.graphicsQuotaBytes(conn.paneId) : AfterglowVt::GraphicsStore::DefaultQuota;
    if (open->codec == Media::Codec::Rgba8) {
        if (open->widthPx == 0 || open->heightPx == 0) {
            sendError(conn, 0, frame.header.seq, Media::ErrorCode::Einval, "RGBA8 requires non-zero dimensions");
            return;
        }
        std::uint64_t end = 0;
        const std::uint64_t stride = std::uint64_t(open->widthPx) * 4u;
        if (!Media::checkedBufferBounds(paneQuota, 0, stride, open->heightPx, &end)) {
            sendError(conn, 0, frame.header.seq, Media::ErrorCode::Enospc, "RGBA8 image exceeds pane graphics quota");
            return;
        }
        expectedRgba = std::size_t(end);
    }

    if (m_activeUploadsTotal >= MaxUploadsTotal || activeUploadsForPane(conn.paneId) >= MaxUploadsPerPane
        || (conn.isRemote && activeUploadsForRemoteSession(conn.remoteSessionId) >= MaxUploadsPerSshSession)) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Enospc, "active upload quota exceeded");
        return;
    }

    std::uint32_t candidate = 0;
    (void)AfterglowProto::randomBytes(&candidate, sizeof(candidate));
    if (candidate == 0) {
        candidate = 1;
    }
    const std::uint32_t imageId = m_ops.allocateMediaId ? m_ops.allocateMediaId(conn.paneId, candidate) : 0;
    if (imageId == 0) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Enoent, "pane is no longer available");
        return;
    }

    const std::uint32_t streamId = conn.nextStreamId++;
    const std::uint32_t credit = conn.isRemote ? std::uint32_t(Media::DefaultSshCreditWindowBytes)
                                               : std::uint32_t(Media::DefaultLocalMaxInlineBytes);

    UploadStream stream;
    stream.streamId = streamId;
    stream.imageId = imageId;
    stream.codec = open->codec;
    stream.flags = open->flags;
    stream.widthPx = open->widthPx;
    stream.heightPx = open->heightPx;
    stream.expectedRgbaBytes = expectedRgba;
    stream.remainingCredit = credit;
    conn.streams.insert(streamId, std::move(stream));
    ++m_activeUploadsTotal;

    Media::OpenOk ok;
    ok.streamId = streamId;
    ok.imageId = imageId;
    ok.byteCredit = credit;
    sendFrame(conn, Media::MessageType::OpenOk, streamId, frame.header.seq, Media::encodeOpenOk(ok));
}

void MediaServer::handleData(ClientConnection& conn, const Media::Frame& frame, std::vector<int>& fds)
{
    if (!conn.authenticated) {
        closeAllFds(fds);
        sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Eperm, "not authenticated", true);
        return;
    }
    auto it = conn.streams.find(frame.header.streamId);
    if (it == conn.streams.end() || it->finished || it->decoding) {
        closeAllFds(fds);
        sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Enoent, "unknown or closed stream");
        return;
    }
    if (it->kind == Media::MediaKind::Video) {
        closeAllFds(fds);
        sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Eproto,
                  "use MEDIA_FRAME for video streams");
        return;
    }

    const bool hasFds = (frame.header.flags & Media::FrameFlag::HasFds) != 0;
    if (hasFds) {
        if (!it->accumulated.empty()) {
            closeAllFds(fds);
            sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Eproto,
                      "cannot mix inline data and memfd on the same stream");
            return;
        }
        if (conn.isRemote) {
            closeAllFds(fds);
            sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Eproto,
                      "file descriptors are not permitted on remote sockets");
            return;
        }
        if (fds.size() != 1) {
            closeAllFds(fds);
            sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Eproto,
                      "MEDIA_DATA with HAS_FDS requires exactly one file descriptor");
            return;
        }
        auto paneIt = m_panes.find(conn.paneId);
        if (paneIt == m_panes.end()) {
            closeAllFds(fds);
            sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Enoent, "pane closed");
            return;
        }
        if (paneIt->activeFds >= MaxFdsPerPane || m_activeFdsTotal >= MaxFdsTotal) {
            closeAllFds(fds);
            sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Enospc,
                      "imported file descriptor quota exceeded");
            return;
        }
        ++paneIt->activeFds;
        ++m_activeFdsTotal;
        const int fd = fds[0];
        fds.clear();
        const quint32 fdPaneId = conn.paneId;
        auto fdGuard = qScopeGuard([this, fd, fdPaneId] {
            ::close(fd);
            if (auto pit = m_panes.find(fdPaneId); pit != m_panes.end() && pit->activeFds > 0) {
                --pit->activeFds;
            }
            if (m_activeFdsTotal > 0) {
                --m_activeFdsTotal;
            }
        });

        std::uint64_t fileSize = 0;
        if (!Media::verifyImmutableSealedMemfd(fd, &fileSize)) {
            sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Eperm,
                      "memfd must be sealed immutable (SHRINK|GROW|WRITE|SEAL)");
            return;
        }
        const auto slice = Media::decodeMemfdSlice(frame.payload.data(), frame.payload.size());
        if (!slice || slice->length == 0) {
            sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Einval,
                      "invalid memfd slice descriptor");
            return;
        }
        const std::size_t maxLen = it->codec == Media::Codec::Rgba8 ? it->expectedRgbaBytes : MaxCompressedUploadBytes;
        if (slice->length > maxLen || !Media::checkedBufferBounds(fileSize, slice->offset, slice->length, 1)) {
            sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Efbig,
                      "memfd slice out of bounds or exceeds size limit");
            return;
        }
        if (it->codec == Media::Codec::Rgba8 && slice->length != it->expectedRgbaBytes) {
            sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Einval,
                      "RGBA8 memfd slice length does not match width * height * 4");
            return;
        }

        const long pageSizeRaw = ::sysconf(_SC_PAGESIZE);
        const std::uint64_t pageSize = pageSizeRaw > 0 ? std::uint64_t(pageSizeRaw) : 4096u;
        const std::uint64_t pageOff = (slice->offset / pageSize) * pageSize;
        const std::uint64_t delta = slice->offset - pageOff;
        const std::uint64_t mapLen = delta + slice->length;
        if (mapLen > std::numeric_limits<std::size_t>::max()
            || pageOff > std::uint64_t(std::numeric_limits<off_t>::max())) {
            sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Efbig,
                      "memfd mapping size overflow");
            return;
        }
        void* mapped = ::mmap(nullptr, std::size_t(mapLen), PROT_READ, MAP_PRIVATE, fd, off_t(pageOff));
        if (mapped == MAP_FAILED) {
            sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Einval,
                      "failed to map sealed memfd");
            return;
        }
        std::vector<std::uint8_t> bytes;
        {
            auto mapGuard = qScopeGuard([mapped, mapLen] {
                ::munmap(mapped, std::size_t(mapLen));
            });
            bytes.resize(std::size_t(slice->length));
            std::memcpy(bytes.data(), static_cast<const std::uint8_t*>(mapped) + delta, std::size_t(slice->length));
        }
        // Release fd and mapping before commitUpload (which may send frames or close connection).
        fdGuard.dismiss();
        ::close(fd);
        if (auto pit = m_panes.find(fdPaneId); pit != m_panes.end() && pit->activeFds > 0) {
            --pit->activeFds;
        }
        if (m_activeFdsTotal > 0) {
            --m_activeFdsTotal;
        }

        commitUpload(conn, frame.header.streamId, frame.header.seq, std::move(bytes), true);
        return;
    }

    // Inline data chunk.
    const std::size_t chunkLen = frame.payload.size();
    if (chunkLen > it->remainingCredit) {
        sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Eproto,
                  "inline MEDIA_DATA exceeds granted byte credit");
        return;
    }
    it->remainingCredit -= std::uint32_t(chunkLen);

    const std::size_t maxTotal = it->codec == Media::Codec::Rgba8 ? it->expectedRgbaBytes : MaxCompressedUploadBytes;
    if (chunkLen > maxTotal || it->accumulated.size() > maxTotal - chunkLen) {
        releaseStream(conn, frame.header.streamId);
        sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Efbig,
                  "inline upload exceeds maximum size");
        return;
    }

    if (chunkLen > 0) {
        it->accumulated.insert(it->accumulated.end(), frame.payload.begin(), frame.payload.end());
    }

    if (it->codec == Media::Codec::Rgba8) {
        if (it->accumulated.size() < it->expectedRgbaBytes) {
            const std::uint32_t replenish = std::uint32_t(chunkLen);
            it->remainingCredit += replenish;
            sendFrame(conn, Media::MessageType::Ack, frame.header.streamId, frame.header.seq,
                      Media::encodeAck(Media::Ack{replenish, false, std::nullopt}));
            return;
        }
        std::vector<std::uint8_t> bytes = std::move(it->accumulated);
        it->accumulated.clear();
        commitUpload(conn, frame.header.streamId, frame.header.seq, std::move(bytes), false);
        return;
    }

    // Compressed inline stream: non-empty chunks replenish credit; 0-byte chunk signals EOF and triggers decode.
    if (chunkLen > 0) {
        const std::uint32_t replenish = std::uint32_t(chunkLen);
        it->remainingCredit += replenish;
        sendFrame(conn, Media::MessageType::Ack, frame.header.streamId, frame.header.seq,
                  Media::encodeAck(Media::Ack{replenish, false, std::nullopt}));
        return;
    }

    if (it->accumulated.empty()) {
        releaseStream(conn, frame.header.streamId);
        sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Einval, "empty compressed payload");
        return;
    }
    std::vector<std::uint8_t> bytes = std::move(it->accumulated);
    it->accumulated.clear();
    commitUpload(conn, frame.header.streamId, frame.header.seq, std::move(bytes), false);
}

void MediaServer::commitUpload(ClientConnection& conn, std::uint32_t streamId, std::uint32_t seq,
                               std::vector<std::uint8_t> bytes, bool fromMemfd)
{
    (void)fromMemfd;
    auto it = conn.streams.find(streamId);
    if (it == conn.streams.end()) {
        return;
    }
    if (it->codec == Media::Codec::Rgba8) {
        AfterglowVt::ImageFrame img;
        img.width = it->widthPx;
        img.height = it->heightPx;
        img.rgba = std::move(bytes);
        const bool installed = m_ops.installMediaImage
            && m_ops.installMediaImage(conn.paneId, it->imageId, std::move(img),
                                       AfterglowVt::GraphicsStore::DefaultMediaGraceMs);
        releaseStream(conn, streamId);
        if (!installed) {
            sendError(conn, streamId, seq, Media::ErrorCode::Enospc, "pane graphics quota exceeded");
            return;
        }
        sendFrame(conn, Media::MessageType::Ack, streamId, seq, Media::encodeAck(Media::Ack{0, true, std::nullopt}));
        return;
    }

    // Compressed PNG/JPEG/WebP: verify magic matches declared codec before dispatching to sandboxed decoder.
    const bool codecMatches =
        (it->codec == Media::Codec::Png && bytes.size() >= 8 && std::memcmp(bytes.data(), "\x89PNG\r\n\x1a\n", 8) == 0)
        || (it->codec == Media::Codec::Jpeg && bytes.size() >= 3 && bytes[0] == 0xFFu && bytes[1] == 0xD8u
            && bytes[2] == 0xFFu)
        || (it->codec == Media::Codec::Webp && bytes.size() >= 12 && std::memcmp(bytes.data(), "RIFF", 4) == 0
            && std::memcmp(bytes.data() + 8, "WEBP", 4) == 0);
    if (!codecMatches) {
        releaseStream(conn, streamId);
        sendError(conn, streamId, seq, Media::ErrorCode::Edecode, "payload does not match declared codec");
        return;
    }

    // Decode off the GUI thread through sandboxed aglow-mux --decode-images.
    // Quota stays held by m_inflightDecodes until the worker completes on the GUI thread,
    // even if the stream or connection closes mid-decode.
    auto job = std::make_shared<DecodeJob>();
    job->id = m_nextDecodeJobId++;
    job->paneId = conn.paneId;
    job->remoteSessionId = conn.remoteSessionId;
    m_inflightDecodes.insert(job->id, job);

    it->decoding = true;
    it->decodeJob = job;
    const quint64 jobId = job->id;
    const quint64 connId = conn.id;
    const std::uint32_t imageId = it->imageId;
    const quint32 paneId = conn.paneId;
    const DecodeFn decoder = m_decode;
    QPointer<MediaServer> self(this);

    m_decodePool->start(
        [self, job, jobId, connId, streamId, seq, imageId, paneId, decoder, payload = std::move(bytes)]() mutable {
            std::uint32_t w = 0;
            std::uint32_t h = 0;
            std::vector<std::uint8_t> rgba;
            std::string errText;
            bool ok = false;
            if (job->cancelled.load(std::memory_order_acquire)) {
                errText = "upload cancelled";
            } else if (decoder) {
                const std::string_view view(reinterpret_cast<const char*>(payload.data()), payload.size());
                const int cancelFd = job->cancelFd.valid() ? job->cancelFd.get() : -1;
                ok = decoder(view, w, h, rgba, cancelFd);
                if (!ok) {
                    errText = "image decoder rejected payload";
                } else if (w == 0 || h == 0 || w > MaxMediaDimPx || h > MaxMediaDimPx) {
                    ok = false;
                    errText = "decoded image dimensions out of range";
                } else {
                    std::uint64_t expected = 0;
                    if (!Media::checkedBufferBounds(rgba.size(), 0, std::uint64_t(w) * 4u, h, &expected)
                        || expected != rgba.size()) {
                        ok = false;
                        errText = "decoded RGBA buffer size mismatch";
                    }
                }
            } else {
                errText = "no image decoder available";
            }
            payload.clear();
            payload.shrink_to_fit();
            QMetaObject::invokeMethod(
                self,
                [self, jobId, connId, streamId, seq, imageId, paneId, ok, w, h, rgba = std::move(rgba),
                 errText = std::move(errText)]() mutable {
                    if (self) {
                        self->finishDecodedUpload(jobId, connId, streamId, seq, imageId, paneId, ok, w, h,
                                                  std::move(rgba), errText);
                    }
                },
                Qt::QueuedConnection);
        });
}

void MediaServer::finishDecodedUpload(quint64 jobId, quint64 connId, std::uint32_t streamId, std::uint32_t seq,
                                      std::uint32_t imageId, quint32 paneId, bool ok, std::uint32_t width,
                                      std::uint32_t height, std::vector<std::uint8_t> rgba,
                                      const std::string& errorText)
{
    const bool releasedJob = m_inflightDecodes.remove(jobId) > 0;
    if (releasedJob && m_activeUploadsTotal > 0) {
        --m_activeUploadsTotal;
    }

    const auto cit = m_connections.find(connId);
    if (cit == m_connections.end()) {
        return;
    }
    ClientConnection& conn = *cit->second;
    const auto sit = conn.streams.find(streamId);
    if (sit == conn.streams.end() || sit->finished) {
        return;
    }
    sit->finished = true;
    sit->decoding = false;
    sit->decodeJob.reset();
    conn.streams.erase(sit);

    if (!ok) {
        sendError(conn, streamId, seq, Media::ErrorCode::Edecode, errorText);
        return;
    }

    AfterglowVt::ImageFrame img;
    img.width = width;
    img.height = height;
    img.rgba = std::move(rgba);
    const bool installed = m_ops.installMediaImage
        && m_ops.installMediaImage(paneId, imageId, std::move(img), AfterglowVt::GraphicsStore::DefaultMediaGraceMs);
    if (!installed) {
        sendError(conn, streamId, seq, Media::ErrorCode::Enospc, "pane graphics quota exceeded");
        return;
    }
    sendFrame(conn, Media::MessageType::Ack, streamId, seq, Media::encodeAck(Media::Ack{0, true, std::nullopt}));
}

void MediaServer::handlePoolCreate(ClientConnection& conn, const Media::Frame& frame, std::vector<int>& fds)
{
    if (!conn.authenticated) {
        closeAllFds(fds);
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Eperm, "MEDIA_HELLO required before MEDIA_POOL_CREATE",
                  true);
        return;
    }
    if (conn.isRemote) {
        closeAllFds(fds);
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Eproto,
                  "memfd pools are not permitted on remote sockets");
        return;
    }
    if ((frame.header.flags & Media::FrameFlag::HasFds) == 0 || fds.size() != 1) {
        closeAllFds(fds);
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Eproto,
                  "MEDIA_POOL_CREATE requires HAS_FDS and exactly one file descriptor");
        return;
    }
    const int fd = fds[0];
    fds.clear();
    auto closeFd = qScopeGuard([fd] {
        ::close(fd);
    });

    const auto pc = Media::decodePoolCreate(frame.payload.data(), frame.payload.size());
    if (!pc) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Einval, "invalid MEDIA_POOL_CREATE payload");
        return;
    }
    if (conn.pools.contains(pc->poolId)) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Einval, "pool ID already exists");
        return;
    }
    auto paneIt = m_panes.find(conn.paneId);
    if (paneIt == m_panes.end()) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Enoent, "pane closed");
        return;
    }
    if (conn.pools.size() >= MaxPoolsPerConnection || paneIt->activePools >= MaxPoolsPerPane
        || m_activePoolsTotal >= MaxPoolsTotal) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Enospc, "shared memory pool count quota exceeded");
        return;
    }

    std::uint64_t fileSize = 0;
    if (!Media::verifyReusablePoolMemfd(fd, &fileSize)) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Eperm,
                  "pool memfd must be sealed with F_SEAL_SHRINK | F_SEAL_SEAL");
        return;
    }
    if (pc->sizeBytes > fileSize || pc->sizeBytes > std::numeric_limits<std::size_t>::max()) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Efbig, "pool size exceeds memfd size");
        return;
    }
    const std::size_t mapSize = std::size_t(pc->sizeBytes);
    if (mapSize > MaxPoolBytesPerPane - paneIt->poolBytes || mapSize > MaxPoolBytesTotal - m_activePoolBytesTotal) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Enospc, "shared memory pool byte quota exceeded");
        return;
    }

    void* mapped = ::mmap(nullptr, mapSize, PROT_READ, MAP_SHARED, fd, 0);
    if (mapped == MAP_FAILED) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Einval, "failed to map pool memfd");
        return;
    }
    auto pool = std::make_shared<MappedPool>();
    pool->addr = mapped;
    pool->sizeBytes = mapSize;
    conn.pools.insert(pc->poolId, std::move(pool));
    ++paneIt->activePools;
    ++m_activePoolsTotal;
    paneIt->poolBytes += mapSize;
    m_activePoolBytesTotal += mapSize;

    sendFrame(conn, Media::MessageType::Ack, 0, frame.header.seq, Media::encodeAck(Media::Ack{0, true, std::nullopt}));
}

void MediaServer::handlePoolDestroy(ClientConnection& conn, const Media::Frame& frame)
{
    if (!conn.authenticated) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Eperm, "not authenticated", true);
        return;
    }
    if (conn.isRemote) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Eproto,
                  "memfd pools are not permitted on remote sockets");
        return;
    }
    const auto pd = Media::decodePoolDestroy(frame.payload.data(), frame.payload.size());
    if (!pd) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Einval, "invalid MEDIA_POOL_DESTROY payload");
        return;
    }
    const auto pit = conn.pools.constFind(pd->poolId);
    if (pit == conn.pools.cend()) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Enoent, "unknown pool ID");
        return;
    }
    if (pit.value() && pit.value().use_count() > 1) {
        sendError(conn, 0, frame.header.seq, Media::ErrorCode::Ebusy, "pool still referenced by active frames");
        return;
    }
    releasePool(conn, pd->poolId);
    sendFrame(conn, Media::MessageType::Ack, 0, frame.header.seq, Media::encodeAck(Media::Ack{0, true, std::nullopt}));
}

void MediaServer::handleVideoFrame(ClientConnection& conn, const Media::Frame& frame)
{
    if (!conn.authenticated) {
        sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Eperm, "not authenticated", true);
        return;
    }
    if (conn.isRemote) {
        sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Eproto,
                  "MEDIA_FRAME is not permitted on remote sockets");
        return;
    }
    auto sit = conn.streams.find(frame.header.streamId);
    if (sit == conn.streams.end() || sit->finished || sit->kind != Media::MediaKind::Video || !sit->liveSource) {
        sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Enoent,
                  "unknown or non-video stream");
        return;
    }
    const auto vf = Media::decodeVideoFrame(frame.payload.data(), frame.payload.size());
    if (!vf) {
        sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Einval,
                  "invalid MEDIA_FRAME payload");
        return;
    }
    const auto pit = conn.pools.constFind(vf->poolId);
    if (pit == conn.pools.cend() || !pit.value()) {
        sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Enoent, "unknown pool ID");
        return;
    }
    const std::shared_ptr<MappedPool>& pool = pit.value();
    const std::uint64_t rowBytes = std::uint64_t(sit->widthPx) * 4u;
    if (vf->stride < rowBytes || vf->stride > std::uint32_t(std::numeric_limits<int>::max())) {
        sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Einval,
                  "video frame stride is out of range");
        return;
    }
    std::uint64_t requiredEnd = 0;
    if (!Media::checkedBufferBounds(pool->sizeBytes, vf->offset, vf->stride, sit->heightPx, &requiredEnd)) {
        sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Efbig,
                  "video frame exceeds pool bounds");
        return;
    }
    const std::uint64_t requiredBytes = requiredEnd - vf->offset;
    if (vf->size < requiredBytes || !Media::checkedBufferBounds(pool->sizeBytes, vf->offset, vf->size, 1)) {
        sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Efbig,
                  "video frame size is invalid or exceeds pool bounds");
        return;
    }

    const std::uint64_t droppedFrameId =
        sit->liveSource->publish(pool, vf->offset, sit->widthPx, sit->heightPx, vf->stride, vf->frameId);
    const quint32 paneId = conn.paneId;
    const quint64 connId = conn.id;
    const std::uint32_t streamId = frame.header.streamId;
    if (droppedFrameId != 0) {
        sendFrame(conn, Media::MessageType::Ack, streamId, 0, Media::encodeAck(Media::Ack{0, false, droppedFrameId}));
        if (!m_connections.contains(connId)) {
            return;
        }
    }
    if (m_ops.notifyMediaFrameReady) {
        m_ops.notifyMediaFrameReady(paneId);
    }
}

void MediaServer::releaseVideoFrame(quint64 connId, std::uint32_t streamId, std::uint64_t frameId)
{
    if (frameId == 0) {
        return;
    }
    const auto cit = m_connections.find(connId);
    if (cit == m_connections.end()) {
        return;
    }
    ClientConnection& conn = *cit->second;
    const auto sit = conn.streams.constFind(streamId);
    if (sit == conn.streams.cend() || sit->finished || sit->kind != Media::MediaKind::Video) {
        return;
    }
    sendFrame(conn, Media::MessageType::Ack, streamId, 0, Media::encodeAck(Media::Ack{0, false, frameId}));
}

bool MediaServer::releasePool(ClientConnection& conn, std::uint32_t poolId)
{
    const auto it = conn.pools.find(poolId);
    if (it == conn.pools.end()) {
        return false;
    }
    const std::size_t sizeBytes = it.value() ? it.value()->sizeBytes : 0;
    conn.pools.erase(it);
    if (auto pit = m_panes.find(conn.paneId); pit != m_panes.end()) {
        if (pit->activePools > 0) {
            --pit->activePools;
        }
        pit->poolBytes = pit->poolBytes >= sizeBytes ? (pit->poolBytes - sizeBytes) : 0;
    }
    if (m_activePoolsTotal > 0) {
        --m_activePoolsTotal;
    }
    m_activePoolBytesTotal = m_activePoolBytesTotal >= sizeBytes ? (m_activePoolBytesTotal - sizeBytes) : 0;
    return true;
}

void MediaServer::handleClose(ClientConnection& conn, const Media::Frame& frame)
{
    const auto closeMsg = Media::decodeClose(frame.payload.data(), frame.payload.size());
    if (!closeMsg) {
        sendError(conn, frame.header.streamId, frame.header.seq, Media::ErrorCode::Einval, "invalid MEDIA_CLOSE");
        return;
    }
    if (frame.header.streamId == 0) {
        markCloseAfterWrite(conn);
        if (conn.writeBuf.empty()) {
            closeConnection(conn.id);
        }
        return;
    }
    releaseStream(conn, frame.header.streamId);
}

void MediaServer::releaseStream(ClientConnection& conn, std::uint32_t streamId)
{
    auto it = conn.streams.find(streamId);
    if (it == conn.streams.end()) {
        return;
    }
    const bool isVideo = it->kind == Media::MediaKind::Video;
    const std::uint32_t imageId = it->imageId;
    if (it->liveSource) {
        it->liveSource->invalidate();
        it->liveSource.reset();
    }
    if (!it->finished) {
        it->finished = true;
        if (it->decoding && it->decodeJob) {
            // Keep upload quota held until the worker completes on the GUI thread.
            it->decodeJob->cancel();
            it->decodeJob.reset();
        } else if (m_activeUploadsTotal > 0) {
            --m_activeUploadsTotal;
        }
    }
    conn.streams.erase(it);
    if (isVideo && imageId != 0 && m_ops.removeMediaImage) {
        m_ops.removeMediaImage(conn.paneId, imageId);
    }
}

void MediaServer::markCloseAfterWrite(ClientConnection& conn)
{
    conn.closeAfterWrite = true;
    if (conn.readNotifier) {
        conn.readNotifier->setEnabled(false);
    }
}

void MediaServer::sendFrame(ClientConnection& conn, Media::MessageType type, std::uint32_t streamId, std::uint32_t seq,
                            const std::vector<std::uint8_t>& payload)
{
    const auto encoded = Media::encodeFrame(type, Media::FrameFlag::None, streamId, seq, payload);
    if (conn.writeBuf.size() - conn.writeOffset + encoded.size() > MaxWriteBufferBytes) {
        markCloseAfterWrite(conn);
        return;
    }
    conn.writeBuf.insert(conn.writeBuf.end(), encoded.begin(), encoded.end());
    conn.writeNotifier->setEnabled(true);
    onClientWritable(conn.id);
}

void MediaServer::sendError(ClientConnection& conn, std::uint32_t streamId, std::uint32_t refSeq, Media::ErrorCode code,
                            const std::string& message, bool closeAfter)
{
    if (closeAfter) {
        markCloseAfterWrite(conn);
    }
    const auto payload = Media::encodeError(Media::ErrorMessage{refSeq, code, message});
    sendFrame(conn, Media::MessageType::Error, streamId, refSeq, payload);
}

void MediaServer::closeConnection(quint64 connId)
{
    const auto it = m_connections.find(connId);
    if (it == m_connections.end()) {
        return;
    }
    ClientConnection& conn = *it->second;
    const quint32 paneId = conn.paneId;
    std::vector<std::uint32_t> videoImageIds;
    for (auto& s : conn.streams) {
        if (s.kind == Media::MediaKind::Video && s.imageId != 0) {
            videoImageIds.push_back(s.imageId);
        }
        if (s.liveSource) {
            s.liveSource->invalidate();
            s.liveSource.reset();
        }
        if (!s.finished) {
            if (s.decoding && s.decodeJob) {
                s.decodeJob->cancel();
                s.decodeJob.reset();
            } else if (m_activeUploadsTotal > 0) {
                --m_activeUploadsTotal;
            }
        }
    }
    const QList<std::uint32_t> poolIds = conn.pools.keys();
    for (std::uint32_t pid : poolIds) {
        releasePool(conn, pid);
    }
    m_connections.erase(it);
    if (m_ops.removeMediaImage) {
        for (std::uint32_t imageId : videoImageIds) {
            m_ops.removeMediaImage(paneId, imageId);
        }
    }
}

// ── MediaSocketApi ───────────────────────────────────────────────────────────

MediaSocketApi::MediaSocketApi(MediaServer& server, SettingsStore& settings, PhosphorIpc::IpcRouter& router,
                               QObject* parent)
    : PhosphorIpc::IpcTarget(parent)
    , m_server(server)
    , m_settings(settings)
    , m_router(router)
{
    connect(&m_settings, &SettingsStore::changed, this, &MediaSocketApi::syncRegistration);
    m_router.setFunctionInfo(QLatin1String(Target), SocketTables::mediaFunctions());
    syncRegistration();
}

MediaSocketApi::~MediaSocketApi()
{
    if (m_registered) {
        m_router.unregisterTarget(QLatin1String(Target));
        m_registered = false;
    }
}

void MediaSocketApi::syncRegistration()
{
    const bool want = m_settings.settings().media.enabled;
    if (want && !m_registered) {
        m_registered = m_router.registerTarget(QLatin1String(Target), this);
    } else if (!want && m_registered) {
        m_router.unregisterTarget(QLatin1String(Target));
        m_registered = false;
    }
}

bool MediaSocketApi::failed(const QString& error)
{
    if (error.isEmpty()) {
        return false;
    }
    sendErrorReply(error);
    return true;
}

bool MediaSocketApi::sshForwardEnabled()
{
    return m_server.sshForwardEnabled();
}

bool MediaSocketApi::sshForwardEnabledForPane(double pane, bool overlay)
{
    if (overlay || !Control::isWhole(pane) || pane < 0 || pane > double(std::numeric_limits<quint32>::max())) {
        return false;
    }
    const quint32 paneId = quint32(pane);
    if (!m_server.runsIn(paneId, connectionPid(), false)) {
        return false;
    }
    return m_server.paneSshForwardEnabled(paneId);
}

QVariantMap MediaSocketApi::openRemoteMediaSocket(double pane, double pid, const QString& host,
                                                  const QString& directory, const QStringList& ssh,
                                                  const QString& destination, bool overlay)
{
    if (!Control::isWhole(pane) || pane < 0 || pane > double(std::numeric_limits<quint32>::max())) {
        failed(QStringLiteral("a pane ID is a whole number from 0 to %1").arg(std::numeric_limits<quint32>::max()));
        return {};
    }
    if (!Control::isWhole(pid)) {
        failed(QStringLiteral("the process ID is a whole number"));
        return {};
    }
    const quint32 paneId = quint32(pane);
    const qint64 targetPid = qint64(std::clamp(pid, -1.0, 1e12));
    if (!m_server.runsIn(paneId, connectionPid(), overlay) || !m_server.runsIn(paneId, targetPid, overlay)) {
        failed(QStringLiteral("only `afterglow ssh` in pane %1 opens a remote media socket for it").arg(paneId));
        return {};
    }
    MediaServer::RemoteOpened opened;
    if (failed(m_server.openRemoteSession(
            {paneId, targetPid, connectionPid(), host, directory, ssh, destination, overlay}, opened))) {
        return {};
    }
    QVariantMap result{{QStringLiteral("token"), opened.sessionId}};
    if (!opened.error.isEmpty()) {
        result.insert(QStringLiteral("error"), opened.error);
        return result;
    }
    result.insert(QStringLiteral("socket"), opened.socket);
    result.insert(QStringLiteral("path"), opened.path);
    return result;
}

void MediaSocketApi::remoteMediaSocketForwarded(const QString& token)
{
    failed(m_server.remoteForwarded(token, connectionPid()));
}

void MediaSocketApi::remoteMediaSocketFailed(const QString& token, const QString& reason)
{
    failed(m_server.remoteFailed(token, reason, connectionPid()));
}

} // namespace Afterglow
