// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <AfterglowProto/RemoteOsc.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

/// Sideband media transport wire codec (`afterglow.media.v1`) and the
/// OSC 24569 media discovery / placement / removal sequences backed by
/// GraphicsStore. Plain C++20 with no Qt dependency so afterglow, aglow-mux,
/// afterglow-vt, and static aglow share one codec.
namespace AfterglowProto::Media {

inline constexpr std::uint32_t ProtocolVersion = 1;
/// 8-byte connection preface sent by the client before the first frame.
inline constexpr std::string_view Preface{"AGMEDIA\x01", 8};
inline constexpr std::size_t HeaderBytes = 16;
inline constexpr std::size_t TokenBytes = 16;
inline constexpr std::size_t TokenHexChars = TokenBytes * 2;
inline constexpr std::size_t MaxErrorMessageBytes = 512;
inline constexpr std::size_t DefaultLocalMaxInlineBytes = 4u * 1024u * 1024u;
inline constexpr std::size_t DefaultSshCreditWindowBytes = 512u * 1024u;
inline constexpr std::uint32_t DefaultMaxDimPx = 16384u;

using Token = std::array<std::uint8_t, TokenBytes>;

enum class MessageType : std::uint8_t {
    Hello = 0x01,
    Capabilities = 0x02,
    Open = 0x03,
    OpenOk = 0x04,
    Data = 0x05,
    Ack = 0x06,
    Close = 0x07,
    Error = 0x08,
    PoolCreate = 0x09,
    PoolDestroy = 0x0A,
    Frame = 0x0B,
    Control = 0x0C,
};

namespace FrameFlag {
inline constexpr std::uint8_t None = 0x00;
inline constexpr std::uint8_t HasFds = 0x01;
inline constexpr std::uint8_t ValidMask = HasFds;
} // namespace FrameFlag

namespace TransportFlag {
inline constexpr std::uint32_t Inline = 0x01;
inline constexpr std::uint32_t Memfd = 0x02;
inline constexpr std::uint32_t Pool = 0x04;
inline constexpr std::uint32_t ValidMask = Inline | Memfd | Pool;
} // namespace TransportFlag

namespace CodecBit {
inline constexpr std::uint32_t Rgba8 = 0x01;
inline constexpr std::uint32_t Png = 0x02;
inline constexpr std::uint32_t Jpeg = 0x04;
inline constexpr std::uint32_t Webp = 0x08;
inline constexpr std::uint32_t AllV1 = Rgba8 | Png | Jpeg | Webp;
} // namespace CodecBit

enum class MediaKind : std::uint8_t {
    Image = 1,
    Video = 2,
};

enum class ControlKind : std::uint8_t {
    Visibility = 1,
};

enum class VisibilityState : std::uint32_t {
    Hidden = 0,
    Visible = 1,
};

enum class Codec : std::uint8_t {
    Rgba8 = 1,
    Png = 2,
    Jpeg = 3,
    Webp = 4,
};

namespace OpenFlag {
inline constexpr std::uint16_t None = 0x00;
inline constexpr std::uint16_t PersistOnClose = 0x01;
inline constexpr std::uint16_t ValidMask = PersistOnClose;
} // namespace OpenFlag

enum class CloseReason : std::uint8_t {
    Normal = 0,
    PaneClosed = 1,
    ScreenCleared = 2,
    QuotaEvicted = 3,
    Error = 4,
};

enum class ErrorCode : std::uint16_t {
    Einval = 1,
    Eperm = 2,
    Enoent = 3,
    Enospc = 4,
    Efbig = 5,
    Ebusy = 6,
    Eunsup = 7,
    Eproto = 8,
    Edecode = 9,
};

/// 16-byte little-endian frame header.
struct Header
{
    MessageType type = MessageType::Hello;
    std::uint8_t flags = 0;
    std::uint16_t reserved = 0;
    std::uint32_t streamId = 0;
    std::uint32_t payloadLen = 0;
    std::uint32_t seq = 0;
    bool operator==(const Header&) const = default;
};

struct Hello
{
    std::uint32_t protocolVersion = ProtocolVersion;
    Token paneToken{};
    bool operator==(const Hello&) const = default;
};

struct Capabilities
{
    std::uint32_t protocolVersion = ProtocolVersion;
    std::uint32_t transportFlags = TransportFlag::Inline;
    std::uint32_t maxInlineBytes = DefaultLocalMaxInlineBytes;
    std::uint32_t maxDimPx = DefaultMaxDimPx;
    std::uint32_t supportedCodecs = CodecBit::AllV1;
    std::uint16_t cellWidthPx = 0;
    std::uint16_t cellHeightPx = 0;
    bool operator==(const Capabilities&) const = default;
};

struct Open
{
    MediaKind kind = MediaKind::Image;
    Codec codec = Codec::Png;
    std::uint16_t flags = OpenFlag::None;
    std::uint32_t widthPx = 0;
    std::uint32_t heightPx = 0;
    bool operator==(const Open&) const = default;
};

struct OpenOk
{
    std::uint32_t streamId = 0;
    std::uint32_t imageId = 0;
    std::uint32_t byteCredit = 0;
    bool operator==(const OpenOk&) const = default;
};

/// Payload of MEDIA_DATA when FrameFlag::HasFds is set: byte range inside the
/// accompanying immutable sealed memfd descriptor.
struct MemfdSlice
{
    std::uint64_t offset = 0;
    std::uint64_t length = 0;
    bool operator==(const MemfdSlice&) const = default;
};

struct Ack
{
    std::uint32_t byteCreditDelta = 0;
    bool committed = false;
    std::optional<std::uint64_t> releasedFrameId;
    bool operator==(const Ack&) const = default;
};

/// Payload of MEDIA_POOL_CREATE (accompanies one reusable memfd sealed with
/// F_SEAL_SHRINK | F_SEAL_SEAL via SCM_RIGHTS).
struct PoolCreate
{
    std::uint32_t poolId = 0;
    std::uint64_t sizeBytes = 0;
    bool operator==(const PoolCreate&) const = default;
};

/// Payload of MEDIA_POOL_DESTROY.
struct PoolDestroy
{
    std::uint32_t poolId = 0;
    bool operator==(const PoolDestroy&) const = default;
};

/// Payload of MEDIA_FRAME: presents one raw RGBA8 frame inside a registered pool.
struct VideoFrame
{
    std::uint32_t poolId = 0;
    std::uint64_t offset = 0;
    std::uint32_t stride = 0;
    std::uint32_t size = 0;
    std::uint64_t frameId = 0;
    std::uint64_t ptsNs = 0;
    bool operator==(const VideoFrame&) const = default;
};

/// Payload of MEDIA_CONTROL (server to client), such as pane visibility hints.
struct ControlMessage
{
    ControlKind kind = ControlKind::Visibility;
    std::uint32_t value = 0;
    bool operator==(const ControlMessage&) const = default;
};

struct Close
{
    CloseReason reason = CloseReason::Normal;
    bool operator==(const Close&) const = default;
};

struct ErrorMessage
{
    std::uint32_t refSeq = 0;
    ErrorCode code = ErrorCode::Einval;
    std::string message;
    bool operator==(const ErrorMessage&) const = default;
};

/// Encodes a 16-byte header in little-endian byte order.
std::array<std::uint8_t, HeaderBytes> encodeHeader(const Header& header);
/// Decodes a 16-byte header. Returns nullopt if type, flags, or reserved bits
/// are invalid, or if @p payloadLen exceeds @p maxPayloadBytes.
std::optional<Header> decodeHeader(const std::uint8_t* bytes, std::size_t size,
                                   std::size_t maxPayloadBytes = DefaultLocalMaxInlineBytes);

std::vector<std::uint8_t> encodeHello(const Hello& msg);
std::optional<Hello> decodeHello(const std::uint8_t* bytes, std::size_t size);

std::vector<std::uint8_t> encodeCapabilities(const Capabilities& msg);
std::optional<Capabilities> decodeCapabilities(const std::uint8_t* bytes, std::size_t size);

std::vector<std::uint8_t> encodeOpen(const Open& msg);
std::optional<Open> decodeOpen(const std::uint8_t* bytes, std::size_t size);

std::vector<std::uint8_t> encodeOpenOk(const OpenOk& msg);
std::optional<OpenOk> decodeOpenOk(const std::uint8_t* bytes, std::size_t size);

std::vector<std::uint8_t> encodeMemfdSlice(const MemfdSlice& msg);
std::optional<MemfdSlice> decodeMemfdSlice(const std::uint8_t* bytes, std::size_t size);

std::vector<std::uint8_t> encodeAck(const Ack& msg);
std::optional<Ack> decodeAck(const std::uint8_t* bytes, std::size_t size);

std::vector<std::uint8_t> encodeClose(const Close& msg);
std::optional<Close> decodeClose(const std::uint8_t* bytes, std::size_t size);

/// Encodes an error payload and truncates message cleanly on a UTF-8 boundary to MaxErrorMessageBytes.
std::vector<std::uint8_t> encodeError(const ErrorMessage& msg);
std::optional<ErrorMessage> decodeError(const std::uint8_t* bytes, std::size_t size);

std::vector<std::uint8_t> encodePoolCreate(const PoolCreate& msg);
std::optional<PoolCreate> decodePoolCreate(const std::uint8_t* bytes, std::size_t size);

std::vector<std::uint8_t> encodePoolDestroy(const PoolDestroy& msg);
std::optional<PoolDestroy> decodePoolDestroy(const std::uint8_t* bytes, std::size_t size);

std::vector<std::uint8_t> encodeVideoFrame(const VideoFrame& msg);
std::optional<VideoFrame> decodeVideoFrame(const std::uint8_t* bytes, std::size_t size);

std::vector<std::uint8_t> encodeControl(const ControlMessage& msg);
std::optional<ControlMessage> decodeControl(const std::uint8_t* bytes, std::size_t size);

/// Appends header + payload into one framed byte buffer.
std::vector<std::uint8_t> encodeFrame(MessageType type, std::uint8_t flags, std::uint32_t streamId, std::uint32_t seq,
                                      const std::uint8_t* payload, std::size_t payloadLen);
std::vector<std::uint8_t> encodeFrame(MessageType type, std::uint8_t flags, std::uint32_t streamId, std::uint32_t seq,
                                      const std::vector<std::uint8_t>& payload);

struct Frame
{
    Header header;
    std::vector<std::uint8_t> payload;
    bool operator==(const Frame&) const = default;
};

/// Incremental reader for an `afterglow.media.v1` stream. Optionally verifies
/// the 8-byte connection preface first (server side).
class FrameReader
{
public:
    explicit FrameReader(bool expectPreface = true, std::size_t maxPayloadBytes = DefaultLocalMaxInlineBytes);

    enum class Status {
        NeedMore,
        FrameReady,
        ProtocolError,
    };

    /// Feeds incoming bytes. Call next() in a loop until it returns NeedMore or ProtocolError.
    void feed(const std::uint8_t* data, std::size_t size);
    Status next(Frame& out);
    bool prefaceVerified() const noexcept
    {
        return !m_needPreface;
    }
    void reset(bool expectPreface = true);

private:
    std::vector<std::uint8_t> m_buf;
    std::size_t m_offset = 0;
    std::size_t m_maxPayload = DefaultLocalMaxInlineBytes;
    bool m_needPreface = true;
    bool m_failed = false;
    std::optional<Header> m_header;
};

// ── Capability tokens ────────────────────────────────────────────────────────

bool validTokenHex(std::string_view hex) noexcept;
std::string tokenToHex(const Token& token);
std::optional<Token> tokenFromHex(std::string_view hex);

// ── Sealed memfd & checked buffer bounds ─────────────────────────────────────

/// Overflow-safe verification that `offset + stride * height <= fileSize`.
bool checkedBufferBounds(std::uint64_t fileSize, std::uint64_t offset, std::uint64_t stride, std::uint64_t height,
                         std::uint64_t* outEnd = nullptr) noexcept;

/// Creates an anonymous memfd populated with @p data and sealed with
/// F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL. Returns a valid
/// fd on success, or -1 on error.
int createSealedMemfd(std::string_view name, const void* data, std::size_t size);

/// Verifies that @p fd is a regular file sealed with
/// F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL and returns its
/// byte size via @p outSize.
bool verifyImmutableSealedMemfd(int fd, std::uint64_t* outSize = nullptr);

/// Creates a reusable anonymous memfd of @p size bytes sealed with
/// F_SEAL_SHRINK | F_SEAL_SEAL so the server can map it PROT_READ safely while
/// the client recycles slots via PROT_WRITE. Returns a valid fd or -1.
int createReusablePoolMemfd(std::string_view name, std::size_t size);

/// Verifies that @p fd is a non-empty regular file sealed with
/// F_SEAL_SHRINK | F_SEAL_SEAL and returns its byte size via @p outSize.
bool verifyReusablePoolMemfd(int fd, std::uint64_t* outSize = nullptr);

// ── OSC 24569 media discovery & placement front-end ──────────────────────────

enum class DiscoveryError {
    Off,
    Forward,
    Length,
};
std::string_view discoveryErrorName(DiscoveryError error);
std::optional<DiscoveryError> discoveryErrorFromName(std::string_view name);

struct DiscoveryAnswer
{
    std::string path; ///< empty when unavailable
    std::string token; ///< 32 lowercase hex chars when available
    DiscoveryError error = DiscoveryError::Off;
    bool operator==(const DiscoveryAnswer&) const = default;
};

/// `OSC 24569 ; q=media ST`
std::string query();
/// Whether @p payload (after "24569;") is the media discovery query.
bool isQuery(std::string_view payload);
/// Formats `OSC 24569 ; media=PATH,tok=TOKEN ST` or `OSC 24569 ; merror=REASON ST`.
std::string reply(const DiscoveryAnswer& answer, bool bel = false);
/// Parses a media discovery reply payload (after "24569;").
std::optional<DiscoveryAnswer> parseReply(std::string_view payload);

/// `OSC 24569 ; a=place,m=<id>,c=<cols>,r=<rows>[,p=<pid>,z=<z>,cur=0|1] ST`
struct PlaceCommand
{
    std::uint32_t imageId = 0;
    int cols = 0;
    int rows = 0;
    std::uint32_t placementId = 0;
    std::int32_t zIndex = 0;
    bool moveCursor = true;
    bool operator==(const PlaceCommand&) const = default;
};

/// `OSC 24569 ; a=remove,m=<id>[,p=<pid>] ST`
struct RemoveCommand
{
    std::uint32_t imageId = 0;
    std::uint32_t placementId = 0; ///< 0 removes all placements of imageId
    bool operator==(const RemoveCommand&) const = default;
};

using OscCommand = std::variant<PlaceCommand, RemoveCommand>;

/// Parses an OSC 24569 media action payload (after "24569;").
std::optional<OscCommand> parseCommand(std::string_view payload);
std::string formatPlace(const PlaceCommand& cmd, bool bel = false);
std::string formatRemove(const RemoveCommand& cmd, bool bel = false);

} // namespace AfterglowProto::Media
