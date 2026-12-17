// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <AfterglowProto/Hex.h>
#include <AfterglowProto/Media.h>
#include <AfterglowProto/Text.h>

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cstring>
#include <limits>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace AfterglowProto::Media {

namespace {

constexpr std::string_view OscPrefix = "24569;";
constexpr std::string_view MediaQueryPayload = "q=media";
constexpr std::string_view MediaKey = "media=";
constexpr std::string_view TokKey = ",tok=";
constexpr std::string_view MediaErrorKey = "merror=";

constexpr std::string_view DiscoveryErrorNames[] = {"off", "forward", "length"};
static_assert(std::size(DiscoveryErrorNames) == std::size_t(DiscoveryError::Length) + 1);

constexpr int MaxGridCells = 16384;

void writeU16Le(std::uint8_t* dst, std::uint16_t v) noexcept
{
    dst[0] = std::uint8_t(v & 0xffu);
    dst[1] = std::uint8_t((v >> 8) & 0xffu);
}

void writeU32Le(std::uint8_t* dst, std::uint32_t v) noexcept
{
    dst[0] = std::uint8_t(v & 0xffu);
    dst[1] = std::uint8_t((v >> 8) & 0xffu);
    dst[2] = std::uint8_t((v >> 16) & 0xffu);
    dst[3] = std::uint8_t((v >> 24) & 0xffu);
}

void writeU64Le(std::uint8_t* dst, std::uint64_t v) noexcept
{
    writeU32Le(dst, std::uint32_t(v & 0xffffffffu));
    writeU32Le(dst + 4, std::uint32_t((v >> 32) & 0xffffffffu));
}

std::uint16_t readU16Le(const std::uint8_t* src) noexcept
{
    return std::uint16_t(src[0]) | (std::uint16_t(src[1]) << 8);
}

std::uint32_t readU32Le(const std::uint8_t* src) noexcept
{
    return std::uint32_t(src[0]) | (std::uint32_t(src[1]) << 8) | (std::uint32_t(src[2]) << 16)
        | (std::uint32_t(src[3]) << 24);
}

std::uint64_t readU64Le(const std::uint8_t* src) noexcept
{
    return std::uint64_t(readU32Le(src)) | (std::uint64_t(readU32Le(src + 4)) << 32);
}

bool validMessageType(std::uint8_t raw) noexcept
{
    return raw >= std::uint8_t(MessageType::Hello) && raw <= std::uint8_t(MessageType::Control);
}

bool validMediaKind(std::uint8_t raw) noexcept
{
    return raw == std::uint8_t(MediaKind::Image) || raw == std::uint8_t(MediaKind::Video);
}

bool validControlKind(std::uint8_t raw) noexcept
{
    return raw == std::uint8_t(ControlKind::Visibility);
}

bool validCodec(std::uint8_t raw) noexcept
{
    return raw >= std::uint8_t(Codec::Rgba8) && raw <= std::uint8_t(Codec::Webp);
}

bool validCloseReason(std::uint8_t raw) noexcept
{
    return raw <= std::uint8_t(CloseReason::Error);
}

bool validErrorCode(std::uint16_t raw) noexcept
{
    return raw >= std::uint16_t(ErrorCode::Einval) && raw <= std::uint16_t(ErrorCode::Edecode);
}

int hexNibble(char c) noexcept
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return 10 + (c - 'a');
    }
    return -1;
}

template<typename T>
bool parseNumber(std::string_view s, T& out) noexcept
{
    if (s.empty()) {
        return false;
    }
    const char* begin = s.data();
    const char* end = begin + s.size();
    const auto res = std::from_chars(begin, end, out);
    return res.ec == std::errc{} && res.ptr == end;
}

} // namespace

std::array<std::uint8_t, HeaderBytes> encodeHeader(const Header& header)
{
    std::array<std::uint8_t, HeaderBytes> out{};
    out[0] = std::uint8_t(header.type);
    out[1] = header.flags;
    writeU16Le(out.data() + 2, header.reserved);
    writeU32Le(out.data() + 4, header.streamId);
    writeU32Le(out.data() + 8, header.payloadLen);
    writeU32Le(out.data() + 12, header.seq);
    return out;
}

std::optional<Header> decodeHeader(const std::uint8_t* bytes, std::size_t size, std::size_t maxPayloadBytes)
{
    if (!bytes || size < HeaderBytes) {
        return std::nullopt;
    }
    const std::uint8_t rawType = bytes[0];
    const std::uint8_t flags = bytes[1];
    const std::uint16_t reserved = readU16Le(bytes + 2);
    if (!validMessageType(rawType) || (flags & ~FrameFlag::ValidMask) != 0 || reserved != 0) {
        return std::nullopt;
    }
    const std::uint32_t streamId = readU32Le(bytes + 4);
    const std::uint32_t payloadLen = readU32Le(bytes + 8);
    const std::uint32_t seq = readU32Le(bytes + 12);
    if (payloadLen > maxPayloadBytes) {
        return std::nullopt;
    }
    return Header{MessageType(rawType), flags, reserved, streamId, payloadLen, seq};
}

std::vector<std::uint8_t> encodeHello(const Hello& msg)
{
    std::vector<std::uint8_t> out(4 + TokenBytes);
    writeU32Le(out.data(), msg.protocolVersion);
    std::memcpy(out.data() + 4, msg.paneToken.data(), TokenBytes);
    return out;
}

std::optional<Hello> decodeHello(const std::uint8_t* bytes, std::size_t size)
{
    if (!bytes || size != 4 + TokenBytes) {
        return std::nullopt;
    }
    Hello out;
    out.protocolVersion = readU32Le(bytes);
    std::memcpy(out.paneToken.data(), bytes + 4, TokenBytes);
    return out;
}

std::vector<std::uint8_t> encodeCapabilities(const Capabilities& msg)
{
    std::vector<std::uint8_t> out(24);
    writeU32Le(out.data() + 0, msg.protocolVersion);
    writeU32Le(out.data() + 4, msg.transportFlags);
    writeU32Le(out.data() + 8, msg.maxInlineBytes);
    writeU32Le(out.data() + 12, msg.maxDimPx);
    writeU32Le(out.data() + 16, msg.supportedCodecs);
    writeU16Le(out.data() + 20, msg.cellWidthPx);
    writeU16Le(out.data() + 22, msg.cellHeightPx);
    return out;
}

std::optional<Capabilities> decodeCapabilities(const std::uint8_t* bytes, std::size_t size)
{
    if (!bytes || size != 24) {
        return std::nullopt;
    }
    Capabilities out;
    out.protocolVersion = readU32Le(bytes + 0);
    out.transportFlags = readU32Le(bytes + 4);
    out.maxInlineBytes = readU32Le(bytes + 8);
    out.maxDimPx = readU32Le(bytes + 12);
    out.supportedCodecs = readU32Le(bytes + 16);
    out.cellWidthPx = readU16Le(bytes + 20);
    out.cellHeightPx = readU16Le(bytes + 22);
    if ((out.transportFlags & ~TransportFlag::ValidMask) != 0) {
        return std::nullopt;
    }
    return out;
}

std::vector<std::uint8_t> encodeOpen(const Open& msg)
{
    std::vector<std::uint8_t> out(12);
    out[0] = std::uint8_t(msg.kind);
    out[1] = std::uint8_t(msg.codec);
    writeU16Le(out.data() + 2, msg.flags);
    writeU32Le(out.data() + 4, msg.widthPx);
    writeU32Le(out.data() + 8, msg.heightPx);
    return out;
}

std::optional<Open> decodeOpen(const std::uint8_t* bytes, std::size_t size)
{
    if (!bytes || size != 12) {
        return std::nullopt;
    }
    const std::uint8_t kind = bytes[0];
    const std::uint8_t codec = bytes[1];
    const std::uint16_t flags = readU16Le(bytes + 2);
    if (!validMediaKind(kind) || !validCodec(codec) || (flags & ~OpenFlag::ValidMask) != 0) {
        return std::nullopt;
    }
    Open out;
    out.kind = MediaKind(kind);
    out.codec = Codec(codec);
    out.flags = flags;
    out.widthPx = readU32Le(bytes + 4);
    out.heightPx = readU32Le(bytes + 8);
    return out;
}

std::vector<std::uint8_t> encodeOpenOk(const OpenOk& msg)
{
    std::vector<std::uint8_t> out(12);
    writeU32Le(out.data() + 0, msg.streamId);
    writeU32Le(out.data() + 4, msg.imageId);
    writeU32Le(out.data() + 8, msg.byteCredit);
    return out;
}

std::optional<OpenOk> decodeOpenOk(const std::uint8_t* bytes, std::size_t size)
{
    if (!bytes || size != 12) {
        return std::nullopt;
    }
    OpenOk out;
    out.streamId = readU32Le(bytes + 0);
    out.imageId = readU32Le(bytes + 4);
    out.byteCredit = readU32Le(bytes + 8);
    if (out.imageId == 0) {
        return std::nullopt;
    }
    return out;
}

std::vector<std::uint8_t> encodeMemfdSlice(const MemfdSlice& msg)
{
    std::vector<std::uint8_t> out(16);
    writeU64Le(out.data() + 0, msg.offset);
    writeU64Le(out.data() + 8, msg.length);
    return out;
}

std::optional<MemfdSlice> decodeMemfdSlice(const std::uint8_t* bytes, std::size_t size)
{
    if (!bytes || size != 16) {
        return std::nullopt;
    }
    return MemfdSlice{readU64Le(bytes + 0), readU64Le(bytes + 8)};
}

std::vector<std::uint8_t> encodeAck(const Ack& msg)
{
    const bool hasReleased = msg.releasedFrameId.has_value();
    std::vector<std::uint8_t> out(hasReleased ? 16 : 8, 0);
    writeU32Le(out.data() + 0, msg.byteCreditDelta);
    out[4] = msg.committed ? 1u : 0u;
    if (hasReleased) {
        out[5] = 1u;
        writeU64Le(out.data() + 8, *msg.releasedFrameId);
    }
    return out;
}

std::optional<Ack> decodeAck(const std::uint8_t* bytes, std::size_t size)
{
    if (!bytes || (size != 8 && size != 16)) {
        return std::nullopt;
    }
    if (bytes[4] > 1u || bytes[6] != 0u || bytes[7] != 0u) {
        return std::nullopt;
    }
    if (size == 8) {
        if (bytes[5] != 0u) {
            return std::nullopt;
        }
        return Ack{readU32Le(bytes + 0), bytes[4] == 1u, std::nullopt};
    }
    if (bytes[5] != 1u) {
        return std::nullopt;
    }
    const std::uint64_t releasedFrameId = readU64Le(bytes + 8);
    if (releasedFrameId == 0) {
        return std::nullopt;
    }
    return Ack{readU32Le(bytes + 0), bytes[4] == 1u, releasedFrameId};
}

std::vector<std::uint8_t> encodeClose(const Close& msg)
{
    std::vector<std::uint8_t> out(4, 0);
    out[0] = std::uint8_t(msg.reason);
    return out;
}

std::optional<Close> decodeClose(const std::uint8_t* bytes, std::size_t size)
{
    if (!bytes || size != 4) {
        return std::nullopt;
    }
    if (!validCloseReason(bytes[0]) || bytes[1] != 0u || bytes[2] != 0u || bytes[3] != 0u) {
        return std::nullopt;
    }
    return Close{CloseReason(bytes[0])};
}

std::vector<std::uint8_t> encodeError(const ErrorMessage& msg)
{
    std::size_t len = std::min(msg.message.size(), MaxErrorMessageBytes);
    if (len < msg.message.size()) {
        // Never split a multi-byte UTF-8 sequence across the truncation boundary.
        while (len > 0 && (std::uint8_t(msg.message[len]) & 0xC0u) == 0x80u) {
            --len;
        }
    }
    std::vector<std::uint8_t> out(8 + len);
    writeU32Le(out.data() + 0, msg.refSeq);
    writeU16Le(out.data() + 4, std::uint16_t(msg.code));
    writeU16Le(out.data() + 6, std::uint16_t(len));
    if (len > 0) {
        std::memcpy(out.data() + 8, msg.message.data(), len);
    }
    return out;
}

std::optional<ErrorMessage> decodeError(const std::uint8_t* bytes, std::size_t size)
{
    if (!bytes || size < 8) {
        return std::nullopt;
    }
    const std::uint32_t refSeq = readU32Le(bytes + 0);
    const std::uint16_t rawCode = readU16Le(bytes + 4);
    const std::uint16_t msgLen = readU16Le(bytes + 6);
    if (!validErrorCode(rawCode) || msgLen > MaxErrorMessageBytes || size != 8u + msgLen) {
        return std::nullopt;
    }
    std::string text(reinterpret_cast<const char*>(bytes + 8), msgLen);
    if (!text.empty() && !isCleanText(text)) {
        return std::nullopt;
    }
    return ErrorMessage{refSeq, ErrorCode(rawCode), std::move(text)};
}

std::vector<std::uint8_t> encodePoolCreate(const PoolCreate& msg)
{
    std::vector<std::uint8_t> out(12);
    writeU32Le(out.data() + 0, msg.poolId);
    writeU64Le(out.data() + 4, msg.sizeBytes);
    return out;
}

std::optional<PoolCreate> decodePoolCreate(const std::uint8_t* bytes, std::size_t size)
{
    if (!bytes || size != 12) {
        return std::nullopt;
    }
    PoolCreate out;
    out.poolId = readU32Le(bytes + 0);
    out.sizeBytes = readU64Le(bytes + 4);
    if (out.poolId == 0 || out.sizeBytes == 0) {
        return std::nullopt;
    }
    return out;
}

std::vector<std::uint8_t> encodePoolDestroy(const PoolDestroy& msg)
{
    std::vector<std::uint8_t> out(4);
    writeU32Le(out.data() + 0, msg.poolId);
    return out;
}

std::optional<PoolDestroy> decodePoolDestroy(const std::uint8_t* bytes, std::size_t size)
{
    if (!bytes || size != 4) {
        return std::nullopt;
    }
    const std::uint32_t poolId = readU32Le(bytes + 0);
    if (poolId == 0) {
        return std::nullopt;
    }
    return PoolDestroy{poolId};
}

std::vector<std::uint8_t> encodeVideoFrame(const VideoFrame& msg)
{
    std::vector<std::uint8_t> out(36);
    writeU32Le(out.data() + 0, msg.poolId);
    writeU64Le(out.data() + 4, msg.offset);
    writeU32Le(out.data() + 12, msg.stride);
    writeU32Le(out.data() + 16, msg.size);
    writeU64Le(out.data() + 20, msg.frameId);
    writeU64Le(out.data() + 28, msg.ptsNs);
    return out;
}

std::optional<VideoFrame> decodeVideoFrame(const std::uint8_t* bytes, std::size_t size)
{
    if (!bytes || size != 36) {
        return std::nullopt;
    }
    VideoFrame out;
    out.poolId = readU32Le(bytes + 0);
    out.offset = readU64Le(bytes + 4);
    out.stride = readU32Le(bytes + 12);
    out.size = readU32Le(bytes + 16);
    out.frameId = readU64Le(bytes + 20);
    out.ptsNs = readU64Le(bytes + 28);
    if (out.poolId == 0 || out.stride == 0 || out.size == 0 || out.frameId == 0) {
        return std::nullopt;
    }
    return out;
}

std::vector<std::uint8_t> encodeControl(const ControlMessage& msg)
{
    std::vector<std::uint8_t> out(8, 0);
    out[0] = std::uint8_t(msg.kind);
    writeU32Le(out.data() + 4, msg.value);
    return out;
}

std::optional<ControlMessage> decodeControl(const std::uint8_t* bytes, std::size_t size)
{
    if (!bytes || size != 8) {
        return std::nullopt;
    }
    if (!validControlKind(bytes[0]) || bytes[1] != 0u || bytes[2] != 0u || bytes[3] != 0u) {
        return std::nullopt;
    }
    const auto kind = ControlKind(bytes[0]);
    const std::uint32_t value = readU32Le(bytes + 4);
    if (kind == ControlKind::Visibility && value > std::uint32_t(VisibilityState::Visible)) {
        return std::nullopt;
    }
    return ControlMessage{kind, value};
}

std::vector<std::uint8_t> encodeFrame(MessageType type, std::uint8_t flags, std::uint32_t streamId, std::uint32_t seq,
                                      const std::uint8_t* payload, std::size_t payloadLen)
{
    if (payloadLen > std::numeric_limits<std::uint32_t>::max() || (payloadLen > 0 && !payload)) {
        return {};
    }
    const auto hdr = encodeHeader(Header{type, flags, 0, streamId, std::uint32_t(payloadLen), seq});
    std::vector<std::uint8_t> out(HeaderBytes + payloadLen);
    std::memcpy(out.data(), hdr.data(), HeaderBytes);
    if (payloadLen > 0) {
        std::memcpy(out.data() + HeaderBytes, payload, payloadLen);
    }
    return out;
}

std::vector<std::uint8_t> encodeFrame(MessageType type, std::uint8_t flags, std::uint32_t streamId, std::uint32_t seq,
                                      const std::vector<std::uint8_t>& payload)
{
    return encodeFrame(type, flags, streamId, seq, payload.data(), payload.size());
}

FrameReader::FrameReader(bool expectPreface, std::size_t maxPayloadBytes)
    : m_maxPayload(maxPayloadBytes)
    , m_needPreface(expectPreface)
{
}

void FrameReader::feed(const std::uint8_t* data, std::size_t size)
{
    if (!data || size == 0 || m_failed) {
        return;
    }
    if (m_offset > 0 && m_offset == m_buf.size()) {
        m_buf.clear();
        m_offset = 0;
    } else if (m_offset >= 4096) {
        m_buf.erase(m_buf.begin(), m_buf.begin() + std::ptrdiff_t(m_offset));
        m_offset = 0;
    }
    m_buf.insert(m_buf.end(), data, data + size);
}

FrameReader::Status FrameReader::next(Frame& out)
{
    if (m_failed) {
        return Status::ProtocolError;
    }
    if (m_needPreface) {
        const std::size_t avail = m_buf.size() - m_offset;
        if (avail < Preface.size()) {
            return Status::NeedMore;
        }
        if (std::memcmp(m_buf.data() + m_offset, Preface.data(), Preface.size()) != 0) {
            m_failed = true;
            return Status::ProtocolError;
        }
        m_offset += Preface.size();
        m_needPreface = false;
    }
    if (!m_header) {
        const std::size_t avail = m_buf.size() - m_offset;
        if (avail < HeaderBytes) {
            return Status::NeedMore;
        }
        auto hdr = decodeHeader(m_buf.data() + m_offset, HeaderBytes, m_maxPayload);
        if (!hdr) {
            m_failed = true;
            return Status::ProtocolError;
        }
        m_offset += HeaderBytes;
        m_header = *hdr;
    }
    const std::size_t avail = m_buf.size() - m_offset;
    if (avail < m_header->payloadLen) {
        return Status::NeedMore;
    }
    out.header = *m_header;
    out.payload.assign(m_buf.begin() + std::ptrdiff_t(m_offset),
                       m_buf.begin() + std::ptrdiff_t(m_offset + m_header->payloadLen));
    m_offset += m_header->payloadLen;
    m_header.reset();
    if (m_offset == m_buf.size()) {
        m_buf.clear();
        m_offset = 0;
    }
    return Status::FrameReady;
}

void FrameReader::reset(bool expectPreface)
{
    m_buf.clear();
    m_offset = 0;
    m_needPreface = expectPreface;
    m_failed = false;
    m_header.reset();
}

bool validTokenHex(std::string_view hex) noexcept
{
    if (hex.size() != TokenHexChars) {
        return false;
    }
    for (const char c : hex) {
        const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        if (!ok) {
            return false;
        }
    }
    return true;
}

std::string tokenToHex(const Token& token)
{
    return toHex(std::string_view(reinterpret_cast<const char*>(token.data()), token.size()));
}

std::optional<Token> tokenFromHex(std::string_view hex)
{
    if (!validTokenHex(hex)) {
        return std::nullopt;
    }
    Token out{};
    for (std::size_t i = 0; i < TokenBytes; ++i) {
        const int hi = hexNibble(hex[i * 2]);
        const int lo = hexNibble(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) {
            return std::nullopt;
        }
        out[i] = std::uint8_t((hi << 4) | lo);
    }
    return out;
}

bool checkedBufferBounds(std::uint64_t fileSize, std::uint64_t offset, std::uint64_t stride, std::uint64_t height,
                         std::uint64_t* outEnd) noexcept
{
    if (offset > fileSize) {
        return false;
    }
    if (height > 0 && stride > std::numeric_limits<std::uint64_t>::max() / height) {
        return false;
    }
    const std::uint64_t span = stride * height;
    if (span > fileSize - offset) {
        return false;
    }
    if (outEnd) {
        *outEnd = offset + span;
    }
    return true;
}

int createSealedMemfd(std::string_view name, const void* data, std::size_t size)
{
#if defined(MFD_CLOEXEC) && defined(MFD_ALLOW_SEALING) && defined(F_ADD_SEALS)
    if (size > 0 && !data) {
        return -1;
    }
    std::string label(name.empty() ? "afterglow-media" : name);
    const int fd = ::memfd_create(label.c_str(), MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) {
        return -1;
    }
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    std::size_t written = 0;
    while (written < size) {
        const ssize_t n = ::write(fd, bytes + written, size - written);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) {
                continue;
            }
            ::close(fd);
            return -1;
        }
        written += std::size_t(n);
    }
    if (::lseek(fd, 0, SEEK_SET) != 0) {
        ::close(fd);
        return -1;
    }
    const int seals = F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL;
    if (::fcntl(fd, F_ADD_SEALS, seals) != 0) {
        ::close(fd);
        return -1;
    }
    return fd;
#else
    (void)name;
    (void)data;
    (void)size;
    return -1;
#endif
}

bool verifyImmutableSealedMemfd(int fd, std::uint64_t* outSize)
{
#if defined(F_GET_SEALS) && defined(F_SEAL_SHRINK) && defined(F_SEAL_GROW) && defined(F_SEAL_WRITE)                    \
    && defined(F_SEAL_SEAL)
    if (fd < 0) {
        return false;
    }
    const int required = F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL;
    const int seals = ::fcntl(fd, F_GET_SEALS);
    if (seals < 0 || (seals & required) != required) {
        return false;
    }
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0) {
        return false;
    }
    if (outSize) {
        *outSize = std::uint64_t(st.st_size);
    }
    return true;
#else
    (void)fd;
    (void)outSize;
    return false;
#endif
}

int createReusablePoolMemfd(std::string_view name, std::size_t size)
{
#if defined(MFD_CLOEXEC) && defined(MFD_ALLOW_SEALING) && defined(F_ADD_SEALS)
    if (size == 0 || size > std::uint64_t(std::numeric_limits<off_t>::max())) {
        return -1;
    }
    std::string label(name.empty() ? "afterglow-media-pool" : name);
    const int fd = ::memfd_create(label.c_str(), MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) {
        return -1;
    }
    while (::ftruncate(fd, off_t(size)) != 0) {
        if (errno == EINTR) {
            continue;
        }
        ::close(fd);
        return -1;
    }
    const int seals = F_SEAL_SHRINK | F_SEAL_SEAL;
    if (::fcntl(fd, F_ADD_SEALS, seals) != 0) {
        ::close(fd);
        return -1;
    }
    return fd;
#else
    (void)name;
    (void)size;
    return -1;
#endif
}

bool verifyReusablePoolMemfd(int fd, std::uint64_t* outSize)
{
#if defined(F_GET_SEALS) && defined(F_SEAL_SHRINK) && defined(F_SEAL_SEAL)
    if (fd < 0) {
        return false;
    }
    const int required = F_SEAL_SHRINK | F_SEAL_SEAL;
    const int seals = ::fcntl(fd, F_GET_SEALS);
    if (seals < 0 || (seals & required) != required) {
        return false;
    }
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0) {
        return false;
    }
    if (outSize) {
        *outSize = std::uint64_t(st.st_size);
    }
    return true;
#else
    (void)fd;
    (void)outSize;
    return false;
#endif
}

std::string_view discoveryErrorName(DiscoveryError error)
{
    return DiscoveryErrorNames[std::size_t(error)];
}

std::optional<DiscoveryError> discoveryErrorFromName(std::string_view name)
{
    for (std::size_t i = 0; i < std::size(DiscoveryErrorNames); ++i) {
        if (DiscoveryErrorNames[i] == name) {
            return DiscoveryError(i);
        }
    }
    return std::nullopt;
}

std::string query()
{
    return "\x1b]" + std::string(OscPrefix) + std::string(MediaQueryPayload) + "\x1b\\";
}

bool isQuery(std::string_view payload)
{
    return payload == MediaQueryPayload;
}

std::string reply(const DiscoveryAnswer& answer, bool bel)
{
    std::string out = "\x1b]" + std::string(OscPrefix);
    const bool valid =
        Remote::validPath(answer.path) && validTokenHex(answer.token) && answer.path.find(',') == std::string::npos;
    if (valid) {
        out += MediaKey;
        out += answer.path;
        out += TokKey;
        out += answer.token;
    } else {
        out += MediaErrorKey;
        const bool hasBadPath = !answer.path.empty() || !answer.token.empty();
        out += discoveryErrorName(hasBadPath ? DiscoveryError::Off : answer.error);
    }
    out += bel ? "\x07" : "\x1b\\";
    return out;
}

std::optional<DiscoveryAnswer> parseReply(std::string_view payload)
{
    if (payload.starts_with(MediaKey)) {
        const std::string_view rest = payload.substr(MediaKey.size());
        const std::size_t sep = rest.find(TokKey);
        if (sep == std::string_view::npos) {
            return std::nullopt;
        }
        const std::string_view path = rest.substr(0, sep);
        const std::string_view tok = rest.substr(sep + TokKey.size());
        if (!Remote::validPath(path) || path.find(',') != std::string_view::npos || !validTokenHex(tok)) {
            return std::nullopt;
        }
        return DiscoveryAnswer{std::string(path), std::string(tok), DiscoveryError::Off};
    }
    if (payload.starts_with(MediaErrorKey)) {
        const auto err = discoveryErrorFromName(payload.substr(MediaErrorKey.size()));
        if (!err) {
            return std::nullopt;
        }
        return DiscoveryAnswer{{}, {}, *err};
    }
    return std::nullopt;
}

std::optional<OscCommand> parseCommand(std::string_view payload)
{
    if (payload.empty() || payload.size() > 256) {
        return std::nullopt;
    }
    std::string_view action;
    std::uint32_t imageId = 0;
    bool hasImageId = false;
    int cols = 0;
    int rows = 0;
    bool hasCols = false;
    bool hasRows = false;
    std::uint32_t placementId = 0;
    bool hasPlacementId = false;
    std::int32_t zIndex = 0;
    bool hasZ = false;
    bool moveCursor = true;
    bool hasCur = false;

    std::size_t pos = 0;
    while (pos <= payload.size()) {
        const std::size_t comma = payload.find(',', pos);
        const std::string_view field =
            comma == std::string_view::npos ? payload.substr(pos) : payload.substr(pos, comma - pos);
        const std::size_t eq = field.find('=');
        if (eq == std::string_view::npos || eq == 0 || eq + 1 >= field.size()) {
            return std::nullopt;
        }
        const std::string_view key = field.substr(0, eq);
        const std::string_view val = field.substr(eq + 1);
        if (key == "a") {
            if (!action.empty()) {
                return std::nullopt;
            }
            action = val;
        } else if (key == "m") {
            if (hasImageId || !parseNumber(val, imageId) || imageId == 0) {
                return std::nullopt;
            }
            hasImageId = true;
        } else if (key == "c") {
            if (hasCols || !parseNumber(val, cols) || cols < 0 || cols > MaxGridCells) {
                return std::nullopt;
            }
            hasCols = true;
        } else if (key == "r") {
            if (hasRows || !parseNumber(val, rows) || rows < 0 || rows > MaxGridCells) {
                return std::nullopt;
            }
            hasRows = true;
        } else if (key == "p") {
            if (hasPlacementId || !parseNumber(val, placementId)) {
                return std::nullopt;
            }
            hasPlacementId = true;
        } else if (key == "z") {
            if (hasZ || !parseNumber(val, zIndex)) {
                return std::nullopt;
            }
            hasZ = true;
        } else if (key == "cur") {
            if (hasCur || (val != "0" && val != "1")) {
                return std::nullopt;
            }
            moveCursor = (val == "1");
            hasCur = true;
        } else {
            return std::nullopt;
        }
        if (comma == std::string_view::npos) {
            break;
        }
        pos = comma + 1;
    }

    if (action == "place") {
        if (!hasImageId || !hasCols || !hasRows || cols == 0 || rows == 0) {
            return std::nullopt;
        }
        return PlaceCommand{imageId, cols, rows, placementId, zIndex, moveCursor};
    }
    if (action == "remove") {
        if (!hasImageId || hasCols || hasRows || hasZ || hasCur) {
            return std::nullopt;
        }
        return RemoveCommand{imageId, placementId};
    }
    return std::nullopt;
}

std::string formatPlace(const PlaceCommand& cmd, bool bel)
{
    std::string out = "\x1b]" + std::string(OscPrefix) + "a=place,m=" + std::to_string(cmd.imageId)
        + ",c=" + std::to_string(cmd.cols) + ",r=" + std::to_string(cmd.rows);
    if (cmd.placementId != 0) {
        out += ",p=" + std::to_string(cmd.placementId);
    }
    if (cmd.zIndex != 0) {
        out += ",z=" + std::to_string(cmd.zIndex);
    }
    if (!cmd.moveCursor) {
        out += ",cur=0";
    }
    out += bel ? "\x07" : "\x1b\\";
    return out;
}

std::string formatRemove(const RemoveCommand& cmd, bool bel)
{
    std::string out = "\x1b]" + std::string(OscPrefix) + "a=remove,m=" + std::to_string(cmd.imageId);
    if (cmd.placementId != 0) {
        out += ",p=" + std::to_string(cmd.placementId);
    }
    out += bel ? "\x07" : "\x1b\\";
    return out;
}

} // namespace AfterglowProto::Media
