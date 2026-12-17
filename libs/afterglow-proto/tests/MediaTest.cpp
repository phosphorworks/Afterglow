// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <AfterglowProto/Media.h>

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

using namespace AfterglowProto::Media;

TEST(Media, HeaderRoundTripAndValidation)
{
    const Header in{MessageType::Data, FrameFlag::HasFds, 0, 7, 16, 42};
    const auto encoded = encodeHeader(in);
    const auto decoded = decodeHeader(encoded.data(), encoded.size());
    ASSERT_TRUE(decoded.has_value());
    EXPECT_EQ(*decoded, in);

    // Reject unknown type, unknown flag bit, non-zero reserved, and oversize payload.
    auto badType = encoded;
    badType[0] = 0x7f;
    EXPECT_FALSE(decodeHeader(badType.data(), badType.size()).has_value());

    auto badFlags = encoded;
    badFlags[1] = 0x80;
    EXPECT_FALSE(decodeHeader(badFlags.data(), badFlags.size()).has_value());

    auto badReserved = encoded;
    badReserved[2] = 0x01;
    EXPECT_FALSE(decodeHeader(badReserved.data(), badReserved.size()).has_value());

    EXPECT_FALSE(decodeHeader(encoded.data(), encoded.size(), 8).has_value());
    EXPECT_FALSE(decodeHeader(encoded.data(), HeaderBytes - 1).has_value());
}

TEST(Media, MessagePayloadsRoundTrip)
{
    Token tok{};
    for (std::size_t i = 0; i < tok.size(); ++i) {
        tok[i] = std::uint8_t(i * 11 + 3);
    }
    const Hello hello{ProtocolVersion, tok};
    const auto helloDec = decodeHello(encodeHello(hello).data(), encodeHello(hello).size());
    ASSERT_TRUE(helloDec.has_value());
    EXPECT_EQ(*helloDec, hello);
    EXPECT_FALSE(decodeHello(encodeHello(hello).data(), 5).has_value());

    const Capabilities caps{ProtocolVersion,
                            TransportFlag::Inline | TransportFlag::Memfd,
                            DefaultLocalMaxInlineBytes,
                            DefaultMaxDimPx,
                            CodecBit::AllV1,
                            9,
                            18};
    const auto capsBuf = encodeCapabilities(caps);
    const auto capsDec = decodeCapabilities(capsBuf.data(), capsBuf.size());
    ASSERT_TRUE(capsDec.has_value());
    EXPECT_EQ(*capsDec, caps);
    auto badCaps = capsBuf;
    badCaps[4] = 0x80; // unknown transportFlags bit
    EXPECT_FALSE(decodeCapabilities(badCaps.data(), badCaps.size()).has_value());

    const Open open{MediaKind::Image, Codec::Webp, OpenFlag::PersistOnClose, 1920, 1080};
    const auto openBuf = encodeOpen(open);
    const auto openDec = decodeOpen(openBuf.data(), openBuf.size());
    ASSERT_TRUE(openDec.has_value());
    EXPECT_EQ(*openDec, open);

    auto badOpen = openBuf;
    badOpen[0] = 99; // invalid MediaKind
    EXPECT_FALSE(decodeOpen(badOpen.data(), badOpen.size()).has_value());
    badOpen = openBuf;
    badOpen[1] = 99; // invalid Codec
    EXPECT_FALSE(decodeOpen(badOpen.data(), badOpen.size()).has_value());
    badOpen = openBuf;
    badOpen[2] = 0x80; // unknown OpenFlag bit
    EXPECT_FALSE(decodeOpen(badOpen.data(), badOpen.size()).has_value());

    const OpenOk ok{3, 0x12345678u, DefaultSshCreditWindowBytes};
    const auto okBuf = encodeOpenOk(ok);
    const auto okDec = decodeOpenOk(okBuf.data(), okBuf.size());
    ASSERT_TRUE(okDec.has_value());
    EXPECT_EQ(*okDec, ok);

    const OpenOk zeroImage{3, 0, 1024};
    const auto zeroBuf = encodeOpenOk(zeroImage);
    EXPECT_FALSE(decodeOpenOk(zeroBuf.data(), zeroBuf.size()).has_value());

    const MemfdSlice slice{4096, 65536};
    const auto sliceBuf = encodeMemfdSlice(slice);
    const auto sliceDec = decodeMemfdSlice(sliceBuf.data(), sliceBuf.size());
    ASSERT_TRUE(sliceDec.has_value());
    EXPECT_EQ(*sliceDec, slice);

    const Ack ack{32768, true, std::nullopt};
    const auto ackBuf = encodeAck(ack);
    const auto ackDec = decodeAck(ackBuf.data(), ackBuf.size());
    ASSERT_TRUE(ackDec.has_value());
    EXPECT_EQ(*ackDec, ack);
    auto badAck = ackBuf;
    badAck[4] = 2; // invalid bool
    EXPECT_FALSE(decodeAck(badAck.data(), badAck.size()).has_value());
    badAck = ackBuf;
    badAck[5] = 1; // non-zero padding
    EXPECT_FALSE(decodeAck(badAck.data(), badAck.size()).has_value());

    const Close close{CloseReason::QuotaEvicted};
    const auto closeBuf = encodeClose(close);
    const auto closeDec = decodeClose(closeBuf.data(), closeBuf.size());
    ASSERT_TRUE(closeDec.has_value());
    EXPECT_EQ(*closeDec, close);
    auto badClose = closeBuf;
    badClose[0] = 99; // invalid CloseReason
    EXPECT_FALSE(decodeClose(badClose.data(), badClose.size()).has_value());
    badClose = closeBuf;
    badClose[2] = 1; // non-zero padding
    EXPECT_FALSE(decodeClose(badClose.data(), badClose.size()).has_value());

    const ErrorMessage err{9, ErrorCode::Eperm, "invalid pane token"};
    const auto errBuf = encodeError(err);
    const auto errDec = decodeError(errBuf.data(), errBuf.size());
    ASSERT_TRUE(errDec.has_value());
    EXPECT_EQ(*errDec, err);
    auto badErr = errBuf;
    badErr[4] = 0xff; // invalid ErrorCode
    EXPECT_FALSE(decodeError(badErr.data(), badErr.size()).has_value());
    badErr = errBuf;
    badErr.pop_back(); // length mismatch
    EXPECT_FALSE(decodeError(badErr.data(), badErr.size()).has_value());
    const ErrorMessage ctrlErr{9, ErrorCode::Einval, "bad\x01text"};
    const auto ctrlErrBuf = encodeError(ctrlErr);
    EXPECT_FALSE(decodeError(ctrlErrBuf.data(), ctrlErrBuf.size()).has_value());

    const ErrorMessage longErr{1, ErrorCode::Einval, std::string(MaxErrorMessageBytes + 40, 'x')};
    const auto longErrBuf = encodeError(longErr);
    const auto longErrDec = decodeError(longErrBuf.data(), longErrBuf.size());
    ASSERT_TRUE(longErrDec.has_value());
    EXPECT_EQ(longErrDec->message.size(), MaxErrorMessageBytes);

    // UTF-8 multi-byte boundary truncation: 511 ASCII bytes + 2-byte UTF-8 char truncates to 511 bytes.
    const ErrorMessage utf8Err{1, ErrorCode::Einval, std::string(MaxErrorMessageBytes - 1, 'a') + "\xC3\xA9"};
    const auto utf8ErrBuf = encodeError(utf8Err);
    const auto utf8ErrDec = decodeError(utf8ErrBuf.data(), utf8ErrBuf.size());
    ASSERT_TRUE(utf8ErrDec.has_value());
    EXPECT_EQ(utf8ErrDec->message.size(), MaxErrorMessageBytes - 1);

    // encodeFrame rejects null pointer with non-zero length.
    EXPECT_TRUE(encodeFrame(MessageType::Data, FrameFlag::None, 1, 1, nullptr, 4).empty());
}

TEST(Media, FrameReaderParsesByteByByteAndRejectsBadPreface)
{
    std::vector<std::uint8_t> wire(Preface.begin(), Preface.end());
    const auto helloPayload = encodeHello(Hello{});
    const auto closePayload = encodeClose(Close{CloseReason::Normal});
    const auto f1 = encodeFrame(MessageType::Hello, FrameFlag::None, 0, 1, helloPayload);
    const auto f2 = encodeFrame(MessageType::Close, FrameFlag::None, 2, 2, closePayload);
    wire.insert(wire.end(), f1.begin(), f1.end());
    wire.insert(wire.end(), f2.begin(), f2.end());

    FrameReader reader(/*expectPreface=*/true);
    std::vector<Frame> got;
    Frame frame;
    for (const std::uint8_t b : wire) {
        reader.feed(&b, 1);
        for (;;) {
            const auto st = reader.next(frame);
            ASSERT_NE(st, FrameReader::Status::ProtocolError);
            if (st == FrameReader::Status::NeedMore) {
                break;
            }
            got.push_back(frame);
        }
    }
    EXPECT_TRUE(reader.prefaceVerified());
    ASSERT_EQ(got.size(), 2u);
    EXPECT_EQ(got[0].header.type, MessageType::Hello);
    EXPECT_EQ(got[0].header.seq, 1u);
    EXPECT_EQ(got[0].payload, helloPayload);
    EXPECT_EQ(got[1].header.type, MessageType::Close);
    EXPECT_EQ(got[1].header.streamId, 2u);
    EXPECT_EQ(got[1].payload, closePayload);

    FrameReader bad(/*expectPreface=*/true);
    const std::string wrong = "AGMEDIA\x02";
    bad.feed(reinterpret_cast<const std::uint8_t*>(wrong.data()), wrong.size());
    EXPECT_EQ(bad.next(frame), FrameReader::Status::ProtocolError);
    EXPECT_EQ(bad.next(frame), FrameReader::Status::ProtocolError);
}

TEST(Media, TokenHexAndCheckedBounds)
{
    Token tok{};
    tok[0] = 0x0a;
    tok[15] = 0xff;
    const std::string hex = tokenToHex(tok);
    EXPECT_TRUE(validTokenHex(hex));
    EXPECT_FALSE(validTokenHex("0123456789ABCDEF0123456789abcdef")); // uppercase rejected
    EXPECT_FALSE(validTokenHex("short"));
    const auto parsed = tokenFromHex(hex);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(*parsed, tok);

    std::uint64_t end = 0;
    EXPECT_TRUE(checkedBufferBounds(1000, 100, 30, 30, &end));
    EXPECT_EQ(end, 1000u);
    EXPECT_FALSE(checkedBufferBounds(999, 100, 30, 30));
    EXPECT_FALSE(checkedBufferBounds(1000, 1001, 0, 0));
    // Overflow in stride * height and offset + span must be rejected.
    EXPECT_FALSE(checkedBufferBounds(std::numeric_limits<std::uint64_t>::max(), 0,
                                     std::numeric_limits<std::uint64_t>::max() / 2 + 2, 2));
    EXPECT_FALSE(checkedBufferBounds(std::numeric_limits<std::uint64_t>::max(),
                                     std::numeric_limits<std::uint64_t>::max() - 10, 4, 4));
}

TEST(Media, SealedMemfdCreateAndVerify)
{
    EXPECT_LT(createSealedMemfd("unit-null", nullptr, 8), 0);

    const std::string payload = "afterglow-sideband-test-pixels";
    const int fd = createSealedMemfd("unit-test", payload.data(), payload.size());
    if (fd < 0) {
        GTEST_SKIP() << "memfd_create / sealing unavailable on this kernel";
    }
    std::uint64_t size = 0;
    EXPECT_TRUE(verifyImmutableSealedMemfd(fd, &size));
    EXPECT_EQ(size, payload.size());

    std::string roundTrip(payload.size(), '\0');
    EXPECT_EQ(::pread(fd, roundTrip.data(), roundTrip.size(), 0), ssize_t(payload.size()));
    EXPECT_EQ(roundTrip, payload);
    // File offset is rewound to 0 so plain read() works too.
    std::string seqRead(payload.size(), '\0');
    EXPECT_EQ(::read(fd, seqRead.data(), seqRead.size()), ssize_t(payload.size()));
    EXPECT_EQ(seqRead, payload);
    ::close(fd);

#if defined(MFD_CLOEXEC) && defined(MFD_ALLOW_SEALING) && defined(F_ADD_SEALS)
    const int unsealed = ::memfd_create("unit-unsealed", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    ASSERT_GE(unsealed, 0);
    EXPECT_FALSE(verifyImmutableSealedMemfd(unsealed));
    // Partial seal missing F_SEAL_SEAL must still be rejected.
    ASSERT_EQ(::fcntl(unsealed, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE), 0);
    EXPECT_FALSE(verifyImmutableSealedMemfd(unsealed));
    ::close(unsealed);
#endif
}

TEST(Media, OscDiscoveryAndActionCommands)
{
    EXPECT_EQ(query(), "\x1b]24569;q=media\x1b\\");
    EXPECT_TRUE(isQuery("q=media"));
    EXPECT_FALSE(isQuery("q=remote"));

    const std::string tok = "0123456789abcdef0123456789abcdef";
    const DiscoveryAnswer ok{"/run/user/1000/afterglow-media.sock", tok, DiscoveryError::Off};
    const std::string rep = reply(ok, false);
    EXPECT_EQ(rep, "\x1b]24569;media=/run/user/1000/afterglow-media.sock,tok=" + tok + "\x1b\\");
    const auto parsedOk = parseReply("media=/run/user/1000/afterglow-media.sock,tok=" + tok);
    ASSERT_TRUE(parsedOk.has_value());
    EXPECT_EQ(*parsedOk, ok);

    const DiscoveryAnswer err{{}, {}, DiscoveryError::Forward};
    EXPECT_EQ(reply(err, true), "\x1b]24569;merror=forward\x07");
    const auto parsedErr = parseReply("merror=forward");
    ASSERT_TRUE(parsedErr.has_value());
    EXPECT_EQ(*parsedErr, err);

    // Reject path with comma or bad token.
    EXPECT_EQ(reply(DiscoveryAnswer{"/tmp/a,b.sock", tok, DiscoveryError::Off}, false), "\x1b]24569;merror=off\x1b\\");
    EXPECT_FALSE(parseReply("media=/tmp/a.sock,tok=bad").has_value());

    const PlaceCommand place{42, 20, 10, 7, -2, false};
    const std::string placeSeq = formatPlace(place, false);
    EXPECT_EQ(placeSeq, "\x1b]24569;a=place,m=42,c=20,r=10,p=7,z=-2,cur=0\x1b\\");
    const auto parsedPlace = parseCommand("a=place,m=42,c=20,r=10,p=7,z=-2,cur=0");
    ASSERT_TRUE(parsedPlace.has_value());
    ASSERT_TRUE(std::holds_alternative<PlaceCommand>(*parsedPlace));
    EXPECT_EQ(std::get<PlaceCommand>(*parsedPlace), place);

    const RemoveCommand rem{42, 7};
    EXPECT_EQ(formatRemove(rem, true), "\x1b]24569;a=remove,m=42,p=7\x07");
    const auto parsedRem = parseCommand("a=remove,m=42,p=7");
    ASSERT_TRUE(parsedRem.has_value());
    ASSERT_TRUE(std::holds_alternative<RemoveCommand>(*parsedRem));
    EXPECT_EQ(std::get<RemoveCommand>(*parsedRem), rem);

    // Reject missing required fields, zero id/size, duplicate keys, or unknown keys.
    EXPECT_FALSE(parseCommand("a=place,m=0,c=10,r=5").has_value());
    EXPECT_FALSE(parseCommand("a=place,m=1,c=0,r=5").has_value());
    EXPECT_FALSE(parseCommand("a=place,m=1,c=10").has_value());
    EXPECT_FALSE(parseCommand("a=place,m=1,m=2,c=10,r=5").has_value());
    EXPECT_FALSE(parseCommand("a=place,m=1,c=10,r=5,x=1").has_value());
    EXPECT_FALSE(parseCommand("a=remove,m=1,c=10").has_value());
}

TEST(Media, VideoPoolMessagesAndAckReleasedFrameRoundTrip)
{
    const Capabilities caps{ProtocolVersion,
                            TransportFlag::Inline | TransportFlag::Memfd | TransportFlag::Pool,
                            DefaultLocalMaxInlineBytes,
                            DefaultMaxDimPx,
                            CodecBit::AllV1,
                            10,
                            20};
    const auto capsBuf = encodeCapabilities(caps);
    const auto capsDec = decodeCapabilities(capsBuf.data(), capsBuf.size());
    ASSERT_TRUE(capsDec.has_value());
    EXPECT_EQ(*capsDec, caps);

    const Open openVideo{MediaKind::Video, Codec::Rgba8, OpenFlag::None, 1920, 1080};
    const auto openBuf = encodeOpen(openVideo);
    const auto openDec = decodeOpen(openBuf.data(), openBuf.size());
    ASSERT_TRUE(openDec.has_value());
    EXPECT_EQ(*openDec, openVideo);

    const PoolCreate pc{7, 1920ull * 1080ull * 4ull * 3ull};
    const auto pcBuf = encodePoolCreate(pc);
    const auto pcDec = decodePoolCreate(pcBuf.data(), pcBuf.size());
    ASSERT_TRUE(pcDec.has_value());
    EXPECT_EQ(*pcDec, pc);
    EXPECT_FALSE(decodePoolCreate(encodePoolCreate(PoolCreate{0, 4096}).data(), 12).has_value());
    EXPECT_FALSE(decodePoolCreate(encodePoolCreate(PoolCreate{1, 0}).data(), 12).has_value());

    const PoolDestroy pd{7};
    const auto pdBuf = encodePoolDestroy(pd);
    const auto pdDec = decodePoolDestroy(pdBuf.data(), pdBuf.size());
    ASSERT_TRUE(pdDec.has_value());
    EXPECT_EQ(*pdDec, pd);
    EXPECT_FALSE(decodePoolDestroy(encodePoolDestroy(PoolDestroy{0}).data(), 4).has_value());

    const VideoFrame vf{7, 8294400ull, 7680u, 8294400u, 99ull, 16666667ull};
    const auto vfBuf = encodeVideoFrame(vf);
    const auto vfDec = decodeVideoFrame(vfBuf.data(), vfBuf.size());
    ASSERT_TRUE(vfDec.has_value());
    EXPECT_EQ(*vfDec, vf);
    EXPECT_FALSE(decodeVideoFrame(encodeVideoFrame(VideoFrame{0, 0, 4, 4, 1, 0}).data(), 36).has_value());
    EXPECT_FALSE(decodeVideoFrame(encodeVideoFrame(VideoFrame{1, 0, 0, 4, 1, 0}).data(), 36).has_value());
    EXPECT_FALSE(decodeVideoFrame(encodeVideoFrame(VideoFrame{1, 0, 4, 0, 1, 0}).data(), 36).has_value());
    EXPECT_FALSE(decodeVideoFrame(encodeVideoFrame(VideoFrame{1, 0, 4, 4, 0, 0}).data(), 36).has_value());

    const Ack ackReleased{0, false, 99ull};
    const auto ackBuf = encodeAck(ackReleased);
    EXPECT_EQ(ackBuf.size(), 16u);
    const auto ackDec = decodeAck(ackBuf.data(), ackBuf.size());
    ASSERT_TRUE(ackDec.has_value());
    EXPECT_EQ(*ackDec, ackReleased);
    auto badAck = ackBuf;
    badAck[5] = 0; // flag must be 1 for 16-byte ACK
    EXPECT_FALSE(decodeAck(badAck.data(), badAck.size()).has_value());
    const auto zeroReleasedAck = encodeAck(Ack{0, false, 0ull});
    EXPECT_FALSE(decodeAck(zeroReleasedAck.data(), zeroReleasedAck.size()).has_value());

    const ControlMessage ctrl{ControlKind::Visibility, std::uint32_t(VisibilityState::Hidden)};
    const auto ctrlBuf = encodeControl(ctrl);
    const auto ctrlDec = decodeControl(ctrlBuf.data(), ctrlBuf.size());
    ASSERT_TRUE(ctrlDec.has_value());
    EXPECT_EQ(*ctrlDec, ctrl);
    auto badCtrl = ctrlBuf;
    badCtrl[4] = 2; // invalid visibility state
    EXPECT_FALSE(decodeControl(badCtrl.data(), badCtrl.size()).has_value());
    badCtrl = ctrlBuf;
    badCtrl[1] = 1; // non-zero reserved byte
    EXPECT_FALSE(decodeControl(badCtrl.data(), badCtrl.size()).has_value());
}

TEST(Media, ReusablePoolMemfdCreateAndVerify)
{
    EXPECT_LT(createReusablePoolMemfd("unit-empty", 0), 0);

    const std::size_t poolSize = 4096u * 4u;
    const int fd = createReusablePoolMemfd("unit-pool", poolSize);
    if (fd < 0) {
        GTEST_SKIP() << "memfd_create / sealing unavailable on this kernel";
    }
    std::uint64_t size = 0;
    EXPECT_TRUE(verifyReusablePoolMemfd(fd, &size));
    EXPECT_EQ(size, poolSize);
    // Reusable pools do NOT set F_SEAL_WRITE, so they fail immutable verification and remain writable.
    EXPECT_FALSE(verifyImmutableSealedMemfd(fd));

    void* rw = ::mmap(nullptr, poolSize, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    ASSERT_NE(rw, MAP_FAILED);
    void* ro = ::mmap(nullptr, poolSize, PROT_READ, MAP_SHARED, fd, 0);
    ASSERT_NE(ro, MAP_FAILED);
    std::memset(rw, 0x5A, 64);
    EXPECT_EQ(static_cast<const std::uint8_t*>(ro)[0], 0x5Au);
    EXPECT_EQ(static_cast<const std::uint8_t*>(ro)[63], 0x5Au);
    // Truncation must fail with EPERM because F_SEAL_SHRINK is set.
    EXPECT_EQ(::ftruncate(fd, 128), -1);
    ::munmap(ro, poolSize);
    ::munmap(rw, poolSize);
    ::close(fd);

#if defined(MFD_CLOEXEC) && defined(MFD_ALLOW_SEALING) && defined(F_ADD_SEALS)
    const int unsealed = ::memfd_create("unit-unsealed-pool", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    ASSERT_GE(unsealed, 0);
    ASSERT_EQ(::ftruncate(unsealed, 4096), 0);
    EXPECT_FALSE(verifyReusablePoolMemfd(unsealed));
    ASSERT_EQ(::fcntl(unsealed, F_ADD_SEALS, F_SEAL_SHRINK), 0);
    EXPECT_FALSE(verifyReusablePoolMemfd(unsealed)); // missing F_SEAL_SEAL
    ::close(unsealed);
#endif
}
