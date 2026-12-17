// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <AfterglowProto/Media.h>
#include <AfterglowVt/Graphics.h>
#include <AfterglowVt/StateSync.h>
#include <AfterglowVt/Terminal.h>

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

using namespace AfterglowVt;

namespace {

struct MediaHost : ITerminalHost
{
    std::string written;
    std::optional<AfterglowProto::Media::DiscoveryAnswer> mediaAnswer;

    void writeToPty(std::string_view data) override
    {
        written.append(data);
    }

    std::optional<AfterglowProto::Media::DiscoveryAnswer> mediaSocket() override
    {
        return mediaAnswer;
    }
};

ImageFrame makeRgbaFrame(std::uint32_t w, std::uint32_t h, std::uint8_t fill = 0x7f)
{
    ImageFrame frame;
    frame.width = w;
    frame.height = h;
    frame.format = PixelFormat::Rgba;
    frame.rgba.assign(std::size_t(w) * h * 4, fill);
    return frame;
}

} // namespace

TEST(MediaOsc, DiscoveryQueryRepliesAndPreservesOrderBeforeDa1)
{
    MediaHost host;
    const std::string tok = "0123456789abcdef0123456789abcdef";
    host.mediaAnswer = AfterglowProto::Media::DiscoveryAnswer{"/run/user/1000/afterglow-media.sock", tok,
                                                              AfterglowProto::Media::DiscoveryError::Off};
    Terminal term(80, 24, host);

    // Byte-at-a-time feed: media reply arrives strictly before DA1.
    for (const char c : std::string_view("\x1b]24569;q=media\x1b\\\x1b[c")) {
        term.feed(std::string_view(&c, 1));
    }
    EXPECT_TRUE(
        host.written.starts_with("\x1b]24569;media=/run/user/1000/afterglow-media.sock,tok=" + tok + "\x1b\\\x1b[?"))
        << host.written;
    EXPECT_TRUE(host.written.ends_with("c"));

    // BEL terminator echoed back for error replies too.
    host.written.clear();
    host.mediaAnswer = AfterglowProto::Media::DiscoveryAnswer{{}, {}, AfterglowProto::Media::DiscoveryError::Forward};
    term.feed("\x1b]24569;q=media\x07");
    EXPECT_EQ(host.written, "\x1b]24569;merror=forward\x07");

    // Host without mediaSocket support sends no reply.
    host.written.clear();
    host.mediaAnswer.reset();
    term.feed("\x1b]24569;q=media\x1b\\");
    EXPECT_TRUE(host.written.empty());
}

TEST(MediaOsc, PlaceAndRemoveUseGraphicsStoreAndRejectUnknownSilently)
{
    MediaHost host;
    Terminal term(80, 24, host);
    term.resize(80, 24, 10, 20);

    const std::uint64_t genBefore = term.generation();
    const std::uint32_t id = term.allocateMediaId(0x2468ace0u);
    ASSERT_EQ(id, 0x2468ace0u);
    ASSERT_TRUE(term.installMediaImage(id, makeRgbaFrame(40, 40)));
    EXPECT_GT(term.generation(), genBefore);
    const auto imgIt = term.graphics().images().find(id);
    ASSERT_NE(imgIt, term.graphics().images().end());
    EXPECT_GT(imgIt->second.order, 0u);
    EXPECT_EQ(imgIt->second.order, imgIt->second.sequence);

    // Unknown ID is silently rejected without advancing the cursor or emitting replies.
    term.feed("\x1b[3;5H"); // row 2, col 4 (0-based)
    ASSERT_EQ(term.screen().cursor.y, 2);
    ASSERT_EQ(term.screen().cursor.x, 4);
    term.feed("\x1b]24569;a=place,m=999999,c=6,r=3\x1b\\");
    EXPECT_EQ(term.screen().cursor.y, 2);
    EXPECT_EQ(term.screen().cursor.x, 4);
    EXPECT_TRUE(term.graphics().placements().empty());
    EXPECT_TRUE(host.written.empty());

    // Internal sixel and anonymous Kitty IDs must be rejected by OSC 24569 place and remove.
    term.feed("\x1bPq#0;2;100;0;0#0~~~\x1b\\");
    term.feed("\x1b_Ga=T,f=24,s=1,v=1,q=2;////\x1b\\");
    std::uint32_t sixelId = 0;
    std::uint32_t anonId = 0;
    for (const auto& [imgId, img] : term.graphics().images()) {
        if (img.isSixel) {
            sixelId = imgId;
        } else if (img.anonymous) {
            anonId = imgId;
        }
    }
    ASSERT_NE(sixelId, 0u);
    ASSERT_NE(anonId, 0u);
    const std::size_t placementsBefore = term.graphics().placements().size();
    term.feed("\x1b[3;5H");
    term.feed("\x1b]24569;a=place,m=" + std::to_string(sixelId) + ",c=4,r=2\x1b\\");
    term.feed("\x1b]24569;a=place,m=" + std::to_string(anonId) + ",c=4,r=2\x1b\\");
    term.feed("\x1b]24569;a=remove,m=" + std::to_string(sixelId) + "\x1b\\");
    term.feed("\x1b]24569;a=remove,m=" + std::to_string(anonId) + "\x1b\\");
    EXPECT_EQ(term.screen().cursor.y, 2);
    EXPECT_EQ(term.screen().cursor.x, 4);
    EXPECT_EQ(term.graphics().placements().size(), placementsBefore);

    // Valid placement advances cursor (default cur=1) and records cols, rows, placement id, z-index.
    term.feed("\x1b]24569;a=place,m=" + std::to_string(id) + ",c=6,r=3,p=11,z=-5\x1b\\");
    ASSERT_EQ(term.graphics().placements().size(), placementsBefore + 1u);
    const Placement& pl = term.graphics().placements().back();
    EXPECT_EQ(pl.imageId, id);
    EXPECT_EQ(pl.placementId, 11u);
    EXPECT_EQ(pl.cols, 6);
    EXPECT_EQ(pl.rows, 3);
    EXPECT_EQ(pl.z, -5);
    EXPECT_EQ(pl.col, 4);
    EXPECT_EQ(term.screen().cursor.y, 4); // row 2 + (3 - 1)
    EXPECT_EQ(term.screen().cursor.x, 10); // col 4 + 6
    EXPECT_TRUE(host.written.empty());

    // cur=0 places a second placement without moving the cursor.
    term.feed("\x1b]24569;a=place,m=" + std::to_string(id) + ",c=4,r=2,p=12,cur=0\x1b\\");
    ASSERT_EQ(term.graphics().placements().size(), placementsBefore + 2u);
    EXPECT_EQ(term.screen().cursor.y, 4);
    EXPECT_EQ(term.screen().cursor.x, 10);

    // a=remove with p=11 deletes only placement 11.
    term.feed("\x1b]24569;a=remove,m=" + std::to_string(id) + ",p=11\x1b\\");
    ASSERT_EQ(term.graphics().placements().size(), placementsBefore + 1u);
    EXPECT_EQ(term.graphics().placements().back().placementId, 12u);

    // a=remove without p= (p=0) removes all remaining placements of that image.
    term.feed("\x1b]24569;a=remove,m=" + std::to_string(id) + "\x1b\\");
    EXPECT_EQ(term.graphics().placements().size(), placementsBefore);
}

TEST(MediaOsc, GracePinProtectsFreshMediaImageFromUnplacedEviction)
{
    MediaHost host;
    TerminalOptions opts;
    // Quota holds 2 images of 10x10 RGBA (400 bytes each = 800 bytes).
    opts.graphicsQuota = 800;
    Terminal term(80, 24, host, opts);

    // Install image 101 FIRST WITH a 5 s grace pin (oldest sequence = 1).
    ASSERT_TRUE(term.installMediaImage(101, makeRgbaFrame(10, 10, 1), GraphicsStore::DefaultMediaGraceMs));
    // Install image 102 SECOND with NO grace pin (newer sequence = 2).
    ASSERT_TRUE(term.installMediaImage(102, makeRgbaFrame(10, 10, 2), /*graceMs=*/0));
    // Installing image 103 pushes over quota: 102 must be evicted even though 101 is older.
    ASSERT_TRUE(term.installMediaImage(103, makeRgbaFrame(10, 10, 3), GraphicsStore::DefaultMediaGraceMs));

    EXPECT_TRUE(term.graphics().images().contains(101));
    EXPECT_FALSE(term.graphics().images().contains(102));
    EXPECT_TRUE(term.graphics().images().contains(103));
}

TEST(MediaOsc, PlacementReplicatesAcrossStateSync)
{
    MediaHost host;
    Terminal src(80, 24, host);
    src.resize(80, 24, 10, 20);
    const std::uint32_t id = src.allocateMediaId(0x13572468u);
    ASSERT_TRUE(src.installMediaImage(id, makeRgbaFrame(20, 20, 0xaa)));
    src.feed("\x1b]24569;a=place,m=" + std::to_string(id) + ",c=4,r=2,p=5\x1b\\");
    ASSERT_EQ(src.graphics().placements().size(), 1u);

    StateWriter writer;
    MediaHost dstHost;
    Terminal dst(80, 24, dstHost);
    dst.resize(80, 24, 10, 20);
    StateReader reader;
    std::string why;
    for (int guard = 0; guard < 100; ++guard) {
        const std::string frame = writer.update(src, 1u << 20);
        if (frame.empty() && !writer.pending()) {
            break;
        }
        ASSERT_TRUE(reader.apply(dst, frame, &why)) << why;
    }
    EXPECT_TRUE(dst.graphics().images().contains(id));
    ASSERT_EQ(dst.graphics().placements().size(), 1u);
    EXPECT_EQ(dst.graphics().placements()[0].imageId, id);
    EXPECT_EQ(dst.graphics().placements()[0].placementId, 5u);
    EXPECT_EQ(dst.graphics().placements()[0].cols, 4);
    EXPECT_EQ(dst.graphics().placements()[0].rows, 2);
}

TEST(MediaOsc, LiveVideoFrameSkipsStateSyncAndRemovesCleanly)
{
    struct DummyLiveSource final : LiveImageSource
    {
        std::uint64_t generation() const noexcept override
        {
            return 1;
        }
        Snapshot acquireLatest() const override
        {
            return {};
        }
        void onFrameConsumed(std::uint64_t) override
        {
        }
    };

    MediaHost host;
    Terminal src(80, 24, host);
    src.resize(80, 24, 10, 20);
    const std::uint32_t id = src.allocateMediaId(0x24681357u);
    ImageFrame liveFrame;
    liveFrame.width = 64;
    liveFrame.height = 36;
    liveFrame.liveSource = std::make_shared<DummyLiveSource>();
    EXPECT_EQ(liveFrame.byteSize(), 0u);
    ASSERT_TRUE(src.installMediaImage(id, std::move(liveFrame)));
    src.feed("\x1b]24569;a=place,m=" + std::to_string(id) + ",c=8,r=4\x1b\\");
    ASSERT_EQ(src.graphics().placements().size(), 1u);

    // StateSync must skip live local video streams so aglow-mux never serializes them.
    StateWriter writer;
    MediaHost dstHost;
    Terminal dst(80, 24, dstHost);
    dst.resize(80, 24, 10, 20);
    StateReader reader;
    std::string why;
    for (int guard = 0; guard < 100; ++guard) {
        const std::string frame = writer.update(src, 1u << 20);
        if (frame.empty() && !writer.pending()) {
            break;
        }
        ASSERT_TRUE(reader.apply(dst, frame, &why)) << why;
    }
    EXPECT_FALSE(dst.graphics().images().contains(id));
    EXPECT_TRUE(dst.graphics().placements().empty());

    // Kitty a=f and a=c must reject live video images cleanly with EINVAL (no crash).
    host.written.clear();
    src.feed("\x1b_Ga=f,i=" + std::to_string(id) + ",r=1,s=1,v=1;/wAA/w==\x1b\\");
    EXPECT_NE(host.written.find("EINVAL:live video images have no editable frames"), std::string::npos) << host.written;
    host.written.clear();
    src.feed("\x1b_Ga=c,i=" + std::to_string(id) + ",r=1,c=1\x1b\\");
    EXPECT_NE(host.written.find("EINVAL:live video images have no editable frames"), std::string::npos) << host.written;

    // removeMediaImage cleans up both the image and its placements.
    EXPECT_TRUE(src.removeMediaImage(id));
    EXPECT_FALSE(src.graphics().images().contains(id));
    EXPECT_TRUE(src.graphics().placements().empty());
    EXPECT_FALSE(src.removeMediaImage(id));
}
