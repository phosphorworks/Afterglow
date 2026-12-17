// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "MediaClient.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <limits>
#include <vector>

#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace Aglow {

namespace Media = AfterglowProto::Media;

namespace {

std::string formatServerError(const Media::Frame& frame)
{
    if (const auto err = Media::decodeError(frame.payload.data(), frame.payload.size())) {
        return err->message.empty() ? "media server rejected request" : err->message;
    }
    return "media server returned an error";
}

bool checkedAddCredit(std::uint32_t& credit, std::uint32_t delta, std::string& error)
{
    if (delta > std::numeric_limits<std::uint32_t>::max() - credit) {
        error = "media server returned invalid byte credit";
        return false;
    }
    credit += delta;
    return true;
}

} // namespace

SidebandClient::~SidebandClient()
{
    close();
}

void SidebandClient::close()
{
    if (m_fd >= 0) {
        ::close(m_fd);
        m_fd = -1;
    }
    m_pendingEvents.clear();
}

bool SidebandClient::waitFd(short events, Clock::time_point deadline, std::string& error)
{
    while (true) {
        if (m_stop && m_stop()) {
            error = "interrupted";
            return false;
        }
        const auto now = Clock::now();
        if (now >= deadline) {
            error = "timed out waiting for sideband media server";
            return false;
        }
        const auto remainMs = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
        const int sliceMs = m_stop ? int(std::min<long long>(remainMs, 100))
                                   : int(std::min<long long>(remainMs, std::numeric_limits<int>::max()));
        struct pollfd pfd{};
        pfd.fd = m_fd;
        pfd.events = events;
        const int rc = ::poll(&pfd, 1, std::max(1, sliceMs));
        if (rc < 0) {
            if (errno == EINTR) {
                continue;
            }
            error = std::string("poll failed: ") + std::strerror(errno);
            return false;
        }
        if (rc == 0) {
            continue;
        }
        if ((pfd.revents & POLLNVAL) != 0) {
            error = "sideband media socket closed";
            return false;
        }
        return true;
    }
}

bool SidebandClient::connect(const std::string& socketPath, const Media::Token& token, int timeoutMs,
                             std::string& error)
{
    close();
    m_timeoutMs = std::max(1000, timeoutMs);
    m_seq = 1;
    m_reader.reset(false);
    const Clock::time_point deadline = Clock::now() + std::chrono::milliseconds(m_timeoutMs);

    struct sockaddr_un addr{};
    if (socketPath.empty() || socketPath.size() >= sizeof(addr.sun_path)) {
        error = "sideband media socket path is invalid or too long";
        return false;
    }

    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        error = std::string("cannot create Unix socket: ") + std::strerror(errno);
        return false;
    }
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, socketPath.c_str(), socketPath.size() + 1);
    while (::connect(fd, reinterpret_cast<const struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        if (errno == EINTR) {
            if (m_stop && m_stop()) {
                error = "interrupted";
                ::close(fd);
                return false;
            }
            continue;
        }
        error = std::string("cannot connect to media socket: ") + std::strerror(errno);
        ::close(fd);
        return false;
    }
    m_fd = fd;

    if (!writeAll(Media::Preface.data(), Media::Preface.size(), deadline, error)) {
        close();
        return false;
    }
    Media::Hello hello;
    hello.protocolVersion = Media::ProtocolVersion;
    hello.paneToken = token;
    const auto helloFrame =
        Media::encodeFrame(Media::MessageType::Hello, Media::FrameFlag::None, 0, m_seq++, Media::encodeHello(hello));
    if (!writeAll(helloFrame.data(), helloFrame.size(), deadline, error)) {
        close();
        return false;
    }

    Media::Frame reply;
    if (!readFrame(reply, deadline, error)) {
        close();
        return false;
    }
    if (reply.header.type == Media::MessageType::Error) {
        error = formatServerError(reply);
        close();
        return false;
    }
    if (reply.header.type != Media::MessageType::Capabilities) {
        error = "unexpected reply to MEDIA_HELLO";
        close();
        return false;
    }
    const auto caps = Media::decodeCapabilities(reply.payload.data(), reply.payload.size());
    if (!caps || caps->protocolVersion != Media::ProtocolVersion) {
        error = "incompatible sideband media capabilities";
        close();
        return false;
    }
    m_caps = *caps;
    return true;
}

bool SidebandClient::uploadImage(Media::Codec codec, std::uint32_t widthPx, std::uint32_t heightPx,
                                 const std::uint8_t* data, std::size_t size, std::uint32_t& outImageId,
                                 std::string& error)
{
    if (m_fd < 0) {
        error = "sideband client is not connected";
        return false;
    }
    if (!data || size == 0) {
        error = "empty image payload";
        return false;
    }
    const auto failTransport = [&]() -> bool {
        close();
        return false;
    };

    const Clock::time_point openDeadline = Clock::now() + std::chrono::milliseconds(m_timeoutMs);
    Media::Open openMsg;
    openMsg.kind = Media::MediaKind::Image;
    openMsg.codec = codec;
    openMsg.flags = Media::OpenFlag::PersistOnClose;
    openMsg.widthPx = widthPx;
    openMsg.heightPx = heightPx;
    const auto openFrame =
        Media::encodeFrame(Media::MessageType::Open, Media::FrameFlag::None, 0, m_seq++, Media::encodeOpen(openMsg));
    if (!writeAll(openFrame.data(), openFrame.size(), openDeadline, error)) {
        return failTransport();
    }

    Media::Frame reply;
    if (!readFrame(reply, openDeadline, error)) {
        return failTransport();
    }
    if (reply.header.type == Media::MessageType::Error) {
        error = formatServerError(reply);
        return false;
    }
    if (reply.header.type != Media::MessageType::OpenOk) {
        error = "unexpected reply to MEDIA_OPEN";
        return failTransport();
    }
    const auto openOk = Media::decodeOpenOk(reply.payload.data(), reply.payload.size());
    if (!openOk || openOk->imageId == 0) {
        error = "invalid MEDIA_OPEN_OK payload";
        return failTransport();
    }

    const std::uint32_t streamId = openOk->streamId;
    const std::uint32_t imageId = openOk->imageId;
    std::uint32_t credit = openOk->byteCredit;

    bool sentViaMemfd = false;
    if ((m_caps.transportFlags & Media::TransportFlag::Memfd) != 0) {
        const int memfd = Media::createSealedMemfd("aglow-icat", data, size);
        if (memfd >= 0) {
            const auto slicePayload = Media::encodeMemfdSlice(Media::MemfdSlice{0, std::uint64_t(size)});
            const auto dataFrame =
                Media::encodeFrame(Media::MessageType::Data, Media::FrameFlag::HasFds, streamId, m_seq++, slicePayload);
            const Clock::time_point sendDeadline = Clock::now() + std::chrono::milliseconds(m_timeoutMs);
            const bool ok = sendFrameWithFd(dataFrame, memfd, sendDeadline, error);
            ::close(memfd);
            if (!ok) {
                return failTransport();
            }
            sentViaMemfd = true;
        }
    }

    if (!sentViaMemfd) {
        const std::size_t maxChunk = std::max<std::size_t>(1, m_caps.maxInlineBytes);
        std::size_t offset = 0;
        while (offset < size) {
            const Clock::time_point chunkDeadline = Clock::now() + std::chrono::milliseconds(m_timeoutMs);
            while (credit == 0) {
                if (!readFrame(reply, chunkDeadline, error)) {
                    return failTransport();
                }
                if (reply.header.type == Media::MessageType::Error) {
                    error = formatServerError(reply);
                    return false;
                }
                if (reply.header.type == Media::MessageType::Close) {
                    error = "media server closed the stream";
                    return failTransport();
                }
                if (reply.header.type != Media::MessageType::Ack) {
                    error = "unexpected reply while waiting for byte credit";
                    return failTransport();
                }
                const auto ack = Media::decodeAck(reply.payload.data(), reply.payload.size());
                if (!ack) {
                    error = "invalid MEDIA_ACK";
                    return failTransport();
                }
                if (!checkedAddCredit(credit, ack->byteCreditDelta, error)) {
                    return failTransport();
                }
            }
            const std::size_t chunk = std::min({size - offset, maxChunk, std::size_t(credit)});
            const auto dataFrame = Media::encodeFrame(Media::MessageType::Data, Media::FrameFlag::None, streamId,
                                                      m_seq++, data + offset, chunk);
            if (!writeAll(dataFrame.data(), dataFrame.size(), chunkDeadline, error)) {
                return failTransport();
            }
            offset += chunk;
            credit -= std::uint32_t(chunk);

            // Wait for intermediate ACK when more bytes remain or when compressed (EOF frame still to follow).
            if (offset < size || codec != Media::Codec::Rgba8) {
                if (!readFrame(reply, chunkDeadline, error)) {
                    return failTransport();
                }
                if (reply.header.type == Media::MessageType::Error) {
                    error = formatServerError(reply);
                    return false;
                }
                if (reply.header.type == Media::MessageType::Close) {
                    error = "media server closed the stream";
                    return failTransport();
                }
                if (reply.header.type != Media::MessageType::Ack) {
                    error = "expected MEDIA_ACK after inline chunk";
                    return failTransport();
                }
                const auto ack = Media::decodeAck(reply.payload.data(), reply.payload.size());
                if (!ack) {
                    error = "invalid MEDIA_ACK";
                    return failTransport();
                }
                if (!checkedAddCredit(credit, ack->byteCreditDelta, error)) {
                    return failTransport();
                }
            }
        }
        // Compressed inline streams terminate with a 0-byte MEDIA_DATA EOF frame.
        if (codec != Media::Codec::Rgba8) {
            const Clock::time_point eofDeadline = Clock::now() + std::chrono::milliseconds(m_timeoutMs);
            const auto eofFrame =
                Media::encodeFrame(Media::MessageType::Data, Media::FrameFlag::None, streamId, m_seq++, nullptr, 0);
            if (!writeAll(eofFrame.data(), eofFrame.size(), eofDeadline, error)) {
                return failTransport();
            }
        }
    }

    // Wait for final committed ACK.
    const Clock::time_point commitDeadline = Clock::now() + std::chrono::milliseconds(m_timeoutMs);
    while (true) {
        if (!readFrame(reply, commitDeadline, error)) {
            return failTransport();
        }
        if (reply.header.type == Media::MessageType::Error) {
            error = formatServerError(reply);
            return false;
        }
        if (reply.header.type == Media::MessageType::Close) {
            error = "media server closed the stream";
            return failTransport();
        }
        if (reply.header.type != Media::MessageType::Ack) {
            error = "unexpected reply while waiting for commit ACK";
            return failTransport();
        }
        const auto ack = Media::decodeAck(reply.payload.data(), reply.payload.size());
        if (!ack) {
            error = "invalid MEDIA_ACK";
            return failTransport();
        }
        if (ack->committed) {
            outImageId = imageId;
            return true;
        }
    }
}

bool SidebandClient::openVideoStream(std::uint32_t widthPx, std::uint32_t heightPx, std::uint32_t& outStreamId,
                                     std::uint32_t& outImageId, std::string& error)
{
    if (m_fd < 0) {
        error = "sideband client is not connected";
        return false;
    }
    const Clock::time_point deadline = Clock::now() + std::chrono::milliseconds(m_timeoutMs);
    Media::Open openMsg;
    openMsg.kind = Media::MediaKind::Video;
    openMsg.codec = Media::Codec::Rgba8;
    openMsg.flags = Media::OpenFlag::None;
    openMsg.widthPx = widthPx;
    openMsg.heightPx = heightPx;
    const auto openFrame =
        Media::encodeFrame(Media::MessageType::Open, Media::FrameFlag::None, 0, m_seq++, Media::encodeOpen(openMsg));
    if (!writeAll(openFrame.data(), openFrame.size(), deadline, error)) {
        close();
        return false;
    }
    Media::Frame reply;
    while (true) {
        if (!readFrame(reply, deadline, error)) {
            close();
            return false;
        }
        if (reply.header.type == Media::MessageType::Control) {
            StreamEvent ev;
            if (!decodeEvent(reply, ev, error)) {
                close();
                return false;
            }
            if (ev.kind != StreamEvent::Kind::None) {
                m_pendingEvents.push_back(std::move(ev));
            }
            continue;
        }
        if (reply.header.type == Media::MessageType::Error) {
            error = formatServerError(reply);
            return false;
        }
        if (reply.header.type != Media::MessageType::OpenOk) {
            error = "unexpected reply to MEDIA_OPEN";
            close();
            return false;
        }
        const auto openOk = Media::decodeOpenOk(reply.payload.data(), reply.payload.size());
        if (!openOk || openOk->streamId == 0 || openOk->imageId == 0) {
            error = "invalid MEDIA_OPEN_OK payload";
            close();
            return false;
        }
        outStreamId = openOk->streamId;
        outImageId = openOk->imageId;
        return true;
    }
}

bool SidebandClient::createPool(std::uint32_t poolId, int memfd, std::uint64_t sizeBytes, std::string& error)
{
    if (m_fd < 0) {
        error = "sideband client is not connected";
        return false;
    }
    if (memfd < 0 || poolId == 0 || sizeBytes == 0) {
        error = "invalid pool arguments";
        return false;
    }
    const Clock::time_point deadline = Clock::now() + std::chrono::milliseconds(m_timeoutMs);
    const std::uint32_t reqSeq = m_seq++;
    const auto payload = Media::encodePoolCreate(Media::PoolCreate{poolId, sizeBytes});
    const auto frameBytes =
        Media::encodeFrame(Media::MessageType::PoolCreate, Media::FrameFlag::HasFds, 0, reqSeq, payload);
    if (!sendFrameWithFd(frameBytes, memfd, deadline, error)) {
        close();
        return false;
    }
    Media::Frame reply;
    while (true) {
        if (!readFrame(reply, deadline, error)) {
            close();
            return false;
        }
        if (reply.header.type == Media::MessageType::Error) {
            error = formatServerError(reply);
            return false;
        }
        if (reply.header.type == Media::MessageType::Ack && reply.header.streamId == 0 && reply.header.seq == reqSeq) {
            const auto ack = Media::decodeAck(reply.payload.data(), reply.payload.size());
            if (!ack || !ack->committed) {
                error = "invalid MEDIA_ACK for MEDIA_POOL_CREATE";
                close();
                return false;
            }
            return true;
        }
        // Queue asynchronous stream ACKs, visibility updates, or close events while waiting.
        StreamEvent ev;
        if (!decodeEvent(reply, ev, error)) {
            close();
            return false;
        }
        if (ev.kind != StreamEvent::Kind::None) {
            m_pendingEvents.push_back(std::move(ev));
        }
    }
}

bool SidebandClient::destroyPool(std::uint32_t poolId, std::string& error)
{
    if (m_fd < 0) {
        error = "sideband client is not connected";
        return false;
    }
    const Clock::time_point deadline = Clock::now() + std::chrono::milliseconds(m_timeoutMs);
    const auto payload = Media::encodePoolDestroy(Media::PoolDestroy{poolId});
    const auto frameBytes =
        Media::encodeFrame(Media::MessageType::PoolDestroy, Media::FrameFlag::None, 0, m_seq++, payload);
    if (!writeAll(frameBytes.data(), frameBytes.size(), deadline, error)) {
        close();
        return false;
    }
    return true;
}

bool SidebandClient::sendVideoFrame(std::uint32_t streamId, const Media::VideoFrame& frame, std::string& error)
{
    if (m_fd < 0) {
        error = "sideband client is not connected";
        return false;
    }
    const Clock::time_point deadline = Clock::now() + std::chrono::milliseconds(m_timeoutMs);
    const auto payload = Media::encodeVideoFrame(frame);
    const auto frameBytes =
        Media::encodeFrame(Media::MessageType::Frame, Media::FrameFlag::None, streamId, m_seq++, payload);
    if (!writeAll(frameBytes.data(), frameBytes.size(), deadline, error)) {
        close();
        return false;
    }
    return true;
}

bool SidebandClient::closeStream(std::uint32_t streamId, Media::CloseReason reason, std::string& error)
{
    if (m_fd < 0) {
        return true;
    }
    const Clock::time_point deadline = Clock::now() + std::chrono::milliseconds(m_timeoutMs);
    const auto payload = Media::encodeClose(Media::Close{reason});
    const auto frameBytes =
        Media::encodeFrame(Media::MessageType::Close, Media::FrameFlag::None, streamId, m_seq++, payload);
    if (!writeAll(frameBytes.data(), frameBytes.size(), deadline, error)) {
        close();
        return false;
    }
    return true;
}

bool SidebandClient::decodeEvent(const Media::Frame& frame, StreamEvent& out, std::string& error)
{
    out = {};
    out.streamId = frame.header.streamId;
    switch (frame.header.type) {
    case Media::MessageType::Ack: {
        const auto ack = Media::decodeAck(frame.payload.data(), frame.payload.size());
        if (!ack) {
            error = "invalid MEDIA_ACK";
            return false;
        }
        if (ack->releasedFrameId) {
            out.kind = StreamEvent::Kind::FrameReleased;
            out.releasedFrameId = *ack->releasedFrameId;
        }
        return true;
    }
    case Media::MessageType::Control: {
        const auto ctrl = Media::decodeControl(frame.payload.data(), frame.payload.size());
        if (!ctrl) {
            error = "invalid MEDIA_CONTROL";
            return false;
        }
        if (ctrl->kind == Media::ControlKind::Visibility) {
            out.kind = StreamEvent::Kind::VisibilityChanged;
            out.visible = (ctrl->value == std::uint32_t(Media::VisibilityState::Visible));
        }
        return true;
    }
    case Media::MessageType::Close:
        out.kind = StreamEvent::Kind::StreamClosed;
        return true;
    case Media::MessageType::Error:
        out.kind = StreamEvent::Kind::ServerError;
        out.errorMessage = formatServerError(frame);
        return true;
    default:
        return true;
    }
}

bool SidebandClient::pollEvent(int timeoutMs, StreamEvent& out, std::string& error)
{
    out = {};
    if (!m_pendingEvents.empty()) {
        out = std::move(m_pendingEvents.front());
        m_pendingEvents.pop_front();
        return true;
    }
    if (m_fd < 0) {
        error = "sideband client is not connected";
        return false;
    }

    const Clock::time_point deadline = Clock::now() + std::chrono::milliseconds(std::max(0, timeoutMs));
    Media::Frame frame;
    while (true) {
        const auto status = m_reader.next(frame);
        if (status == Media::FrameReader::Status::FrameReady) {
            if (!decodeEvent(frame, out, error)) {
                close();
                return false;
            }
            if (out.kind != StreamEvent::Kind::None) {
                return true;
            }
            continue;
        }
        if (status == Media::FrameReader::Status::ProtocolError) {
            error = "malformed frame from media server";
            close();
            return false;
        }

        if (m_stop && m_stop()) {
            return true;
        }
        const auto now = Clock::now();
        int waitMs = 0;
        if (timeoutMs > 0) {
            if (now >= deadline) {
                return true;
            }
            const auto rem = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
            const long long bounded = m_stop ? std::min<long long>(rem, 50) : rem;
            waitMs = int(std::max<long long>(1, bounded));
        }

        struct pollfd pfd{};
        pfd.fd = m_fd;
        pfd.events = POLLIN;
        const int rc = ::poll(&pfd, 1, waitMs);
        if (rc < 0) {
            if (errno == EINTR) {
                if (timeoutMs <= 0) {
                    return true;
                }
                continue;
            }
            error = std::string("poll failed: ") + std::strerror(errno);
            close();
            return false;
        }
        if (rc == 0) {
            if (timeoutMs <= 0) {
                return true;
            }
            continue;
        }
        if ((pfd.revents & POLLNVAL) != 0) {
            error = "sideband media socket closed";
            close();
            return false;
        }
        std::array<std::uint8_t, 4096> buf{};
        const ssize_t n = ::recv(m_fd, buf.data(), buf.size(), MSG_DONTWAIT);
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                if (timeoutMs <= 0) {
                    return true;
                }
                continue;
            }
            error = std::string("read from media socket failed: ") + std::strerror(errno);
            close();
            return false;
        }
        if (n == 0) {
            out.kind = StreamEvent::Kind::StreamClosed;
            close();
            return true;
        }
        m_reader.feed(buf.data(), std::size_t(n));
    }
}

bool SidebandClient::writeAll(const void* data, std::size_t size, Clock::time_point deadline, std::string& error)
{
    const auto* ptr = static_cast<const std::uint8_t*>(data);
    std::size_t written = 0;
    while (written < size) {
        if (!waitFd(POLLOUT, deadline, error)) {
            return false;
        }
        int flags = 0;
#ifdef MSG_NOSIGNAL
        flags |= MSG_NOSIGNAL;
#endif
        const ssize_t n = ::send(m_fd, ptr + written, size - written, flags);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            error = std::string("write to media socket failed: ") + std::strerror(errno);
            return false;
        }
        if (n == 0) {
            error = "media socket closed while writing";
            return false;
        }
        written += std::size_t(n);
    }
    return true;
}

bool SidebandClient::sendFrameWithFd(const std::vector<std::uint8_t>& frameBytes, int fd, Clock::time_point deadline,
                                     std::string& error)
{
    if (frameBytes.empty()) {
        error = "empty frame";
        return false;
    }
    if (!waitFd(POLLOUT, deadline, error)) {
        return false;
    }
    struct iovec iov{};
    iov.iov_base = const_cast<std::uint8_t*>(frameBytes.data());
    iov.iov_len = frameBytes.size();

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
    std::memcpy(CMSG_DATA(cmsg), &fd, sizeof(int));

    int flags = 0;
#ifdef MSG_NOSIGNAL
    flags |= MSG_NOSIGNAL;
#endif
    ssize_t sent = -1;
    while (true) {
        sent = ::sendmsg(m_fd, &msg, flags);
        if (sent < 0 && errno == EINTR) {
            if (m_stop && m_stop()) {
                error = "interrupted";
                return false;
            }
            continue;
        }
        break;
    }
    if (sent < 0) {
        error = std::string("sendmsg(SCM_RIGHTS) failed: ") + std::strerror(errno);
        return false;
    }
    if (sent == 0) {
        error = "media socket closed while sending file descriptor";
        return false;
    }
    if (std::size_t(sent) < frameBytes.size()) {
        return writeAll(frameBytes.data() + sent, frameBytes.size() - std::size_t(sent), deadline, error);
    }
    return true;
}

bool SidebandClient::readFrame(Media::Frame& out, Clock::time_point deadline, std::string& error)
{
    while (true) {
        const auto status = m_reader.next(out);
        if (status == Media::FrameReader::Status::FrameReady) {
            return true;
        }
        if (status == Media::FrameReader::Status::ProtocolError) {
            error = "malformed frame from media server";
            return false;
        }
        if (!waitFd(POLLIN, deadline, error)) {
            return false;
        }
        std::array<std::uint8_t, 4096> buf{};
        const ssize_t n = ::recv(m_fd, buf.data(), buf.size(), 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            error = std::string("read from media socket failed: ") + std::strerror(errno);
            return false;
        }
        if (n == 0) {
            error = "media server closed the connection";
            return false;
        }
        m_reader.feed(buf.data(), std::size_t(n));
    }
}

} // namespace Aglow
