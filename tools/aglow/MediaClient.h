// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <AfterglowProto/Media.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace Aglow {

/// Blocking POSIX client for Afterglow's `afterglow.media.v1` sideband media
/// socket. Uses sealed memfd + SCM_RIGHTS locally when advertised, and bounded
/// inline chunks honoring byte credit over forwarded SSH sockets.
class SidebandClient
{
public:
    SidebandClient() = default;
    ~SidebandClient();
    SidebandClient(const SidebandClient&) = delete;
    SidebandClient& operator=(const SidebandClient&) = delete;

    /// Installs an optional predicate checked between polls (e.g. Ctrl+C).
    void setStopCheck(std::function<bool()> stop)
    {
        m_stop = std::move(stop);
    }

    /// Connects to @p socketPath, sends the preface and MEDIA_HELLO with
    /// @p token, and reads MEDIA_CAPABILITIES.
    bool connect(const std::string& socketPath, const AfterglowProto::Media::Token& token, int timeoutMs,
                 std::string& error);

    void close();
    bool isOpen() const noexcept
    {
        return m_fd >= 0;
    }

    const AfterglowProto::Media::Capabilities& capabilities() const noexcept
    {
        return m_caps;
    }

    /// Uploads one image (PNG, JPEG, WebP, or raw RGBA8), waits for
    /// MEDIA_ACK(committed=true), and returns the server-allocated @p outImageId.
    bool uploadImage(AfterglowProto::Media::Codec codec, std::uint32_t widthPx, std::uint32_t heightPx,
                     const std::uint8_t* data, std::size_t size, std::uint32_t& outImageId, std::string& error);

    struct StreamEvent
    {
        enum class Kind {
            None,
            FrameReleased,
            VisibilityChanged,
            StreamClosed,
            ServerError,
        };
        Kind kind = Kind::None;
        std::uint32_t streamId = 0;
        std::uint64_t releasedFrameId = 0;
        bool visible = true;
        std::string errorMessage;
    };

    /// Opens a live local RGBA8 video stream and returns server-allocated
    /// @p outStreamId and @p outImageId.
    bool openVideoStream(std::uint32_t widthPx, std::uint32_t heightPx, std::uint32_t& outStreamId,
                         std::uint32_t& outImageId, std::string& error);
    /// Registers a reusable memfd pool (sealed F_SEAL_SHRINK | F_SEAL_SEAL) and
    /// waits for MEDIA_ACK(committed=true).
    bool createPool(std::uint32_t poolId, int memfd, std::uint64_t sizeBytes, std::string& error);
    /// Destroys a previously registered pool.
    bool destroyPool(std::uint32_t poolId, std::string& error);
    /// Presents one raw frame inside a registered pool on @p streamId.
    bool sendVideoFrame(std::uint32_t streamId, const AfterglowProto::Media::VideoFrame& frame, std::string& error);
    /// Closes @p streamId.
    bool closeStream(std::uint32_t streamId, AfterglowProto::Media::CloseReason reason, std::string& error);
    /// Polls for the next server event (frame release ACK, visibility change,
    /// stream close, or server error) for up to @p timeoutMs (0 = non-blocking).
    bool pollEvent(int timeoutMs, StreamEvent& out, std::string& error);

private:
    using Clock = std::chrono::steady_clock;

    bool waitFd(short events, Clock::time_point deadline, std::string& error);
    bool writeAll(const void* data, std::size_t size, Clock::time_point deadline, std::string& error);
    bool sendFrameWithFd(const std::vector<std::uint8_t>& frameBytes, int fd, Clock::time_point deadline,
                         std::string& error);
    bool readFrame(AfterglowProto::Media::Frame& out, Clock::time_point deadline, std::string& error);
    bool decodeEvent(const AfterglowProto::Media::Frame& frame, StreamEvent& out, std::string& error);

    int m_fd = -1;
    int m_timeoutMs = 10000;
    std::uint32_t m_seq = 1;
    std::function<bool()> m_stop;
    AfterglowProto::Media::Capabilities m_caps;
    AfterglowProto::Media::FrameReader m_reader{false, AfterglowProto::Media::DefaultLocalMaxInlineBytes};
    std::deque<StreamEvent> m_pendingEvents;
};

} // namespace Aglow
