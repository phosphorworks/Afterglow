// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <AfterglowProto/Fd.h>
#include <AfterglowProto/Media.h>
#include <AfterglowVt/Graphics.h>

#include <PhosphorIpc/IpcTarget.h>

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

class QThreadPool;

namespace PhosphorIpc {
class IpcRouter;
}

namespace Afterglow {

class Control;
class Pane;
class SettingsStore;
struct Settings;

/// Sideband media transport server (`afterglow.media.v1`) for local panes and
/// `afterglow ssh` forwarded media sockets.
///
/// Local panes connect over one per-instance Unix socket (`0600`, peer UID
/// checked) and authenticate with their random 128-bit capability token
/// (`AFTERGLOW_MEDIA_TOKEN` / `OSC 24569 ; q=media`). Remote SSH sessions get
/// dedicated per-session sockets gated solely by `Media.enabled` and
/// `Media.sshForward` (independent of `Terminal.sshRemoteCommands`,
/// `Control.enabled`, and `Scripts.enabled`), with `HAS_FDS` rejected as
/// `EPROTO` and inline byte credit capped at 512 KiB.
class MediaServer : public QObject
{
    Q_OBJECT

public:
    /// Strict per-pane, per-SSH-session, and process-wide quotas.
    static constexpr int MaxUploadsPerPane = 8;
    static constexpr int MaxFdsPerPane = 8;
    static constexpr int MaxConnectionsPerSshSession = 8;
    static constexpr int MaxUploadsPerSshSession = 16;
    static constexpr int MaxUploadsTotal = 128;
    static constexpr int MaxFdsTotal = 256;
    static constexpr int MaxRemoteSessionsPerPane = 8;
    static constexpr int MaxRemoteSessionsTotal = 32;
    static constexpr int MaxLocalConnections = 128;
    static constexpr int MaxPoolsPerConnection = 4;
    static constexpr int MaxPoolsPerPane = 8;
    static constexpr int MaxPoolsTotal = 64;
    static constexpr std::size_t MaxPoolBytesPerPane = 256u * 1024u * 1024u;
    static constexpr std::size_t MaxPoolBytesTotal = 1024u * 1024u * 1024u;
    static constexpr std::size_t MaxCompressedUploadBytes = 64u * 1024u * 1024u;

    /// Callback hooks decoupling MediaServer from Control/Pane in unit tests.
    struct PaneOps
    {
        std::function<std::uint32_t(quint32 paneId, std::uint32_t candidate)> allocateMediaId;
        std::function<bool(quint32 paneId, std::uint32_t imageId, AfterglowVt::ImageFrame frame, std::uint64_t graceMs)>
            installMediaImage;
        std::function<bool(quint32 paneId, std::uint32_t imageId)> removeMediaImage;
        std::function<void(quint32 paneId)> notifyMediaFrameReady;
        std::function<std::pair<std::uint16_t, std::uint16_t>(quint32 paneId)> cellSizePx;
        std::function<std::size_t(quint32 paneId)> graphicsQuotaBytes;
        std::function<bool(quint32 paneId, const AfterglowProto::Media::DiscoveryAnswer& answer, bool remote)>
            setMediaAnswer;
        std::function<bool(quint32 paneId)> paneSshForwardEnabled;
        std::function<bool(quint32 paneId, qint64 pid, bool overlay)> runsIn;
    };

    /// Decodes a compressed PNG/JPEG/WebP payload into RGBA8 off the GUI thread.
    /// Defaults to Afterglow::ProgramImages::decoder() (`aglow-mux --decode-images`).
    using DecodeFn = std::function<bool(std::string_view bytes, std::uint32_t& width, std::uint32_t& height,
                                        std::vector<std::uint8_t>& rgba, int cancelFd)>;

    /// Request parameters for opening a per-SSH-session forwarded media socket.
    struct RemoteRequest
    {
        quint32 pane = 0;
        qint64 pid = 0;
        qint64 openerPid = -1;
        QString host;
        QString directory;
        QStringList ssh;
        QString destination;
        bool overlay = false;
    };

    /// Result of openRemoteSession().
    struct RemoteOpened
    {
        QString sessionId; ///< identifies the SSH session in forwarded()/failed()
        QString socket; ///< local Unix socket path (empty if error set)
        QString path; ///< remote socket path on SSH host
        QString error; ///< "length" when remote path exceeds 103 bytes
    };

    /// Production constructor wired to Control and SettingsStore.
    MediaServer(Control& control, SettingsStore& settings, QObject* parent = nullptr);

    /// Unit-test constructor with explicit runtime directory and pane ops.
    MediaServer(SettingsStore& settings, PaneOps ops, QString runtimeDir, QObject* parent = nullptr);

    ~MediaServer() override;

    /// Local media socket path of the running instance, empty when Media.enabled is off.
    static QString processPath();

    /// Local media socket path of this server instance, empty when stopped.
    QString localSocketPath() const
    {
        return m_localSocketPath;
    }

    /// Registers a pane and its 128-bit capability token with the server.
    void registerPane(quint32 paneId, const AfterglowProto::Media::Token& token);
    /// Unregisters a pane, cancels active uploads, and closes its SSH sessions.
    void unregisterPane(quint32 paneId);
    /// Updates pane visibility and sends MEDIA_CONTROL(VISIBILITY) to active video streams.
    void setPaneVisible(quint32 paneId, bool visible);

    /// True when Media.enabled is on and at least one live config/profile allows Media.sshForward.
    bool sshForwardEnabled() const;
    /// True when Media.enabled is on and @p pane's effective profile allows Media.sshForward.
    bool paneSshForwardEnabled(quint32 paneId) const;

    /// Opens a per-SSH-session media socket for @p request. Returns error text, or empty on success.
    QString openRemoteSession(const RemoteRequest& request, RemoteOpened& out);
    /// Confirms `ssh -O forward` succeeded for @p sessionId and updates the pane's OSC 24569 answer.
    QString remoteForwarded(const QString& sessionId, qint64 callerPid = -1);
    /// Reports forward failure for @p sessionId and sets the pane's OSC 24569 answer to merror=forward.
    QString remoteFailed(const QString& sessionId, const QString& reason, qint64 callerPid = -1);

    /// Installs a custom compressed-image decoder (for unit tests).
    void setDecoder(DecodeFn decoder);
    /// Replaces the ssh executable used to cancel forwards (for unit tests).
    void setSshProgram(const QString& program)
    {
        m_sshProgram = program;
    }
    /// Checks whether @p pid runs in @p pane (for MediaSocketApi).
    bool runsIn(quint32 pane, qint64 pid, bool overlay) const;

    /// Test hooks for observing active resource counts.
    int activeUploadsTotal() const
    {
        return m_activeUploadsTotal;
    }
    int activeFdsTotal() const
    {
        return m_activeFdsTotal;
    }
    int activePoolsTotal() const
    {
        return m_activePoolsTotal;
    }
    std::size_t activePoolBytesTotal() const
    {
        return m_activePoolBytesTotal;
    }

private:
    struct PaneEntry;
    struct DecodeJob;
    struct MappedPool;
    class LiveVideoSource;
    struct UploadStream;
    struct ClientConnection;
    struct RemoteSession;

    void initConnections();
    void applySettings();
    void startLocalListener();
    void stopLocalListener();
    void acceptConnection(int listenFd, const QString& remoteSessionId);
    void onClientReadable(quint64 connId);
    void onClientWritable(quint64 connId);
    void handleFrame(ClientConnection& conn, const AfterglowProto::Media::Frame& frame, std::vector<int>& fds);
    void handleHello(ClientConnection& conn, const AfterglowProto::Media::Frame& frame);
    void handleOpen(ClientConnection& conn, const AfterglowProto::Media::Frame& frame);
    void handleData(ClientConnection& conn, const AfterglowProto::Media::Frame& frame, std::vector<int>& fds);
    void handlePoolCreate(ClientConnection& conn, const AfterglowProto::Media::Frame& frame, std::vector<int>& fds);
    void handlePoolDestroy(ClientConnection& conn, const AfterglowProto::Media::Frame& frame);
    void handleVideoFrame(ClientConnection& conn, const AfterglowProto::Media::Frame& frame);
    void handleClose(ClientConnection& conn, const AfterglowProto::Media::Frame& frame);
    void releaseVideoFrame(quint64 connId, std::uint32_t streamId, std::uint64_t frameId);
    bool releasePool(ClientConnection& conn, std::uint32_t poolId);
    void commitUpload(ClientConnection& conn, std::uint32_t streamId, std::uint32_t seq,
                      std::vector<std::uint8_t> bytes, bool fromMemfd);
    void finishDecodedUpload(quint64 jobId, quint64 connId, std::uint32_t streamId, std::uint32_t seq,
                             std::uint32_t imageId, quint32 paneId, bool ok, std::uint32_t width, std::uint32_t height,
                             std::vector<std::uint8_t> rgba, const std::string& errorText);
    void releaseStream(ClientConnection& conn, std::uint32_t streamId);
    void markCloseAfterWrite(ClientConnection& conn);
    void sendFrame(ClientConnection& conn, AfterglowProto::Media::MessageType type, std::uint32_t streamId,
                   std::uint32_t seq, const std::vector<std::uint8_t>& payload);
    void sendError(ClientConnection& conn, std::uint32_t streamId, std::uint32_t refSeq,
                   AfterglowProto::Media::ErrorCode code, const std::string& message, bool closeAfter = false);
    void closeConnection(quint64 connId);
    void closeRemoteSession(const QString& sessionId, bool sendCancel);
    void cancelRemoteForward(const RemoteSession& session) const;
    void refreshPaneAnswer(quint32 paneId);
    std::optional<quint32> authenticateToken(const AfterglowProto::Media::Token& candidate,
                                             const QString& remoteSessionId) const;
    int activeUploadsForPane(quint32 paneId) const;
    int activeUploadsForRemoteSession(const QString& sessionId) const;

    SettingsStore& m_settings;
    PaneOps m_ops;
    DecodeFn m_decode;
    QString m_runtimeDir;
    QString m_sshProgram = QStringLiteral("ssh");
    bool m_isProcessServer = false;

    int m_localListenFd = -1;
    int m_localLockFd = -1;
    QString m_localSocketPath;
    std::unique_ptr<QObject> m_localAcceptNotifier;

    QHash<quint32, PaneEntry> m_panes;
    QHash<QString, std::shared_ptr<RemoteSession>> m_remoteSessions;
    std::unordered_map<quint64, std::unique_ptr<ClientConnection>> m_connections;
    QHash<quint64, std::shared_ptr<DecodeJob>> m_inflightDecodes;
    quint64 m_nextConnId = 1;
    quint64 m_nextDecodeJobId = 1;
    quint64 m_remoteOrder = 0;
    int m_activeUploadsTotal = 0;
    int m_activeFdsTotal = 0;
    int m_activePoolsTotal = 0;
    std::size_t m_activePoolBytesTotal = 0;
    std::unique_ptr<QThreadPool> m_decodePool;
};

/// Minimal IPC target registered under `"media"` on InstanceSocket::router()
/// whenever Media.enabled is on. Completely decoupled from Control.enabled,
/// Scripts.enabled, and Terminal.sshRemoteCommands so `afterglow ssh` can
/// forward media sockets without granting control or script execution.
class MediaSocketApi : public PhosphorIpc::IpcTarget
{
    Q_OBJECT

public:
    static constexpr const char* Target = "media";

    MediaSocketApi(MediaServer& server, SettingsStore& settings, PhosphorIpc::IpcRouter& router,
                   QObject* parent = nullptr);
    ~MediaSocketApi() override;

    Q_INVOKABLE bool sshForwardEnabled();
    Q_INVOKABLE bool sshForwardEnabledForPane(double pane, bool overlay);
    Q_INVOKABLE QVariantMap openRemoteMediaSocket(double pane, double pid, const QString& host,
                                                  const QString& directory, const QStringList& ssh,
                                                  const QString& destination, bool overlay);
    Q_INVOKABLE void remoteMediaSocketForwarded(const QString& token);
    Q_INVOKABLE void remoteMediaSocketFailed(const QString& token, const QString& reason);

private:
    void syncRegistration();
    bool failed(const QString& error);

    MediaServer& m_server;
    SettingsStore& m_settings;
    PhosphorIpc::IpcRouter& m_router;
    bool m_registered = false;
};

} // namespace Afterglow
