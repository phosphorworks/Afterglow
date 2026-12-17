// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Cli.h"
#include "Commands.h"
#include "MediaClient.h"
#include "Tty.h"

#include <AfterglowProto/Media.h>

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace Aglow {

namespace Media = AfterglowProto::Media;

namespace {

constexpr int MaxGridCells = 16384;
constexpr double MinFps = 0.01;
constexpr double MaxFps = 240.0;
constexpr std::size_t MaxFfprobeOutputBytes = 64u * 1024u;
constexpr int ChildStopGraceMs = 500;

std::string mediaUsage()
{
    const std::string& prog = Cli::program();
    return "Usage: " + prog + " media SUBCOMMAND [options] [arguments]\n"
           "\n"
           "Sideband media commands for Afterglow.\n"
           "\n"
           "Subcommands:\n"
           "  stream   Stream local raw RGBA8 or ffmpeg-decoded video into Afterglow\n"
           "\n"
           "Run " + prog + " media stream --help for the options of stream.\n";
}

std::string streamUsage()
{
    const std::string& prog = Cli::program();
    return "Usage: " + prog + " media stream [options] INPUT\n"
           "\n"
           "Stream local raw RGBA8 or system-ffmpeg decoded video into Afterglow through a\n"
           "reusable sealed memfd ring buffer.\n"
           "\n"
           "Options:\n"
           "  --format auto|rgba     Input format (default: auto; auto probes with ffprobe\n"
           "                         and decodes with system ffmpeg)\n"
           "  --width PX             Frame width in pixels (required for --format rgba)\n"
           "  --height PX            Frame height in pixels (required for --format rgba)\n"
           "  --fps N                Target frame rate, 0.01 to 240 (default: probed fps or 60)\n"
           "  --cols N               Placement width in terminal cells (default: auto-fit)\n"
           "  --rows N               Placement height in terminal cells (default: auto-fit)\n"
           "  --slots N              Ring buffer slot count, 2 to 8 (default: 3)\n"
           "  --loop                 Loop playback until interrupted\n"
           "  --no-place             Do not write OSC 24569 placement to stdout\n"
           "  --timeout MS           Socket I/O timeout in milliseconds (default: 10000)\n"
           "  -h, --help             Show this help\n";
}

template<typename T>
bool parsePositiveInt(std::string_view text, T& out) noexcept
{
    if (text.empty()) {
        return false;
    }
    T v = 0;
    const auto res = std::from_chars(text.data(), text.data() + text.size(), v);
    if (res.ec != std::errc{} || res.ptr != text.data() + text.size() || v <= 0) {
        return false;
    }
    out = v;
    return true;
}

bool parsePositiveDouble(std::string_view text, double& out) noexcept
{
    if (text.empty()) {
        return false;
    }
    std::string copy(text);
    char* end = nullptr;
    errno = 0;
    const double v = std::strtod(copy.c_str(), &end);
    if (errno != 0 || !end || *end != '\0' || !std::isfinite(v) || v <= 0.0) {
        return false;
    }
    out = v;
    return true;
}

bool parseRateString(std::string_view text, double& out) noexcept
{
    const std::size_t slash = text.find('/');
    if (slash == std::string_view::npos) {
        return parsePositiveDouble(text, out);
    }
    double num = 0.0;
    double den = 0.0;
    if (!parsePositiveDouble(text.substr(0, slash), num) || !parsePositiveDouble(text.substr(slash + 1), den)) {
        return false;
    }
    const double fps = num / den;
    if (!std::isfinite(fps) || fps <= 0.0) {
        return false;
    }
    out = fps;
    return true;
}

bool writeStdoutAll(std::string_view bytes)
{
    std::size_t off = 0;
    while (off < bytes.size()) {
        const ssize_t n = ::write(STDOUT_FILENO, bytes.data() + off, bytes.size() - off);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (n == 0) {
            return false;
        }
        off += std::size_t(n);
    }
    return true;
}

void initChildSpawnAttr(posix_spawnattr_t& attr)
{
    posix_spawnattr_init(&attr);
    sigset_t sigdef;
    sigemptyset(&sigdef);
    sigaddset(&sigdef, SIGPIPE);
    posix_spawnattr_setsigdefault(&attr, &sigdef);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGDEF);
}

int reapChildBounded(pid_t pid, bool terminateFirst, int graceMs)
{
    int status = 0;
    if (pid <= 0) {
        return 0;
    }
    if (terminateFirst) {
        (void)::kill(pid, SIGTERM);
    }
    const long long deadline = nowMs() + std::max(0, graceMs);
    while (true) {
        const pid_t got = ::waitpid(pid, &status, WNOHANG);
        if (got == pid) {
            return status;
        }
        if (got < 0) {
            if (errno == EINTR) {
                continue;
            }
            return 0;
        }
        if (nowMs() >= deadline) {
            break;
        }
        ::poll(nullptr, 0, 10);
    }
    (void)::kill(pid, SIGKILL);
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) { }
    return status;
}

bool discoverMediaSocket(std::string& outPath, Media::Token& outToken, int timeoutMs, std::string& error)
{
    const char* envPath = std::getenv("AFTERGLOW_MEDIA_SOCKET");
    const char* envTok = std::getenv("AFTERGLOW_MEDIA_TOKEN");
    if (envPath && *envPath && envTok && *envTok) {
        const auto parsed = Media::tokenFromHex(envTok);
        if (parsed) {
            outPath = envPath;
            outToken = *parsed;
            return true;
        }
    }

    // Fallback: query the terminal over /dev/tty with OSC 24569 ; q=media ST.
    Tty tty;
    std::string ttyErr;
    if (!tty.open(ttyErr)) {
        error = "AFTERGLOW_MEDIA_SOCKET and AFTERGLOW_MEDIA_TOKEN are not set, and /dev/tty is unavailable (" + ttyErr
            + ")";
        return false;
    }
    tty.write(Media::query());
    tty.queryAttributes();
    const long long deadline = nowMs() + std::max(500, std::min(timeoutMs, 5000));
    bool gotDa1 = false;
    std::optional<Media::DiscoveryAnswer> answer;
    while (!gotDa1 && !answer && nowMs() < deadline) {
        if (Tty::signalPending()) {
            error = "interrupted";
            tty.restore();
            return false;
        }
        std::vector<Input> inputs;
        const int remainMs = int(std::max<long long>(1, std::min<long long>(deadline - nowMs(), 100)));
        if (!tty.turn(remainMs, inputs)) {
            break;
        }
        for (const Input& in : inputs) {
            if (in.type == Input::Type::Interrupt) {
                error = "interrupted";
                tty.restore();
                return false;
            }
            if (in.type == Input::Type::Osc && in.data.starts_with("24569;")) {
                if (const auto rep = Media::parseReply(std::string_view(in.data).substr(6))) {
                    answer = *rep;
                    break;
                }
            } else if (in.type == Input::Type::Csi && !in.data.empty() && in.data.front() == '?'
                       && in.data.back() == 'c') {
                gotDa1 = true;
            }
        }
    }
    tty.restore();
    if (!answer) {
        error = "terminal did not answer OSC 24569 media query";
        return false;
    }
    if (answer->path.empty()) {
        error = "sideband media is unavailable (" + std::string(Media::discoveryErrorName(answer->error)) + ")";
        return false;
    }
    const auto tok = Media::tokenFromHex(answer->token);
    if (!tok) {
        error = "terminal returned an invalid media capability token";
        return false;
    }
    outPath = answer->path;
    outToken = *tok;
    return true;
}

bool probeWithFfprobe(const std::string& inputPath, int timeoutMs, std::uint32_t& outWidth, std::uint32_t& outHeight,
                      double& outFps, std::string& error)
{
    int pipeFds[2]{-1, -1};
    if (::pipe2(pipeFds, O_CLOEXEC | O_NONBLOCK) != 0) {
        error = std::string("pipe2 failed: ") + std::strerror(errno);
        return false;
    }
    std::vector<std::string> args = {
        "ffprobe",
        "-v",
        "error",
        "-select_streams",
        "v:0",
        "-show_entries",
        "stream=width,height,r_frame_rate",
        "-of",
        "csv=p=0:s=,",
        "--",
        inputPath,
    };
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (std::string& s : args) {
        argv.push_back(s.data());
    }
    argv.push_back(nullptr);

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, pipeFds[1], STDOUT_FILENO);
    posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    posix_spawnattr_t attr;
    initChildSpawnAttr(attr);
    pid_t pid = -1;
    const int rc = ::posix_spawnp(&pid, "ffprobe", &actions, &attr, argv.data(), environ);
    posix_spawnattr_destroy(&attr);
    posix_spawn_file_actions_destroy(&actions);
    ::close(pipeFds[1]);
    if (rc != 0) {
        ::close(pipeFds[0]);
        error = std::string("cannot run ffprobe (install ffmpeg, or use --format rgba): ") + std::strerror(rc);
        return false;
    }

    std::string output;
    const long long deadline = nowMs() + std::max(1000, timeoutMs);
    bool ended = false;
    bool overflowed = false;
    while (!ended) {
        if (Tty::signalPending()) {
            ::close(pipeFds[0]);
            (void)reapChildBounded(pid, true, 100);
            error = "interrupted";
            return false;
        }
        const long long remain = deadline - nowMs();
        if (remain <= 0) {
            break;
        }
        struct pollfd pfd{};
        pfd.fd = pipeFds[0];
        pfd.events = POLLIN;
        const int prc = ::poll(&pfd, 1, int(std::min<long long>(remain, 50)));
        if (prc < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (prc == 0) {
            continue;
        }
        char buf[1024];
        const ssize_t n = ::read(pipeFds[0], buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            break;
        }
        if (n == 0) {
            ended = true;
            break;
        }
        if (output.size() + std::size_t(n) > MaxFfprobeOutputBytes) {
            overflowed = true;
            break;
        }
        output.append(buf, std::size_t(n));
    }
    ::close(pipeFds[0]);
    const int status = reapChildBounded(pid, !ended, ended ? ChildStopGraceMs : 100);
    if (overflowed) {
        error = "ffprobe output exceeded size limit";
        return false;
    }
    if (!ended) {
        error = "ffprobe timed out inspecting " + inputPath;
        return false;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        error = "ffprobe failed to inspect video stream in " + inputPath;
        return false;
    }

    // Parse first non-empty line: "width,height,fps_num/fps_den"
    const std::size_t nl = output.find_first_of("\r\n");
    const std::string_view line =
        nl == std::string::npos ? std::string_view(output) : std::string_view(output).substr(0, nl);
    const std::size_t c1 = line.find(',');
    const std::size_t c2 = c1 == std::string_view::npos ? std::string_view::npos : line.find(',', c1 + 1);
    if (c1 == std::string_view::npos || c2 == std::string_view::npos) {
        error = "unexpected ffprobe output: " + std::string(line);
        return false;
    }
    std::uint32_t w = 0;
    std::uint32_t h = 0;
    if (!parsePositiveInt(line.substr(0, c1), w) || !parsePositiveInt(line.substr(c1 + 1, c2 - c1 - 1), h)) {
        error = "invalid dimensions from ffprobe";
        return false;
    }
    double fps = 60.0;
    (void)parseRateString(line.substr(c2 + 1), fps);
    outWidth = w;
    outHeight = h;
    outFps = std::clamp(fps, 1.0, MaxFps);
    return true;
}

bool spawnFfmpeg(const std::string& inputPath, std::uint32_t scaleWidth, std::uint32_t scaleHeight, bool loop,
                 pid_t& outPid, int& outReadFd, std::string& error)
{
    int pipeFds[2]{-1, -1};
    if (::pipe2(pipeFds, O_CLOEXEC) != 0) {
        error = std::string("pipe2 failed: ") + std::strerror(errno);
        return false;
    }
    std::vector<std::string> args = {"ffmpeg", "-nostdin", "-v", "error"};
    if (loop && inputPath != "-") {
        args.push_back("-stream_loop");
        args.push_back("-1");
    }
    if (scaleWidth == 0 || scaleHeight == 0) {
        // Match ffprobe's coded dimensions without implicit 90/270-degree transposition.
        args.push_back("-noautorotate");
    }
    args.push_back("-i");
    args.push_back(inputPath == "-" ? "pipe:0" : inputPath);
    if (scaleWidth > 0 && scaleHeight > 0) {
        args.push_back("-vf");
        args.push_back("scale=" + std::to_string(scaleWidth) + ":" + std::to_string(scaleHeight));
    }
    args.push_back("-f");
    args.push_back("rawvideo");
    args.push_back("-pix_fmt");
    args.push_back("rgba");
    args.push_back("pipe:1");

    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (std::string& s : args) {
        argv.push_back(s.data());
    }
    argv.push_back(nullptr);

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, pipeFds[1], STDOUT_FILENO);
    if (inputPath != "-") {
        posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    }
    posix_spawnattr_t attr;
    initChildSpawnAttr(attr);
    pid_t pid = -1;
    const int rc = ::posix_spawnp(&pid, "ffmpeg", &actions, &attr, argv.data(), environ);
    posix_spawnattr_destroy(&attr);
    posix_spawn_file_actions_destroy(&actions);
    ::close(pipeFds[1]);
    if (rc != 0) {
        ::close(pipeFds[0]);
        error = std::string("cannot run ffmpeg: ") + std::strerror(rc);
        return false;
    }
    outPid = pid;
    outReadFd = pipeFds[0];
    return true;
}

bool readExactFrame(int fd, std::uint8_t* dst, std::size_t bytes, const std::function<bool()>& onIdle, bool& eof,
                    std::string& error)
{
    eof = false;
    std::size_t got = 0;
    while (got < bytes) {
        if (Tty::signalPending()) {
            eof = true;
            return true;
        }
        struct pollfd pfd{};
        pfd.fd = fd;
        pfd.events = POLLIN;
        const int prc = ::poll(&pfd, 1, 25);
        if (prc < 0) {
            if (errno == EINTR) {
                continue;
            }
            error = std::string("poll on input failed: ") + std::strerror(errno);
            return false;
        }
        if (prc == 0) {
            if (onIdle && !onIdle()) {
                eof = true;
                return true;
            }
            continue;
        }
        const ssize_t n = ::read(fd, dst + got, bytes - got);
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            error = std::string("read from input failed: ") + std::strerror(errno);
            return false;
        }
        if (n == 0) {
            eof = true;
            return true;
        }
        got += std::size_t(n);
    }
    return true;
}

std::pair<int, int> computePlacementCells(std::uint32_t widthPx, std::uint32_t heightPx, int requestedCols,
                                          int requestedRows, std::uint16_t cellW, std::uint16_t cellH)
{
    int termCols = 80;
    int termRows = 24;
    struct winsize ws{};
    if (::ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0) {
        termCols = std::min(int(ws.ws_col), MaxGridCells);
        termRows = std::min(int(ws.ws_row), MaxGridCells);
    }
    const double cw = cellW > 0 ? double(cellW) : 9.0;
    const double ch = cellH > 0 ? double(cellH) : 18.0;
    if (requestedCols > 0 && requestedRows > 0) {
        return {std::clamp(requestedCols, 1, MaxGridCells), std::clamp(requestedRows, 1, MaxGridCells)};
    }
    if (requestedCols > 0) {
        const double pxW = double(requestedCols) * cw;
        const double pxH = pxW * double(heightPx) / double(std::max<std::uint32_t>(1, widthPx));
        const double derivedRows = std::clamp(pxH / ch, 1.0, double(MaxGridCells));
        return {std::clamp(requestedCols, 1, MaxGridCells), int(std::lround(derivedRows))};
    }
    if (requestedRows > 0) {
        const double pxH = double(requestedRows) * ch;
        const double pxW = pxH * double(widthPx) / double(std::max<std::uint32_t>(1, heightPx));
        const double derivedCols = std::clamp(pxW / cw, 1.0, double(MaxGridCells));
        return {int(std::lround(derivedCols)), std::clamp(requestedRows, 1, MaxGridCells)};
    }
    const int availCols = std::max(1, termCols);
    const int availRows = std::max(1, termRows - 1);
    const double maxPxW = double(availCols) * cw;
    const double maxPxH = double(availRows) * ch;
    const double scale = std::min({1.0, maxPxW / double(widthPx), maxPxH / double(heightPx)});
    const int cols = std::clamp(int(std::ceil(double(widthPx) * scale / cw)), 1, availCols);
    const int rows = std::clamp(int(std::ceil(double(heightPx) * scale / ch)), 1, availRows);
    return {cols, rows};
}

int runMediaStream(int argc, char** argv)
{
    std::string format = "auto";
    std::uint32_t reqWidth = 0;
    std::uint32_t reqHeight = 0;
    double reqFps = 0.0;
    int reqCols = 0;
    int reqRows = 0;
    int slots = 3;
    int timeoutMs = 10000;
    bool loop = false;
    bool noPlace = false;
    std::string inputPath;

    bool optionsEnded = false;
    for (int i = 0; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (!optionsEnded && arg == "--") {
            optionsEnded = true;
            continue;
        }
        if (!optionsEnded && (arg == "-h" || arg == "--help")) {
            std::fputs(streamUsage().c_str(), stdout);
            return 0;
        }
        auto takeValue = [&](std::string_view opt, std::string_view& val) -> bool {
            const std::size_t eq = arg.find('=');
            if (eq != std::string_view::npos) {
                val = arg.substr(eq + 1);
                return true;
            }
            if (i + 1 >= argc) {
                report("media stream", "missing value for " + std::string(opt));
                return false;
            }
            val = argv[++i];
            return true;
        };
        if (!optionsEnded && arg.starts_with("--")) {
            if (arg == "--loop") {
                loop = true;
                continue;
            }
            if (arg == "--no-place") {
                noPlace = true;
                continue;
            }
            const std::string_view name = arg.substr(0, arg.find('='));
            std::string_view val;
            if (name == "--format") {
                if (!takeValue(name, val)) {
                    return 2;
                }
                if (val != "auto" && val != "rgba") {
                    report("media stream", "invalid --format (expected auto or rgba)");
                    return 2;
                }
                format = std::string(val);
            } else if (name == "--width") {
                if (!takeValue(name, val)) {
                    return 2;
                }
                if (!parsePositiveInt(val, reqWidth)) {
                    report("media stream", "invalid --width");
                    return 2;
                }
            } else if (name == "--height") {
                if (!takeValue(name, val)) {
                    return 2;
                }
                if (!parsePositiveInt(val, reqHeight)) {
                    report("media stream", "invalid --height");
                    return 2;
                }
            } else if (name == "--fps") {
                if (!takeValue(name, val)) {
                    return 2;
                }
                if (!parseRateString(val, reqFps) || reqFps < MinFps || reqFps > MaxFps) {
                    report("media stream", "invalid --fps (expected 0.01 to 240)");
                    return 2;
                }
            } else if (name == "--cols") {
                if (!takeValue(name, val)) {
                    return 2;
                }
                if (!parsePositiveInt(val, reqCols) || reqCols > MaxGridCells) {
                    report("media stream", "invalid --cols (expected 1 to 16384)");
                    return 2;
                }
            } else if (name == "--rows") {
                if (!takeValue(name, val)) {
                    return 2;
                }
                if (!parsePositiveInt(val, reqRows) || reqRows > MaxGridCells) {
                    report("media stream", "invalid --rows (expected 1 to 16384)");
                    return 2;
                }
            } else if (name == "--slots") {
                if (!takeValue(name, val)) {
                    return 2;
                }
                if (!parsePositiveInt(val, slots) || slots < 2 || slots > 8) {
                    report("media stream", "invalid --slots (expected 2 to 8)");
                    return 2;
                }
            } else if (name == "--timeout") {
                if (!takeValue(name, val)) {
                    return 2;
                }
                if (!parsePositiveInt(val, timeoutMs)) {
                    report("media stream", "invalid --timeout");
                    return 2;
                }
            } else {
                report("media stream", "unknown option: " + std::string(arg));
                return 2;
            }
            continue;
        }
        if (!optionsEnded && arg.size() > 1 && arg.front() == '-') {
            report("media stream", "unknown option: " + std::string(arg));
            return 2;
        }
        if (!inputPath.empty()) {
            report("media stream", "expected a single input path");
            return 2;
        }
        inputPath = std::string(arg);
    }

    if (inputPath.empty()) {
        std::fputs(streamUsage().c_str(), stderr);
        return 2;
    }

    Tty::watchSignals();

    std::string socketPath;
    Media::Token token{};
    std::string error;
    if (!discoverMediaSocket(socketPath, token, timeoutMs, error)) {
        report("media stream", error);
        return 1;
    }

    SidebandClient client;
    client.setStopCheck([] {
        return Tty::signalPending();
    });
    if (!client.connect(socketPath, token, timeoutMs, error)) {
        report("media stream", error);
        return 1;
    }
    if ((client.capabilities().transportFlags & Media::TransportFlag::Pool) == 0) {
        report("media stream", "sideband video pools are only supported on local Afterglow panes");
        return 1;
    }

    const std::uint32_t maxDim = client.capabilities().maxDimPx;
    if (reqWidth > maxDim || reqHeight > maxDim) {
        report("media stream", "video dimensions exceed terminal limit");
        return 1;
    }

    std::uint32_t width = reqWidth;
    std::uint32_t height = reqHeight;
    double fps = reqFps > 0.0 ? reqFps : 60.0;

    if (format == "rgba") {
        if (width == 0 || height == 0) {
            report("media stream", "--format rgba requires both --width and --height");
            return 2;
        }
    } else {
        if (inputPath == "-") {
            if (width == 0 || height == 0) {
                report("media stream", "--format auto with '-' requires --width and --height");
                return 2;
            }
        } else {
            std::uint32_t probedW = 0;
            std::uint32_t probedH = 0;
            double probedFps = 60.0;
            if (!probeWithFfprobe(inputPath, timeoutMs, probedW, probedH, probedFps, error)) {
                report("media stream", error);
                return 1;
            }
            if (width == 0 && height == 0) {
                width = probedW;
                height = probedH;
            } else if (width == 0) {
                const double scaledW = double(probedW) * double(height) / double(probedH);
                if (!std::isfinite(scaledW) || scaledW < 1.0 || scaledW > double(maxDim)) {
                    report("media stream", "scaled video width exceeds terminal limit");
                    return 1;
                }
                width = std::uint32_t(std::lround(scaledW));
            } else if (height == 0) {
                const double scaledH = double(probedH) * double(width) / double(probedW);
                if (!std::isfinite(scaledH) || scaledH < 1.0 || scaledH > double(maxDim)) {
                    report("media stream", "scaled video height exceeds terminal limit");
                    return 1;
                }
                height = std::uint32_t(std::lround(scaledH));
            }
            if (reqFps <= 0.0) {
                fps = probedFps;
            }
        }
    }

    if (width == 0 || height == 0 || width > maxDim || height > maxDim) {
        report("media stream", "video dimensions exceed terminal limit");
        return 1;
    }

    const std::uint64_t stride = std::uint64_t(width) * 4u;
    std::uint64_t frameBytes64 = 0;
    if (!Media::checkedBufferBounds(std::numeric_limits<std::uint32_t>::max(), 0, stride, height, &frameBytes64)
        || frameBytes64 == 0) {
        report("media stream", "video frame size overflows 32-bit frame limit");
        return 1;
    }
    std::uint64_t poolBytes64 = 0;
    if (!Media::checkedBufferBounds(std::numeric_limits<std::size_t>::max(), 0, frameBytes64, std::uint64_t(slots),
                                    &poolBytes64)) {
        report("media stream", "video pool size overflow");
        return 1;
    }
    const std::size_t frameBytes = std::size_t(frameBytes64);
    const std::size_t poolBytes = std::size_t(poolBytes64);

    // Open input or spawn system ffmpeg only after all dimensions and bounds validate.
    int inputFd = -1;
    bool closeInputFd = false;
    pid_t ffmpegPid = -1;
    if (format == "rgba") {
        if (inputPath == "-") {
            inputFd = STDIN_FILENO;
        } else {
            inputFd = ::open(inputPath.c_str(), O_RDONLY | O_CLOEXEC);
            if (inputFd < 0) {
                report("media stream", "cannot open " + inputPath + ": " + std::strerror(errno));
                return 1;
            }
            closeInputFd = true;
        }
    } else {
        const std::uint32_t scaleW = (reqWidth > 0 || reqHeight > 0) ? width : 0;
        const std::uint32_t scaleH = (reqWidth > 0 || reqHeight > 0) ? height : 0;
        if (!spawnFfmpeg(inputPath, scaleW, scaleH, loop, ffmpegPid, inputFd, error)) {
            report("media stream", error);
            return 1;
        }
        closeInputFd = true;
    }

    auto cleanupInput = [&](bool checkFfmpegExit) -> bool {
        if (closeInputFd && inputFd >= 0) {
            ::close(inputFd);
            inputFd = -1;
        }
        if (ffmpegPid > 0) {
            const int status = reapChildBounded(ffmpegPid, !checkFfmpegExit, ChildStopGraceMs);
            ffmpegPid = -1;
            if (checkFfmpegExit && (!WIFEXITED(status) || WEXITSTATUS(status) != 0)) {
                return false;
            }
        }
        return true;
    };

    // Allocate ONE reusable memfd ring buffer sealed with F_SEAL_SHRINK | F_SEAL_SEAL.
    const int poolFd = Media::createReusablePoolMemfd("aglow-media-stream", poolBytes);
    if (poolFd < 0) {
        (void)cleanupInput(false);
        report("media stream", "cannot create sealed reusable memfd pool");
        return 1;
    }
    void* poolAddr = ::mmap(nullptr, poolBytes, PROT_READ | PROT_WRITE, MAP_SHARED, poolFd, 0);
    if (poolAddr == MAP_FAILED) {
        ::close(poolFd);
        (void)cleanupInput(false);
        report("media stream", std::string("mmap failed: ") + std::strerror(errno));
        return 1;
    }

    std::uint32_t streamId = 0;
    std::uint32_t imageId = 0;
    if (!client.openVideoStream(width, height, streamId, imageId, error)) {
        ::munmap(poolAddr, poolBytes);
        ::close(poolFd);
        (void)cleanupInput(false);
        report("media stream", error);
        return 1;
    }
    constexpr std::uint32_t kPoolId = 1;
    const bool poolOk = client.createPool(kPoolId, poolFd, poolBytes64, error);
    ::close(poolFd);
    if (!poolOk) {
        std::string ignore;
        (void)client.closeStream(streamId, Media::CloseReason::Error, ignore);
        ::munmap(poolAddr, poolBytes);
        (void)cleanupInput(false);
        report("media stream", error);
        return 1;
    }

    bool placed = false;
    if (!noPlace) {
        const auto [cols, rows] = computePlacementCells(
            width, height, reqCols, reqRows, client.capabilities().cellWidthPx, client.capabilities().cellHeightPx);
        Media::PlaceCommand cmd;
        cmd.imageId = imageId;
        cmd.cols = cols;
        cmd.rows = rows;
        cmd.placementId = 1;
        cmd.zIndex = 0;
        cmd.moveCursor = true;
        placed = writeStdoutAll(Media::formatPlace(cmd, false));
    }

    using Clock = std::chrono::steady_clock;
    const auto streamStart = Clock::now();
    const auto framePeriod = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / fps));
    auto nextFrameDue = streamStart;

    std::vector<std::uint64_t> slotFrameIds(std::size_t(slots), 0);
    std::uint64_t nextFrameId = 1;
    std::uint64_t framesReadSinceRewind = 0;
    bool visible = true;
    bool streamBroken = false;
    bool reachedNormalEof = false;
    int exitCode = 0;

    auto handleEvent = [&](const SidebandClient::StreamEvent& ev) {
        switch (ev.kind) {
        case SidebandClient::StreamEvent::Kind::FrameReleased:
            for (std::uint64_t& fid : slotFrameIds) {
                if (fid == ev.releasedFrameId) {
                    fid = 0;
                    break;
                }
            }
            break;
        case SidebandClient::StreamEvent::Kind::VisibilityChanged:
            visible = ev.visible;
            if (visible) {
                nextFrameDue = Clock::now();
            }
            break;
        case SidebandClient::StreamEvent::Kind::StreamClosed:
            streamBroken = true;
            break;
        case SidebandClient::StreamEvent::Kind::ServerError:
            report("media stream", ev.errorMessage);
            streamBroken = true;
            exitCode = 1;
            break;
        case SidebandClient::StreamEvent::Kind::None:
            break;
        }
    };

    auto drainEvents = [&](int waitMs) -> bool {
        SidebandClient::StreamEvent ev;
        if (!client.pollEvent(waitMs, ev, error)) {
            report("media stream", error);
            streamBroken = true;
            exitCode = 1;
            return false;
        }
        if (ev.kind != SidebandClient::StreamEvent::Kind::None) {
            handleEvent(ev);
            while (!streamBroken && !Tty::signalPending()) {
                if (!client.pollEvent(0, ev, error)) {
                    report("media stream", error);
                    streamBroken = true;
                    exitCode = 1;
                    return false;
                }
                if (ev.kind == SidebandClient::StreamEvent::Kind::None) {
                    break;
                }
                handleEvent(ev);
            }
        }
        return !streamBroken;
    };

    while (!Tty::signalPending() && !streamBroken) {
        if (!drainEvents(0)) {
            break;
        }
        if (!visible) {
            if (!drainEvents(100)) {
                break;
            }
            continue;
        }

        // Find a free ring buffer slot; wait for MEDIA_ACK(released_frame_id) if all are in flight.
        std::optional<std::size_t> freeSlot;
        while (!Tty::signalPending() && !streamBroken && visible) {
            for (std::size_t s = 0; s < slotFrameIds.size(); ++s) {
                if (slotFrameIds[s] == 0) {
                    freeSlot = s;
                    break;
                }
            }
            if (freeSlot) {
                break;
            }
            if (!drainEvents(16)) {
                break;
            }
        }
        if (!freeSlot || Tty::signalPending() || streamBroken) {
            continue;
        }

        auto* slotPtr = static_cast<std::uint8_t*>(poolAddr) + (*freeSlot * frameBytes);
        bool eof = false;
        const auto onReadIdle = [&]() -> bool {
            return drainEvents(0);
        };
        if (!readExactFrame(inputFd, slotPtr, frameBytes, onReadIdle, eof, error)) {
            report("media stream", error);
            exitCode = 1;
            break;
        }
        if (eof) {
            if (Tty::signalPending() || streamBroken) {
                break;
            }
            if (format == "rgba" && loop && inputPath != "-") {
                if (framesReadSinceRewind == 0) {
                    report("media stream", "input file is smaller than one RGBA8 frame");
                    exitCode = 1;
                    break;
                }
                if (::lseek(inputFd, 0, SEEK_SET) == 0) {
                    framesReadSinceRewind = 0;
                    continue;
                }
            }
            reachedNormalEof = true;
            break;
        }
        ++framesReadSinceRewind;

        // Pace frame delivery while continuing to process server ACKs and visibility updates.
        while (!Tty::signalPending() && !streamBroken && visible) {
            const auto now = Clock::now();
            if (now >= nextFrameDue) {
                break;
            }
            const auto remMs = std::chrono::duration_cast<std::chrono::milliseconds>(nextFrameDue - now).count();
            if (!drainEvents(int(std::max<long long>(1, std::min<long long>(remMs, 16))))) {
                break;
            }
        }
        if (Tty::signalPending() || streamBroken || !visible) {
            continue;
        }

        const std::uint64_t frameId = nextFrameId++;
        const auto ptsNs =
            std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - streamStart).count());
        Media::VideoFrame vf;
        vf.poolId = kPoolId;
        vf.offset = std::uint64_t(*freeSlot) * frameBytes64;
        vf.stride = std::uint32_t(stride);
        vf.size = std::uint32_t(frameBytes64);
        vf.frameId = frameId;
        vf.ptsNs = ptsNs;

        if (!client.sendVideoFrame(streamId, vf, error)) {
            report("media stream", error);
            exitCode = 1;
            break;
        }
        slotFrameIds[*freeSlot] = frameId;

        const auto now = Clock::now();
        nextFrameDue += framePeriod;
        if (now > nextFrameDue + framePeriod * 2) {
            nextFrameDue = now;
        }
    }

    if (placed) {
        (void)writeStdoutAll(Media::formatRemove(Media::RemoveCommand{imageId, 0}, false));
    }
    std::string closeErr;
    (void)client.closeStream(streamId, Media::CloseReason::Normal, closeErr);
    (void)client.destroyPool(kPoolId, closeErr);
    client.close();
    ::munmap(poolAddr, poolBytes);
    const bool checkFfmpeg = reachedNormalEof && !Tty::signalPending() && !streamBroken && exitCode == 0;
    if (!cleanupInput(checkFfmpeg)) {
        report("media stream", "ffmpeg exited with an error while decoding " + inputPath);
        exitCode = 1;
    }
    return exitCode;
}

} // namespace

int runMedia(int argc, char** argv)
{
    if (argc < 1) {
        std::fputs(mediaUsage().c_str(), stderr);
        return 2;
    }
    const std::string_view sub = argv[0];
    if (sub == "-h" || sub == "--help" || sub == "help") {
        if (argc > 1 && std::string_view(argv[1]) == "stream") {
            std::fputs(streamUsage().c_str(), stdout);
            return 0;
        }
        std::fputs(mediaUsage().c_str(), stdout);
        return 0;
    }
    if (sub == "stream") {
        return runMediaStream(argc - 1, argv + 1);
    }
    report("media", "unknown subcommand: " + std::string(sub));
    std::fputs(mediaUsage().c_str(), stderr);
    return 2;
}

} // namespace Aglow
