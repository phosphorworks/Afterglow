// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ProgramImages.h"
#include "SavedEnvironment.h"
#include "config/Settings.h"
#include "media/MediaServer.h"
#include "shell/Ssh.h"

#include <AfterglowProto/Fd.h>
#include <AfterglowProto/Ipc.h>
#include <AfterglowProto/Media.h>
#include <AfterglowProto/Random.h>
#include <AfterglowVt/StateSync.h>
#include <AfterglowVt/Terminal.h>
#include <PhosphorIpc/IpcRouter.h>

#include "MediaClient.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <future>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <poll.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

using namespace Afterglow;
namespace Media = AfterglowProto::Media;
using AfterglowProto::UniqueFd;

namespace {

constexpr int kClientIoTimeoutMs = 5000;
constexpr qint64 kEventLoopDeadlineMs = 15000;

// Minimal valid 1x1 red PNG (68 bytes).
const std::vector<std::uint8_t> kTinyPng = {
    0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00,
    0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x02, 0x00, 0x00, 0x00, 0x90, 0x77, 0x53, 0xDE, 0x00, 0x00, 0x00,
    0x0C, 0x49, 0x44, 0x41, 0x54, 0x08, 0xD7, 0x63, 0xF8, 0xCF, 0xC0, 0x00, 0x00, 0x03, 0x01, 0x01, 0x00, 0x18,
    0xDD, 0x8D, 0xB0, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82,
};

struct NullHost final : AfterglowVt::ITerminalHost
{
    std::string reply;
    std::optional<Media::DiscoveryAnswer> mediaAnswer;
    bool mediaRemote = false;

    void writeToPty(std::string_view bytes) override
    {
        reply.append(bytes);
    }

    std::optional<Media::DiscoveryAnswer> mediaSocket() override
    {
        return mediaAnswer;
    }
};

struct IsolatedSessionEnv
{
    Test::Saved runtimeDir;
    Test::Saved afterglowSocket;
    Test::Saved afterglowPaneId;
    Test::Saved afterglowSession;
    Test::Saved mediaSocket;
    Test::Saved mediaToken;
    Test::Saved tmux;
    Test::Saved tmuxPane;

    explicit IsolatedSessionEnv(const QString& runPath)
        : runtimeDir("XDG_RUNTIME_DIR", QFile::encodeName(runPath))
        , afterglowSocket("AFTERGLOW_SOCKET")
        , afterglowPaneId("AFTERGLOW_PANE_ID")
        , afterglowSession("AFTERGLOW_SESSION")
        , mediaSocket("AFTERGLOW_MEDIA_SOCKET")
        , mediaToken("AFTERGLOW_MEDIA_TOKEN")
        , tmux("TMUX")
        , tmuxPane("TMUX_PANE")
    {
        qunsetenv("AFTERGLOW_SOCKET");
        qunsetenv("AFTERGLOW_PANE_ID");
        qunsetenv("AFTERGLOW_SESSION");
        qunsetenv("AFTERGLOW_MEDIA_SOCKET");
        qunsetenv("AFTERGLOW_MEDIA_TOKEN");
        qunsetenv("TMUX");
        qunsetenv("TMUX_PANE");
    }
};

struct TestFixture
{
    QTemporaryDir dir;
    QString runtimeDir;
    std::unique_ptr<IsolatedSessionEnv> envGuard;
    QString cfgPath;
    std::unique_ptr<SettingsStore> settings;
    NullHost host;
    std::unique_ptr<AfterglowVt::Terminal> terminal;
    std::unique_ptr<MediaServer> server;
    Media::Token paneToken{};
    quint32 paneId = 42;
    bool sshForwardAllowed = true;
    qint64 allowedPid = qint64(::getpid());

    explicit TestFixture(const QJsonObject& configOverrides = {})
    {
        EXPECT_TRUE(dir.isValid());
        runtimeDir = dir.filePath(QStringLiteral("run"));
        EXPECT_TRUE(QDir().mkpath(runtimeDir));
        EXPECT_EQ(::chmod(QFile::encodeName(runtimeDir).constData(), 0700), 0);
        envGuard = std::make_unique<IsolatedSessionEnv>(runtimeDir);

        cfgPath = dir.filePath(QStringLiteral("config.json"));
        if (!configOverrides.isEmpty()) {
            writeConfig(configOverrides);
        }
        settings = std::make_unique<SettingsStore>(cfgPath);
        AfterglowVt::TerminalOptions opts;
        opts.graphicsQuota = 16u * 1024u * 1024u;
        terminal = std::make_unique<AfterglowVt::Terminal>(80, 24, host, opts);
        terminal->resize(80, 24, 10, 20);

        MediaServer::PaneOps ops;
        ops.allocateMediaId = [this](quint32 p, std::uint32_t candidate) -> std::uint32_t {
            return p == paneId ? terminal->allocateMediaId(candidate) : 0;
        };
        ops.installMediaImage = [this](quint32 p, std::uint32_t id, AfterglowVt::ImageFrame frame,
                                       std::uint64_t graceMs) -> bool {
            return p == paneId ? terminal->installMediaImage(id, std::move(frame), graceMs) : false;
        };
        ops.cellSizePx = [](quint32) {
            return std::pair<std::uint16_t, std::uint16_t>{10, 20};
        };
        ops.graphicsQuotaBytes = [this](quint32) {
            return terminal->options().graphicsQuota;
        };
        ops.setMediaAnswer = [this](quint32 p, const Media::DiscoveryAnswer& ans, bool remote) {
            if (p != paneId) {
                return false;
            }
            host.mediaAnswer = ans;
            host.mediaRemote = remote;
            return true;
        };
        ops.paneSshForwardEnabled = [this](quint32) {
            return sshForwardAllowed;
        };
        ops.runsIn = [this](quint32 p, qint64 pid, bool overlay) {
            return !overlay && p == paneId && pid == allowedPid;
        };

        server = std::make_unique<MediaServer>(*settings, std::move(ops), runtimeDir);
        server->setSshProgram(QStringLiteral("/bin/true"));
        EXPECT_TRUE(AfterglowProto::randomBytes(paneToken.data(), paneToken.size()));
        server->registerPane(paneId, paneToken);
    }

    void writeConfig(const QJsonObject& obj) const
    {
        QFile f(cfgPath);
        EXPECT_TRUE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
        f.close();
    }

    template<typename Fn>
    auto runClientAsync(Fn&& fn) -> decltype(fn())
    {
        auto fut = std::async(std::launch::async, std::forward<Fn>(fn));
        QElapsedTimer timer;
        timer.start();
        while (fut.wait_for(std::chrono::milliseconds(5)) != std::future_status::ready) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            if (timer.elapsed() > kEventLoopDeadlineMs) {
                ADD_FAILURE() << "Timed out waiting for async client task";
                break;
            }
        }
        return fut.get();
    }
};

bool pollWait(int fd, short events, int timeoutMs, std::string& err)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (true) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            err = "poll timed out";
            return false;
        }
        const int remain = int(std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());
        struct pollfd pfd{};
        pfd.fd = fd;
        pfd.events = events;
        const int rc = ::poll(&pfd, 1, std::max(1, remain));
        if (rc < 0) {
            if (errno == EINTR) {
                continue;
            }
            err = std::string("poll failed: ") + std::strerror(errno);
            return false;
        }
        if (rc == 0) {
            err = "poll timed out";
            return false;
        }
        return true;
    }
}

UniqueFd connectRawUnix(const std::string& path, std::string& err)
{
    struct sockaddr_un addr{};
    if (path.empty() || path.size() >= sizeof(addr.sun_path)) {
        err = "socket path empty or exceeds sun_path";
        return {};
    }
    UniqueFd fd(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (!fd.valid()) {
        err = std::string("socket() failed: ") + std::strerror(errno);
        return {};
    }
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
    while (::connect(fd.get(), reinterpret_cast<const struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        if (errno == EINTR) {
            continue;
        }
        err = std::string("connect() failed: ") + std::strerror(errno);
        return {};
    }
    return fd;
}

bool sendAllRaw(int fd, const void* data, std::size_t size, std::string& err)
{
    const auto* p = static_cast<const std::uint8_t*>(data);
    std::size_t off = 0;
    while (off < size) {
        if (!pollWait(fd, POLLOUT, kClientIoTimeoutMs, err)) {
            return false;
        }
        const ssize_t n = ::send(fd, p + off, size - off, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            err = std::string("send() failed: ") + std::strerror(errno);
            return false;
        }
        if (n == 0) {
            err = "socket closed on write";
            return false;
        }
        off += std::size_t(n);
    }
    return true;
}

bool sendRawFrameWithFd(int sock, const std::vector<std::uint8_t>& bytes, int attachFd, std::string& err)
{
    if (!pollWait(sock, POLLOUT, kClientIoTimeoutMs, err)) {
        return false;
    }
    struct iovec iov{};
    iov.iov_base = const_cast<std::uint8_t*>(bytes.data());
    iov.iov_len = bytes.size();
    alignas(struct cmsghdr) char cmsgBuf[CMSG_SPACE(sizeof(int))]{};
    struct msghdr msg{};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = cmsgBuf;
    msg.msg_controllen = sizeof(cmsgBuf);
    struct cmsghdr* cmsg = CMSG_FIRSTHDR(&msg);
    cmsg->cmsg_level = SOL_SOCKET;
    cmsg->cmsg_type = SCM_RIGHTS;
    cmsg->cmsg_len = CMSG_LEN(sizeof(int));
    std::memcpy(CMSG_DATA(cmsg), &attachFd, sizeof(int));
    ssize_t n = -1;
    while (true) {
        n = ::sendmsg(sock, &msg, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        break;
    }
    if (n <= 0) {
        err = n == 0 ? "socket closed on sendmsg" : (std::string("sendmsg() failed: ") + std::strerror(errno));
        return false;
    }
    if (std::size_t(n) < bytes.size()) {
        return sendAllRaw(sock, bytes.data() + n, bytes.size() - std::size_t(n), err);
    }
    return true;
}

bool recvOneFrame(int sock, Media::FrameReader& reader, Media::Frame& out, std::string& err)
{
    while (true) {
        const auto st = reader.next(out);
        if (st == Media::FrameReader::Status::FrameReady) {
            return true;
        }
        if (st == Media::FrameReader::Status::ProtocolError) {
            err = "protocol error decoding server frame";
            return false;
        }
        if (!pollWait(sock, POLLIN, kClientIoTimeoutMs, err)) {
            return false;
        }
        std::array<std::uint8_t, 4096> buf{};
        const ssize_t n = ::recv(sock, buf.data(), buf.size(), 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            err = std::string("recv() failed: ") + std::strerror(errno);
            return false;
        }
        if (n == 0) {
            err = "server closed socket";
            return false;
        }
        reader.feed(buf.data(), std::size_t(n));
    }
}

bool doHandshake(int sock, const Media::Token& tok, Media::FrameReader& reader, Media::Frame& reply, std::string& err)
{
    if (!sendAllRaw(sock, Media::Preface.data(), Media::Preface.size(), err)) {
        return false;
    }
    const auto hello = Media::encodeFrame(Media::MessageType::Hello, Media::FrameFlag::None, 0, 1,
                                          Media::encodeHello(Media::Hello{Media::ProtocolVersion, tok}));
    if (!sendAllRaw(sock, hello.data(), hello.size(), err)) {
        return false;
    }
    return recvOneFrame(sock, reader, reply, err);
}

} // namespace

TEST(MediaServer, LocalSealedMemfdPngDecodesAndPlacesAndSurvivesStateSync)
{
    TestFixture fx;
    ASSERT_FALSE(fx.server->localSocketPath().isEmpty());
    ASSERT_TRUE(fx.host.mediaAnswer.has_value());
    EXPECT_FALSE(fx.host.mediaRemote);

    // Discovery via OSC 24569 ; q=media ST must return path + token.
    fx.terminal->feed(Media::query());
    const std::string expectedReply = Media::reply(*fx.host.mediaAnswer);
    EXPECT_EQ(fx.host.reply, expectedReply);

    struct UploadResult
    {
        bool connected = false;
        bool uploaded = false;
        std::uint32_t capsFlags = 0;
        std::uint32_t maxDimPx = 0;
        std::uint32_t imageId = 0;
        std::string error;
    };

    const UploadResult res = fx.runClientAsync([&] {
        UploadResult r;
        Aglow::SidebandClient client;
        r.connected = client.connect(fx.server->localSocketPath().toStdString(), fx.paneToken, 5000, r.error);
        if (!r.connected) {
            return r;
        }
        r.capsFlags = client.capabilities().transportFlags;
        r.maxDimPx = client.capabilities().maxDimPx;
        r.uploaded = client.uploadImage(Media::Codec::Png, 1, 1, kTinyPng.data(), kTinyPng.size(), r.imageId, r.error);
        return r;
    });

    ASSERT_TRUE(res.connected) << res.error;
    EXPECT_NE(res.capsFlags & Media::TransportFlag::Memfd, 0u);
    EXPECT_LE(res.maxDimPx, std::uint32_t(AfterglowProto::GraphicsMaxSide));
    ASSERT_TRUE(res.uploaded) << res.error;
    ASSERT_NE(res.imageId, 0u);
    EXPECT_EQ(fx.server->activeUploadsTotal(), 0);
    EXPECT_EQ(fx.server->activeFdsTotal(), 0);

    // Place the uploaded image using a single OSC 24569 ; a=place sequence (zero Base64).
    const std::string placeSeq = Media::formatPlace(Media::PlaceCommand{res.imageId, 2, 1, 0, 0, true});
    fx.terminal->feed(placeSeq);
    ASSERT_EQ(fx.terminal->graphics().placements().size(), 1u);
    EXPECT_EQ(fx.terminal->graphics().placements()[0].imageId, res.imageId);

    // Verify decoded 1x1 red RGBA bytes in GraphicsStore.
    const auto imgIt = fx.terminal->graphics().images().find(res.imageId);
    ASSERT_NE(imgIt, fx.terminal->graphics().images().end());
    ASSERT_FALSE(imgIt->second.frames.empty());
    const std::vector<std::uint8_t> expectedRed = {255, 0, 0, 255};
    EXPECT_EQ(imgIt->second.frames.front()->width, 1u);
    EXPECT_EQ(imgIt->second.frames.front()->height, 1u);
    EXPECT_EQ(imgIt->second.frames.front()->rgba, expectedRed);

    // Scroll and resize: retained image survives in GraphicsStore.
    fx.terminal->feed("\r\n\r\n\r\n");
    fx.terminal->resize(60, 20, 10, 20);
    EXPECT_EQ(fx.terminal->graphics().placements().size(), 1u);

    // StateSync replicates the retained sideband image and exact pixels to a fresh replica terminal.
    NullHost replicaHost;
    AfterglowVt::Terminal replica(60, 20, replicaHost, fx.terminal->options());
    AfterglowVt::StateWriter writer;
    AfterglowVt::StateReader reader;
    for (int i = 0; i < 16; ++i) {
        const std::string frame = writer.update(*fx.terminal, 4u * 1024u * 1024u);
        if (frame.empty()) {
            break;
        }
        std::string err;
        ASSERT_TRUE(reader.apply(replica, frame, &err)) << err;
    }
    ASSERT_EQ(replica.graphics().placements().size(), 1u);
    EXPECT_EQ(replica.graphics().placements()[0].imageId, res.imageId);
    const auto repIt = replica.graphics().images().find(res.imageId);
    ASSERT_NE(repIt, replica.graphics().images().end());
    ASSERT_FALSE(repIt->second.frames.empty());
    EXPECT_EQ(repIt->second.frames.front()->rgba, expectedRed);
}

TEST(MediaServer, WrongCapabilityTokenFailsWithEperm)
{
    TestFixture fx;
    Media::Token wrong = fx.paneToken;
    wrong[0] ^= 0xFFu;

    struct Result
    {
        std::optional<Media::ErrorCode> code;
        std::string err;
    };
    const Result r = fx.runClientAsync([&] {
        Result res;
        UniqueFd fd = connectRawUnix(fx.server->localSocketPath().toStdString(), res.err);
        if (!fd.valid()) {
            return res;
        }
        Media::FrameReader reader(false);
        Media::Frame reply;
        if (doHandshake(fd.get(), wrong, reader, reply, res.err) && reply.header.type == Media::MessageType::Error) {
            if (const auto e = Media::decodeError(reply.payload.data(), reply.payload.size())) {
                res.code = e->code;
            }
        }
        return res;
    });
    ASSERT_TRUE(r.code.has_value()) << r.err;
    EXPECT_EQ(*r.code, Media::ErrorCode::Eperm);
}

TEST(MediaServer, UnsealedMemfdRejectedWithEperm)
{
    TestFixture fx;
    struct Result
    {
        std::optional<Media::ErrorCode> code;
        std::string err;
    };
    const Result r = fx.runClientAsync([&] {
        Result res;
        UniqueFd fd = connectRawUnix(fx.server->localSocketPath().toStdString(), res.err);
        if (!fd.valid()) {
            return res;
        }
        Media::FrameReader reader(false);
        Media::Frame reply;
        if (!doHandshake(fd.get(), fx.paneToken, reader, reply, res.err)
            || reply.header.type != Media::MessageType::Capabilities) {
            res.err = "handshake failed: " + res.err;
            return res;
        }

        const auto openFrame =
            Media::encodeFrame(Media::MessageType::Open, Media::FrameFlag::None, 0, 2,
                               Media::encodeOpen(Media::Open{Media::MediaKind::Image, Media::Codec::Png, 0, 1, 1}));
        if (!sendAllRaw(fd.get(), openFrame.data(), openFrame.size(), res.err)
            || !recvOneFrame(fd.get(), reader, reply, res.err) || reply.header.type != Media::MessageType::OpenOk) {
            res.err = "open failed: " + res.err;
            return res;
        }
        const auto ok = Media::decodeOpenOk(reply.payload.data(), reply.payload.size());
        if (!ok) {
            res.err = "invalid open_ok";
            return res;
        }

        // Create an UNSEALED memfd (missing F_SEAL_SHRINK | GROW | WRITE | SEAL).
        UniqueFd badMemfd(::memfd_create("unsealed-test", MFD_CLOEXEC | MFD_ALLOW_SEALING));
        if (!badMemfd.valid()
            || ::write(badMemfd.get(), kTinyPng.data(), kTinyPng.size()) != ssize_t(kTinyPng.size())) {
            res.err = "failed to prepare unsealed memfd";
            return res;
        }

        const auto dataFrame = Media::encodeFrame(Media::MessageType::Data, Media::FrameFlag::HasFds, ok->streamId, 3,
                                                  Media::encodeMemfdSlice(Media::MemfdSlice{0, kTinyPng.size()}));
        if (!sendRawFrameWithFd(fd.get(), dataFrame, badMemfd.get(), res.err)) {
            return res;
        }
        if (recvOneFrame(fd.get(), reader, reply, res.err) && reply.header.type == Media::MessageType::Error) {
            if (const auto e = Media::decodeError(reply.payload.data(), reply.payload.size())) {
                res.code = e->code;
            }
        }
        return res;
    });
    ASSERT_TRUE(r.code.has_value()) << r.err;
    EXPECT_EQ(*r.code, Media::ErrorCode::Eperm);
    EXPECT_EQ(fx.server->activeFdsTotal(), 0);
}

TEST(MediaServer, PerPaneUploadQuotaOverflowReturnsEnospc)
{
    TestFixture fx;
    struct Result
    {
        int openedCount = 0;
        std::optional<Media::ErrorCode> overflowCode;
        std::string err;
    };
    const Result r = fx.runClientAsync([&] {
        Result res;
        UniqueFd fd = connectRawUnix(fx.server->localSocketPath().toStdString(), res.err);
        if (!fd.valid()) {
            return res;
        }
        Media::FrameReader reader(false);
        Media::Frame reply;
        if (!doHandshake(fd.get(), fx.paneToken, reader, reply, res.err)
            || reply.header.type != Media::MessageType::Capabilities) {
            res.err = "handshake failed: " + res.err;
            return res;
        }

        std::uint32_t seq = 2;
        for (int i = 0; i < MediaServer::MaxUploadsPerPane; ++i) {
            const auto openFrame =
                Media::encodeFrame(Media::MessageType::Open, Media::FrameFlag::None, 0, seq++,
                                   Media::encodeOpen(Media::Open{Media::MediaKind::Image, Media::Codec::Png, 0, 1, 1}));
            if (!sendAllRaw(fd.get(), openFrame.data(), openFrame.size(), res.err)
                || !recvOneFrame(fd.get(), reader, reply, res.err)) {
                return res;
            }
            if (reply.header.type == Media::MessageType::OpenOk) {
                ++res.openedCount;
            }
        }

        // The 9th concurrent upload on the same pane must fail with ENOSPC.
        const auto extraOpen =
            Media::encodeFrame(Media::MessageType::Open, Media::FrameFlag::None, 0, seq++,
                               Media::encodeOpen(Media::Open{Media::MediaKind::Image, Media::Codec::Png, 0, 1, 1}));
        if (sendAllRaw(fd.get(), extraOpen.data(), extraOpen.size(), res.err)
            && recvOneFrame(fd.get(), reader, reply, res.err) && reply.header.type == Media::MessageType::Error) {
            if (const auto e = Media::decodeError(reply.payload.data(), reply.payload.size())) {
                res.overflowCode = e->code;
            }
        }
        return res;
    });
    EXPECT_EQ(r.openedCount, MediaServer::MaxUploadsPerPane) << r.err;
    ASSERT_TRUE(r.overflowCode.has_value()) << r.err;
    EXPECT_EQ(*r.overflowCode, Media::ErrorCode::Enospc);
    QElapsedTimer t;
    t.start();
    while (fx.server->activeUploadsTotal() > 0 && t.elapsed() < 5000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    EXPECT_EQ(fx.server->activeUploadsTotal(), 0);
}

TEST(MediaServer, RemoteSshSocketMultiChunkOver512KiBAndDecouplingAndConnectionCap)
{
    // Disable Control.enabled, Scripts.enabled, and Terminal.sshRemoteCommands explicitly:
    // Media.sshForward and the "media" IPC target must still work independently.
    const QJsonObject cfg{
        {QStringLiteral("Control"), QJsonObject{{QStringLiteral("enabled"), false}}},
        {QStringLiteral("Scripts"), QJsonObject{{QStringLiteral("enabled"), false}}},
        {QStringLiteral("Terminal"), QJsonObject{{QStringLiteral("sshRemoteCommands"), false}}},
        {QStringLiteral("Media"), QJsonObject{{QStringLiteral("enabled"), true}, {QStringLiteral("sshForward"), true}}},
    };
    TestFixture fx(cfg);
    EXPECT_FALSE(fx.settings->settings().control.enabled);
    EXPECT_FALSE(fx.settings->settings().scripts);
    EXPECT_FALSE(fx.settings->settings().sshRemoteCommands);
    EXPECT_TRUE(fx.settings->settings().media.enabled);
    EXPECT_TRUE(fx.settings->settings().media.sshForward);

    // Register MediaSocketApi on an IpcRouter and verify "media" target exists despite Control.enabled=false.
    PhosphorIpc::IpcRouter router;
    MediaSocketApi api(*fx.server, *fx.settings, router);
    EXPECT_NE(router.target(QStringLiteral("media")), nullptr);
    EXPECT_EQ(router.target(QStringLiteral("control")), nullptr);
    EXPECT_EQ(router.target(QStringLiteral("commands")), nullptr);

    // Open a per-SSH-session forwarded media socket with paths strictly inside fx.dir.
    const QString fakeRemoteDir = fx.dir.filePath(QStringLiteral("rem"));
    const QString fakeCtl = fx.dir.filePath(QStringLiteral("ctl"));
    MediaServer::RemoteRequest req;
    req.pane = fx.paneId;
    req.pid = qint64(::getpid());
    req.openerPid = qint64(::getpid());
    req.host = QStringLiteral("remote.example");
    req.directory = fakeRemoteDir;
    req.ssh = {QStringLiteral("-F"), QStringLiteral("none"), QStringLiteral("-S"), fakeCtl};
    req.destination = QStringLiteral("remote.example");
    MediaServer::RemoteOpened opened;
    ASSERT_TRUE(fx.server->openRemoteSession(req, opened).isEmpty());
    ASSERT_TRUE(opened.error.isEmpty()) << opened.error.toStdString();
    ASSERT_FALSE(opened.socket.isEmpty());
    EXPECT_TRUE(Ssh::forwardMediaPair(opened.socket.toStdString(), opened.path.toStdString(),
                                      opened.sessionId.toStdString(), fakeRemoteDir.toStdString()));

    // Unauthorized caller PID cannot confirm or fail another process's remote session.
    EXPECT_FALSE(fx.server->remoteForwarded(opened.sessionId, req.openerPid + 1).isEmpty());
    EXPECT_FALSE(fx.server->remoteFailed(opened.sessionId, QStringLiteral("forward"), req.openerPid + 1).isEmpty());

    ASSERT_TRUE(fx.server->remoteForwarded(opened.sessionId, req.openerPid).isEmpty());
    ASSERT_TRUE(fx.host.mediaAnswer.has_value());
    EXPECT_TRUE(fx.host.mediaRemote);
    EXPECT_EQ(fx.host.mediaAnswer->path, opened.path.toStdString());

    const auto remoteTok = Media::tokenFromHex(fx.host.mediaAnswer->token);
    ASSERT_TRUE(remoteTok.has_value());

    // 400x400 RGBA8 = 640,000 bytes > 512 KiB SSH credit window: exercises real multi-chunk credit replenishment!
    constexpr std::uint32_t kWide = 400;
    constexpr std::uint32_t kTall = 400;
    std::vector<std::uint8_t> bigRgba(std::size_t(kWide) * kTall * 4u, 0x7Fu);

    struct InlineResult
    {
        bool connected = false;
        bool uploaded = false;
        std::uint32_t capsFlags = 0;
        std::uint32_t maxInline = 0;
        std::uint32_t imageId = 0;
        std::string error;
    };
    const InlineResult inlineRes = fx.runClientAsync([&] {
        InlineResult r;
        Aglow::SidebandClient client;
        r.connected = client.connect(opened.socket.toStdString(), *remoteTok, 5000, r.error);
        if (!r.connected) {
            return r;
        }
        r.capsFlags = client.capabilities().transportFlags;
        r.maxInline = client.capabilities().maxInlineBytes;
        r.uploaded =
            client.uploadImage(Media::Codec::Rgba8, kWide, kTall, bigRgba.data(), bigRgba.size(), r.imageId, r.error);
        return r;
    });
    ASSERT_TRUE(inlineRes.connected) << inlineRes.error;
    EXPECT_EQ(inlineRes.capsFlags & Media::TransportFlag::Memfd, 0u);
    EXPECT_EQ(inlineRes.maxInline, std::uint32_t(Media::DefaultSshCreditWindowBytes));
    ASSERT_TRUE(inlineRes.uploaded) << inlineRes.error;
    EXPECT_NE(inlineRes.imageId, 0u);

    // Sending HAS_FDS + SCM_RIGHTS over the remote socket must be rejected with EPROTO.
    struct FdResult
    {
        std::optional<Media::ErrorCode> code;
        std::string err;
    };
    const FdResult fdRes = fx.runClientAsync([&] {
        FdResult r;
        UniqueFd fd = connectRawUnix(opened.socket.toStdString(), r.err);
        if (!fd.valid()) {
            return r;
        }
        Media::FrameReader reader(false);
        Media::Frame reply;
        if (!doHandshake(fd.get(), *remoteTok, reader, reply, r.err)
            || reply.header.type != Media::MessageType::Capabilities) {
            r.err = "handshake failed: " + r.err;
            return r;
        }
        const auto openFrame =
            Media::encodeFrame(Media::MessageType::Open, Media::FrameFlag::None, 0, 2,
                               Media::encodeOpen(Media::Open{Media::MediaKind::Image, Media::Codec::Png, 0, 1, 1}));
        if (!sendAllRaw(fd.get(), openFrame.data(), openFrame.size(), r.err)
            || !recvOneFrame(fd.get(), reader, reply, r.err) || reply.header.type != Media::MessageType::OpenOk) {
            r.err = "open failed: " + r.err;
            return r;
        }
        const auto ok = Media::decodeOpenOk(reply.payload.data(), reply.payload.size());
        if (!ok) {
            r.err = "invalid open_ok";
            return r;
        }
        UniqueFd memfd(Media::createSealedMemfd("ssh-reject-test", kTinyPng.data(), kTinyPng.size()));
        if (!memfd.valid()) {
            r.err = "failed to create memfd";
            return r;
        }
        const auto dataFrame = Media::encodeFrame(Media::MessageType::Data, Media::FrameFlag::HasFds, ok->streamId, 3,
                                                  Media::encodeMemfdSlice(Media::MemfdSlice{0, kTinyPng.size()}));
        if (!sendRawFrameWithFd(fd.get(), dataFrame, memfd.get(), r.err)) {
            return r;
        }
        if (recvOneFrame(fd.get(), reader, reply, r.err) && reply.header.type == Media::MessageType::Error) {
            if (const auto e = Media::decodeError(reply.payload.data(), reply.payload.size())) {
                r.code = e->code;
            }
        }
        return r;
    });
    ASSERT_TRUE(fdRes.code.has_value()) << fdRes.err;
    EXPECT_EQ(*fdRes.code, Media::ErrorCode::Eproto);

    // MaxConnectionsPerSshSession (8): 9th concurrent connection is closed immediately by the server.
    struct CapResult
    {
        int accepted = 0;
        bool ninthClosed = false;
        std::string err;
    };
    const CapResult capRes = fx.runClientAsync([&] {
        CapResult r;
        std::vector<UniqueFd> held;
        for (int i = 0; i < MediaServer::MaxConnectionsPerSshSession; ++i) {
            UniqueFd s = connectRawUnix(opened.socket.toStdString(), r.err);
            if (!s.valid()) {
                return r;
            }
            Media::FrameReader reader(false);
            Media::Frame reply;
            if (!doHandshake(s.get(), *remoteTok, reader, reply, r.err)
                || reply.header.type != Media::MessageType::Capabilities) {
                r.err = "handshake failed on conn " + std::to_string(i) + ": " + r.err;
                return r;
            }
            held.push_back(std::move(s));
            ++r.accepted;
        }
        UniqueFd extra = connectRawUnix(opened.socket.toStdString(), r.err);
        if (!extra.valid()) {
            return r;
        }
        Media::FrameReader reader(false);
        Media::Frame reply;
        std::string ignored;
        r.ninthClosed = !doHandshake(extra.get(), *remoteTok, reader, reply, ignored);
        return r;
    });
    EXPECT_EQ(capRes.accepted, MediaServer::MaxConnectionsPerSshSession) << capRes.err;
    EXPECT_TRUE(capRes.ninthClosed);
}

TEST(MediaServer, LiveSettingsDisableAndRemoteFailureAndLengthError)
{
    TestFixture fx;
    PhosphorIpc::IpcRouter router;
    MediaSocketApi api(*fx.server, *fx.settings, router);
    ASSERT_NE(router.target(QStringLiteral("media")), nullptr);
    ASSERT_FALSE(fx.server->localSocketPath().isEmpty());

    // Overly long remote directory (>103 bytes) returns error="length" and sets merror=length on pane.
    MediaServer::RemoteRequest longReq;
    longReq.pane = fx.paneId;
    longReq.pid = qint64(::getpid());
    longReq.openerPid = qint64(::getpid());
    longReq.host = QStringLiteral("remote.example");
    longReq.directory = QStringLiteral("/") + QString(100, QLatin1Char('a'));
    longReq.ssh = {QStringLiteral("-F"), QStringLiteral("none")};
    longReq.destination = QStringLiteral("remote.example");
    MediaServer::RemoteOpened longOpened;
    ASSERT_TRUE(fx.server->openRemoteSession(longReq, longOpened).isEmpty());
    EXPECT_EQ(longOpened.error, QStringLiteral("length"));
    ASSERT_TRUE(fx.host.mediaAnswer.has_value());
    EXPECT_EQ(fx.host.mediaAnswer->error, Media::DiscoveryError::Length);

    // Valid remote session that fails forwarding sets merror=forward.
    MediaServer::RemoteRequest failReq = longReq;
    failReq.directory = fx.dir.filePath(QStringLiteral("rem2"));
    MediaServer::RemoteOpened failOpened;
    ASSERT_TRUE(fx.server->openRemoteSession(failReq, failOpened).isEmpty());
    ASSERT_TRUE(failOpened.error.isEmpty());
    ASSERT_TRUE(fx.server->remoteFailed(failOpened.sessionId, QStringLiteral("forward"), failReq.openerPid).isEmpty());
    ASSERT_TRUE(fx.host.mediaAnswer.has_value());
    EXPECT_EQ(fx.host.mediaAnswer->error, Media::DiscoveryError::Forward);

    // Overlay requests are refused cleanly.
    MediaServer::RemoteRequest ovReq = failReq;
    ovReq.overlay = true;
    MediaServer::RemoteOpened ovOpened;
    EXPECT_FALSE(fx.server->openRemoteSession(ovReq, ovOpened).isEmpty());

    // Live-toggle Media.enabled=false: unregisters "media" target, stops local listener, sets DiscoveryError::Off.
    fx.writeConfig(QJsonObject{{QStringLiteral("Media"), QJsonObject{{QStringLiteral("enabled"), false}}}});
    fx.settings->reload();
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    EXPECT_EQ(router.target(QStringLiteral("media")), nullptr);
    EXPECT_TRUE(fx.server->localSocketPath().isEmpty());
    ASSERT_TRUE(fx.host.mediaAnswer.has_value());
    EXPECT_TRUE(fx.host.mediaAnswer->path.empty());
    EXPECT_EQ(fx.host.mediaAnswer->error, Media::DiscoveryError::Off);
}

TEST(MediaServer, UnregisterPaneSendsPaneClosedAndCancelsInflightDecode)
{
    std::atomic<bool> decodeStarted{false};
    std::atomic<bool> decodeSawCancel{false};
    TestFixture fx;
    fx.server->setDecoder(
        [&](std::string_view, std::uint32_t&, std::uint32_t&, std::vector<std::uint8_t>&, int cancelFd) -> bool {
            decodeStarted.store(true, std::memory_order_release);
            if (cancelFd >= 0) {
                struct pollfd pfd{};
                pfd.fd = cancelFd;
                pfd.events = POLLIN;
                if (::poll(&pfd, 1, 3000) > 0) {
                    decodeSawCancel.store(true, std::memory_order_release);
                }
            }
            return false;
        });

    struct Result
    {
        bool sawPaneClosed = false;
        std::string err;
    };
    const Result r = fx.runClientAsync([&] {
        Result res;
        UniqueFd fd = connectRawUnix(fx.server->localSocketPath().toStdString(), res.err);
        if (!fd.valid()) {
            return res;
        }
        Media::FrameReader reader(false);
        Media::Frame reply;
        if (!doHandshake(fd.get(), fx.paneToken, reader, reply, res.err)
            || reply.header.type != Media::MessageType::Capabilities) {
            res.err = "handshake failed";
            return res;
        }
        const auto openFrame =
            Media::encodeFrame(Media::MessageType::Open, Media::FrameFlag::None, 0, 2,
                               Media::encodeOpen(Media::Open{Media::MediaKind::Image, Media::Codec::Png, 0, 1, 1}));
        if (!sendAllRaw(fd.get(), openFrame.data(), openFrame.size(), res.err)
            || !recvOneFrame(fd.get(), reader, reply, res.err) || reply.header.type != Media::MessageType::OpenOk) {
            res.err = "open failed";
            return res;
        }
        const auto ok = Media::decodeOpenOk(reply.payload.data(), reply.payload.size());
        if (!ok) {
            return res;
        }
        // Send inline PNG + 0-byte EOF to start the async decode worker.
        const auto chunk = Media::encodeFrame(Media::MessageType::Data, Media::FrameFlag::None, ok->streamId, 3,
                                              kTinyPng.data(), kTinyPng.size());
        if (!sendAllRaw(fd.get(), chunk.data(), chunk.size(), res.err)
            || !recvOneFrame(fd.get(), reader, reply, res.err)) {
            return res;
        }
        const auto eof =
            Media::encodeFrame(Media::MessageType::Data, Media::FrameFlag::None, ok->streamId, 4, nullptr, 0);
        if (!sendAllRaw(fd.get(), eof.data(), eof.size(), res.err)) {
            return res;
        }

        // Wait until worker enters decode, then unregister pane on GUI thread.
        const auto waitStart = std::chrono::steady_clock::now();
        while (!decodeStarted.load(std::memory_order_acquire)) {
            if (std::chrono::steady_clock::now() - waitStart > std::chrono::seconds(3)) {
                res.err = "decode never started";
                return res;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        QMetaObject::invokeMethod(
            fx.server.get(),
            [&] {
                fx.server->unregisterPane(fx.paneId);
            },
            Qt::QueuedConnection);

        if (recvOneFrame(fd.get(), reader, reply, res.err) && reply.header.type == Media::MessageType::Close) {
            if (const auto c = Media::decodeClose(reply.payload.data(), reply.payload.size())) {
                res.sawPaneClosed = (c->reason == Media::CloseReason::PaneClosed);
            }
        }
        return res;
    });

    EXPECT_TRUE(r.sawPaneClosed) << r.err;
    QElapsedTimer t;
    t.start();
    while (fx.server->activeUploadsTotal() > 0 && t.elapsed() < 5000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    EXPECT_TRUE(decodeSawCancel.load(std::memory_order_acquire));
    EXPECT_EQ(fx.server->activeUploadsTotal(), 0);
}

TEST(MediaServer, CodecMismatchCreditOverflowAndUnauthenticatedFdReturnErrors)
{
    TestFixture fx;
    // Open an SSH remote session (512 KiB inline credit window) to test inline credit overflow too.
    MediaServer::RemoteRequest req;
    req.pane = fx.paneId;
    req.pid = qint64(::getpid());
    req.openerPid = qint64(::getpid());
    req.host = QStringLiteral("remote.example");
    req.directory = fx.dir.filePath(QStringLiteral("rem3"));
    req.ssh = {QStringLiteral("-F"), QStringLiteral("none")};
    req.destination = QStringLiteral("remote.example");
    MediaServer::RemoteOpened opened;
    ASSERT_TRUE(fx.server->openRemoteSession(req, opened).isEmpty());
    ASSERT_TRUE(opened.error.isEmpty());
    ASSERT_TRUE(fx.server->remoteForwarded(opened.sessionId, req.openerPid).isEmpty());
    ASSERT_TRUE(fx.host.mediaAnswer.has_value());
    const auto remoteTok = Media::tokenFromHex(fx.host.mediaAnswer->token);
    ASSERT_TRUE(remoteTok.has_value());

    struct Result
    {
        std::optional<Media::ErrorCode> mismatchCode;
        std::optional<Media::ErrorCode> creditOverflowCode;
        std::optional<Media::ErrorCode> unauthFdCode;
        std::string err;
    };
    const Result r = fx.runClientAsync([&] {
        Result res;
        // 1. Declared PNG with non-PNG bytes -> Edecode.
        {
            UniqueFd fd = connectRawUnix(fx.server->localSocketPath().toStdString(), res.err);
            if (!fd.valid()) {
                return res;
            }
            Media::FrameReader reader(false);
            Media::Frame reply;
            if (!doHandshake(fd.get(), fx.paneToken, reader, reply, res.err)
                || reply.header.type != Media::MessageType::Capabilities) {
                return res;
            }
            const auto openFrame =
                Media::encodeFrame(Media::MessageType::Open, Media::FrameFlag::None, 0, 2,
                                   Media::encodeOpen(Media::Open{Media::MediaKind::Image, Media::Codec::Png, 0, 1, 1}));
            if (!sendAllRaw(fd.get(), openFrame.data(), openFrame.size(), res.err)
                || !recvOneFrame(fd.get(), reader, reply, res.err) || reply.header.type != Media::MessageType::OpenOk) {
                return res;
            }
            const auto ok = Media::decodeOpenOk(reply.payload.data(), reply.payload.size());
            if (!ok) {
                res.err = "invalid open_ok";
                return res;
            }
            const std::array<std::uint8_t, 8> garbage = {'N', 'O', 'T', 'A', 'P', 'N', 'G', '!'};
            const auto chunk = Media::encodeFrame(Media::MessageType::Data, Media::FrameFlag::None, ok->streamId, 3,
                                                  garbage.data(), garbage.size());
            const auto eof =
                Media::encodeFrame(Media::MessageType::Data, Media::FrameFlag::None, ok->streamId, 4, nullptr, 0);
            if (sendAllRaw(fd.get(), chunk.data(), chunk.size(), res.err)
                && recvOneFrame(fd.get(), reader, reply, res.err)
                && sendAllRaw(fd.get(), eof.data(), eof.size(), res.err)
                && recvOneFrame(fd.get(), reader, reply, res.err) && reply.header.type == Media::MessageType::Error) {
                if (const auto e = Media::decodeError(reply.payload.data(), reply.payload.size())) {
                    res.mismatchCode = e->code;
                }
            }
        }
        // 2. Inline payload exceeding the granted 512 KiB SSH byte credit -> Eproto.
        {
            UniqueFd fd = connectRawUnix(opened.socket.toStdString(), res.err);
            if (!fd.valid()) {
                return res;
            }
            Media::FrameReader reader(false);
            Media::Frame reply;
            if (!doHandshake(fd.get(), *remoteTok, reader, reply, res.err)
                || reply.header.type != Media::MessageType::Capabilities) {
                return res;
            }
            const auto openFrame = Media::encodeFrame(
                Media::MessageType::Open, Media::FrameFlag::None, 0, 2,
                Media::encodeOpen(Media::Open{Media::MediaKind::Image, Media::Codec::Png, 0, 512, 512}));
            if (!sendAllRaw(fd.get(), openFrame.data(), openFrame.size(), res.err)
                || !recvOneFrame(fd.get(), reader, reply, res.err) || reply.header.type != Media::MessageType::OpenOk) {
                return res;
            }
            const auto ok = Media::decodeOpenOk(reply.payload.data(), reply.payload.size());
            if (!ok) {
                res.err = "invalid open_ok";
                return res;
            }
            // Send 512 KiB + 1 byte in a single frame: FrameReader rejects the header immediately with Eproto
            // and closes the connection, so write may hit EPIPE before all bytes flush while Eproto awaits read.
            const std::vector<std::uint8_t> oversize(Media::DefaultSshCreditWindowBytes + 1u, 0xAAu);
            const auto chunk = Media::encodeFrame(Media::MessageType::Data, Media::FrameFlag::None, ok->streamId, 3,
                                                  oversize.data(), oversize.size());
            std::string writeErr;
            (void)sendAllRaw(fd.get(), chunk.data(), chunk.size(), writeErr);
            if (recvOneFrame(fd.get(), reader, reply, res.err)) {
                if (reply.header.type == Media::MessageType::Error) {
                    if (const auto e = Media::decodeError(reply.payload.data(), reply.payload.size())) {
                        res.creditOverflowCode = e->code;
                    }
                }
            } else if (!writeErr.empty()) {
                res.err += "; write: " + writeErr;
            }
        }
        // 3. Unauthenticated SCM_RIGHTS FD -> Eproto immediately, zero FD leak.
        {
            UniqueFd fd = connectRawUnix(fx.server->localSocketPath().toStdString(), res.err);
            if (!fd.valid()) {
                return res;
            }
            UniqueFd memfd(Media::createSealedMemfd("unauth-fd", kTinyPng.data(), kTinyPng.size()));
            if (!memfd.valid()) {
                return res;
            }
            const std::vector<std::uint8_t> preface(Media::Preface.begin(), Media::Preface.end());
            if (!sendRawFrameWithFd(fd.get(), preface, memfd.get(), res.err)) {
                return res;
            }
            Media::FrameReader reader(false);
            Media::Frame reply;
            if (recvOneFrame(fd.get(), reader, reply, res.err) && reply.header.type == Media::MessageType::Error) {
                if (const auto e = Media::decodeError(reply.payload.data(), reply.payload.size())) {
                    res.unauthFdCode = e->code;
                }
            }
        }
        return res;
    });
    ASSERT_TRUE(r.mismatchCode.has_value()) << r.err;
    EXPECT_EQ(*r.mismatchCode, Media::ErrorCode::Edecode);
    ASSERT_TRUE(r.creditOverflowCode.has_value()) << r.err;
    EXPECT_EQ(*r.creditOverflowCode, Media::ErrorCode::Eproto);
    ASSERT_TRUE(r.unauthFdCode.has_value()) << r.err;
    EXPECT_EQ(*r.unauthFdCode, Media::ErrorCode::Eproto);
    QElapsedTimer t;
    t.start();
    while ((fx.server->activeUploadsTotal() > 0 || fx.server->activeFdsTotal() > 0) && t.elapsed() < 5000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    EXPECT_EQ(fx.server->activeFdsTotal(), 0);
    EXPECT_EQ(fx.server->activeUploadsTotal(), 0);
}

#ifdef AFTERGLOW_AGLOW
TEST(MediaServer, AglowIcatSidebandEmitsZeroBase64AndPlacesImage)
{
    TestFixture fx;
    const QString pngPath = fx.dir.filePath(QStringLiteral("red.png"));
    QFile f(pngPath);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(reinterpret_cast<const char*>(kTinyPng.data()), qsizetype(kTinyPng.size()));
    f.close();

    QProcess proc;
    proc.setProgram(QStringLiteral(AFTERGLOW_AGLOW));
    proc.setArguments({QStringLiteral("icat"), QStringLiteral("--transfer-mode"), QStringLiteral("sideband"),
                       QStringLiteral("--stdin=no"), QStringLiteral("--use-window-size"),
                       QStringLiteral("80,24,800,480"), pngPath});
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    for (const char* var : {"TMUX", "TMUX_PANE", "AFTERGLOW_SOCKET", "AFTERGLOW_PANE_ID", "AFTERGLOW_SESSION",
                            "AFTERGLOW_MEDIA_SOCKET", "AFTERGLOW_MEDIA_TOKEN"}) {
        env.remove(QLatin1String(var));
    }
    env.insert(QStringLiteral("XDG_RUNTIME_DIR"), fx.runtimeDir);
    env.insert(QStringLiteral("AFTERGLOW_MEDIA_SOCKET"), fx.server->localSocketPath());
    env.insert(QStringLiteral("AFTERGLOW_MEDIA_TOKEN"), QString::fromStdString(Media::tokenToHex(fx.paneToken)));
    proc.setProcessEnvironment(env);
    proc.start();
    ASSERT_TRUE(proc.waitForStarted(5000));
    proc.closeWriteChannel();

    QElapsedTimer timer;
    timer.start();
    while (proc.state() != QProcess::NotRunning) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        proc.waitForFinished(10);
        if (timer.elapsed() > kEventLoopDeadlineMs) {
            proc.terminate();
            if (!proc.waitForFinished(2000)) {
                proc.kill();
                proc.waitForFinished(2000);
            }
            FAIL() << "aglow icat timed out";
        }
    }
    const QByteArray stdoutBytes = proc.readAllStandardOutput();
    const QByteArray stderrBytes = proc.readAllStandardError();
    ASSERT_EQ(proc.exitCode(), 0) << stderrBytes.toStdString();

    const std::string out = stdoutBytes.toStdString();
    // Must contain OSC 24569 ; a=place and zero Kitty APC G escape sequences!
    EXPECT_NE(out.find("\x1b]24569;a=place,m="), std::string::npos) << out;
    EXPECT_EQ(out.find("\x1b_G"), std::string::npos) << out;

    fx.terminal->feed(out);
    ASSERT_EQ(fx.terminal->graphics().placements().size(), 1u);
}
#endif

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
#ifdef AFTERGLOW_MUX
    Afterglow::ProgramImages::setServerExecutable(AFTERGLOW_MUX);
#endif
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
