// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <AfterglowProto/Media.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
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

private:
    using Clock = std::chrono::steady_clock;

    bool waitFd(short events, Clock::time_point deadline, std::string& error);
    bool writeAll(const void* data, std::size_t size, Clock::time_point deadline, std::string& error);
    bool sendFrameWithFd(const std::vector<std::uint8_t>& frameBytes, int fd, Clock::time_point deadline,
                         std::string& error);
    bool readFrame(AfterglowProto::Media::Frame& out, Clock::time_point deadline, std::string& error);

    int m_fd = -1;
    int m_timeoutMs = 10000;
    std::uint32_t m_seq = 1;
    std::function<bool()> m_stop;
    AfterglowProto::Media::Capabilities m_caps;
    AfterglowProto::Media::FrameReader m_reader{false, AfterglowProto::Media::DefaultLocalMaxInlineBytes};
};

} // namespace Aglow
