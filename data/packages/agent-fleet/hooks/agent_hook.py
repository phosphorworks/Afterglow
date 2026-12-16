# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
"""The hooks of Agent Fleet for coding agents (Claude Code, Antigravity and others).

aglow-agent-hook.sh and aglow-session-start.sh run this file with python3 -I:

    agent_hook.py report STATE [MESSAGE]   report a state: working, blocked, done, error or idle
    agent_hook.py hook [--wait]            a Claude Code hook event on stdin
    agent_hook.py agy                      an Antigravity hook event on stdin
    agent_hook.py session-start MODE       the card of SessionStart: MODE is auto, --claude or --agy
    agent_hook.py statusline [-- COMMAND...]
                                           the status line JSON of Claude Code on stdin

A state goes to Afterglow as an OSC 7501 report on the agent's terminal when the
hook can write to it, else through `aglow run agent-fleet report`. Subagents go
through `aglow run agent-fleet subagent`. Outside a pane of Afterglow nothing goes.
A hook event never fails the agent's action: the hook exits 0.

With --wait, a permission request and a question of Claude Code (both come as
PermissionRequest) also go to `aglow run agent-fleet request`, with the full
call. The dialog of the terminal shows at the same time, and the first answer
counts. The hook returns the answer of the "Needs you" tab as its decision.
With no answer there, it returns no decision. A
call that matches a secret pattern does not go to Afterglow, and neither does
a call over 1,000 bytes: the pane shows why, and the user answers in the terminal.

statusline sets the user variables agent_context and agent_limits from the
JSON, then gives the JSON to COMMAND and prints what COMMAND prints.
"""

import base64
import fcntl
import hashlib
import json
import os
import re
import select
import shutil
import signal
import stat
import subprocess
import sys
import tempfile
import time

STATES = ("working", "blocked", "done", "error", "idle")
# The longest message of a report, in characters. The terminal takes at most 2048 bytes.
MAX_MESSAGE = 400
# The most of a hook event that the hook reads, in bytes.
MAX_PAYLOAD = 4 * 1024 * 1024
# The state of an Antigravity pane older than this is from another session.
STATE_MAX_AGE = 24 * 3600
# The longest call that a request shows, in UTF-8 bytes. The hook sends a call
# whole or not at all: the user never allows a part that the tab does not show.
MAX_CALL = 1000
# The seconds that the `request` run has to say that it waits.
REQUEST_START = 10
# The longest wait for an answer that the hook accepts from Agent Fleet, in seconds.
MAX_REQUEST_WAIT = 3600
# The tasks of a session that the hook keeps for agent_progress.
MAX_TASKS = 256

_CONTROLS = re.compile(
    "[\x00-\x1f\x7f-\x9f؜‎‏‪-‮⁦-⁩  ]+"
)


def clean(text, limit=MAX_MESSAGE):
    """Text as a report gives it: no controls, no bidirectional controls, one line, at most limit characters."""
    out = _CONTROLS.sub(" ", str(text or "")).strip()
    out = re.sub(r" {2,}", " ", out)
    if len(out) > limit:
        out = out[: limit - 1] + "…"
    return out


def in_afterglow():
    return bool(
        os.environ.get("AFTERGLOW_PANE_ID")
        or os.environ.get("AFTERGLOW_SOCKET")
        or os.environ.get("TERM_PROGRAM") == "afterglow"
        or "afterglow" in os.environ.get("TERM", "").lower()
        or os.environ.get("AFTERGLOW_FORCE_OSC") == "1"
    )


def write_tty(data):
    """Writes to the controlling terminal. Returns False when there is none."""
    try:
        fd = os.open("/dev/tty", os.O_WRONLY | os.O_NOCTTY | os.O_CLOEXEC)
    except OSError:
        return False
    try:
        view = memoryview(data)
        while view:
            written = os.write(fd, view)
            view = view[written:]
        return True
    except OSError:
        return False
    finally:
        os.close(fd)


def run_quiet(argv, timeout=2):
    try:
        subprocess.run(
            argv,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            timeout=timeout,
            check=False,
        )
    except (OSError, subprocess.SubprocessError):
        pass


def can_run_aglow():
    return bool(os.environ.get("AFTERGLOW_PANE_ID")) and shutil.which("aglow") is not None


def b64(text):
    return base64.b64encode(text.encode("utf-8")).decode("ascii")


def emit_status(state, message="", kind=""):
    """Reports the state of the agent: one OSC 7501 report, else one aglow run.
    kind tells why a blocked agent waits: permission or question."""
    if state not in STATES or not in_afterglow():
        return
    msg = clean(message)
    body = "state=" + state
    if state == "blocked" and kind in ("permission", "question"):
        body += ":kind=" + kind
    if msg:
        body += ":msg=" + b64(msg)
    if write_tty(("\x1b]7501;" + body + "\x07").encode("ascii")):
        return
    if can_run_aglow():
        run_quiet(["aglow", "run", "agent-fleet", "report", state] + ([msg] if msg else []))


def set_user_vars(pairs, clear=()):
    """Sets user variables of the pane: OSC 1337 SetUserVar, else afterglow ctl.
    A variable with no value is left as it is, unless clear names it: then it gets an empty value."""
    pairs = {k: clean(v, 64) for k, v in pairs.items() if v or k in clear}
    if not pairs or not in_afterglow():
        return
    data = "".join("\x1b]1337;SetUserVar={}={}\x07".format(k, b64(v)) for k, v in pairs.items())
    if write_tty(data.encode("ascii")):
        return
    if os.environ.get("AFTERGLOW_PANE_ID") and shutil.which("afterglow"):
        run_quiet(["afterglow", "ctl", "set-user-var"] + ["{}={}".format(k, v) for k, v in pairs.items()])


def emit_subagent(args):
    if in_afterglow() and can_run_aglow():
        run_quiet(["aglow", "run", "agent-fleet", "subagent"] + [str(a) for a in args])


def agent_name_var():
    name = os.environ.get("AFTERGLOW_AGENT_NAME", "")
    return {"agent_name": name} if name else {}


def short_path(p):
    return os.path.basename(p.rstrip("/")) or p if p else ""


# --- The call of a request, and the calls that stay out of Afterglow -----------

WITHHELD = "withheld, answer in the terminal"
TOO_LONG = "too long to show, answer in the terminal"
# A line break of a call, in the one line that a request shows.
LINE_BREAK = " ⏎ "

# A call that matches one of these patterns can hold a secret. The hook then
# sends no part of it: the user answers in the terminal, which shows the call.
# "TOKEN" in a name, but not a count of tokens: the word "tokens" alone, or after max or num (max_tokens=5).
_TOKEN_NAME = (
    r"(?!(?<=MAX_|MAX-|NUM_|NUM-)TOKENS(?![A-Z0-9_-]))(?!(?<![A-Z0-9_-])TOKENS(?![A-Z0-9_-]))TOKEN"
)

_SECRET_PATTERNS = [
    # Private keys.
    re.compile(r"-----BEGIN [A-Z0-9 ]*PRIVATE KEY"),
    # Tokens with a known form: GitHub, GitLab, Slack, AWS, OpenAI and Anthropic style keys, JWTs, Discord bots.
    re.compile(r"\bgh[pousr]_[A-Za-z0-9]{20,}"),
    re.compile(r"\bgithub_pat_[A-Za-z0-9_]{20,}"),
    re.compile(r"\bglpat-[A-Za-z0-9_-]{16,}"),
    re.compile(r"\bxox[abeprs]-[A-Za-z0-9-]{10,}"),
    re.compile(r"\b(?:AKIA|ASIA)[0-9A-Z]{16}\b"),
    re.compile(r"\bsk-[A-Za-z0-9_-]{20,}"),
    re.compile(r"\b[sr]k_(?:live|test)_[A-Za-z0-9]{10,}"),
    re.compile(r"\bAIza[0-9A-Za-z_-]{30,}"),
    re.compile(r"\bnpm_[A-Za-z0-9]{30,}"),
    re.compile(r"\beyJ[A-Za-z0-9_-]{8,}\.[A-Za-z0-9_-]{8,}\.[A-Za-z0-9_-]{4,}"),
    re.compile(r"\b[MNO][A-Za-z0-9_-]{23,}\.[A-Za-z0-9_-]{6}\.[A-Za-z0-9_-]{27,}"),
    # Secret values: an authorization header, a credential in a URL, an option or
    # an assignment whose name tells that its value is a secret.
    re.compile(r"(?i)\bauthorization\s*[:=]"),
    re.compile(r"(?i)\bbearer\s+[A-Za-z0-9._~+/=-]{16,}"),
    re.compile(r"[a-z][a-z0-9+.-]*://[^/\s:@]+:[^/\s@]+@"),
    re.compile(r"(?i)--?(?:password|passwd|pass|pwd|token|secret|api[-_]?key|access[-_]?key)(?:[= ]|$)"),
    re.compile(
        r"(?i)\b[A-Z0-9_]*(?:" + _TOKEN_NAME + r"|SECRET|PASSWORD|PASSWD|PASSPHRASE|[A-Z0-9]+_PWD|API_?KEY"
        r"|ACCESS_?KEY|PRIVATE_?KEY|CREDENTIALS?)[A-Z0-9_]*[\"']?\s*[=:]\s*\S"
    ),
    # A header whose name tells that its value is a secret (X-Api-Key: value).
    re.compile(
        r"(?i)\b[A-Z0-9-]*(?:API-?KEY|ACCESS-?KEY|PRIVATE-?KEY|" + _TOKEN_NAME + r"|SECRET|PASSWORD|PASSWD"
        r"|PASSPHRASE|CREDENTIALS?)[A-Z0-9-]*:\s*\S"
    ),
    # A user and a password in one option of an HTTP client (curl -u user:pass), also on a
    # continuation line, and programs that take or print secrets.
    re.compile(
        r"(?:^|[\s;&|(/\"'`])(?:curl|wget|http|https|xh)(?=\s|\\\r?\n)(?:\\\r?\n|[^\n])*?\s(?:-u|--user)[= ]?[^\s:]+:\S"
    ),
    re.compile(r"(?:^|[\s;&|(])(?:sshpass|printenv|gh\s+auth\s+token|docker\s+login|pass\s+show)(?:$|[\s;&|)])"),
    re.compile(r"(?:^|[;&|(\n]\s*)env\s*(?:$|[|>;&)\n])"),
    # Env lines and files: an env file, a key file or a credentials file by name.
    re.compile(r"(?:^|[\s/\"'=])\.env(?:rc|\.[A-Za-z0-9_.-]+)?(?:$|[\s\"';|&)])"),
    re.compile(r"(?:^|[\s/\"'=])(?!process\.env|import\.meta\.env)[A-Za-z0-9_.-]+\.env(?:$|[\s\"';|&)])"),
    re.compile(r"(?:^|[\s/\"'=])\.kube/config(?:$|[\s\"';|&)])"),
    re.compile(r"(?i)(?:^|[\s/\"'=])(?:id_(?:rsa|dsa|ecdsa|ed25519)|[^\s/]*\.pem|\.netrc|\.pgpass|credentials(?:\.json)?)(?:$|[\s\"';|&)])"),
]


def is_secret(text):
    """Whether a text matches a secret pattern."""
    text = str(text or "")
    return any(p.search(text) for p in _SECRET_PATTERNS)


# The tools that act on one file, of Claude Code and of Antigravity, and the names of their path.
_FILE_TOOLS = (
    "edit", "write", "read", "multiedit", "notebookedit", "edit_file", "write_file", "read_file",
    "replace_file_content", "multi_replace_file_content",
)
_PATH_KEYS = ("file_path", "notebook_path", "Path", "TargetFile", "path")


def file_path_of(tool_input):
    """The path of a file tool's input, or ""."""
    return next((str(tool_input[k]) for k in _PATH_KEYS if tool_input.get(k)), "")


def input_is_secret(name, tool_input):
    """Whether the input of a tool call matches a secret pattern. Each text of
    the input is checked as it is, with its line breaks, and each name with its
    value. For a file tool only the path counts: a request shows no content."""
    if name.lower() in _FILE_TOOLS and isinstance(tool_input, dict):
        return is_secret(file_path_of(tool_input))
    left = [200]  # the most values that the check reads

    def walk(value, depth):
        left[0] -= 1
        if left[0] < 0 or depth > 8:
            return True
        if isinstance(value, str):
            return is_secret(value)
        if isinstance(value, dict):
            for key, item in value.items():
                if isinstance(item, (str, int, float)) and not isinstance(item, bool) and is_secret("{}={}".format(key, item)):
                    return True
                if walk(item, depth + 1):
                    return True
            return False
        if isinstance(value, (list, tuple)):
            return any(walk(item, depth + 1) for item in value)
        return False

    return walk(tool_input, 0)


def one_line(text):
    """A text of several lines as one line, with a mark at each line break:
    the user sees that a call has more than one command."""
    lines = [clean(line, MAX_CALL + 8) for line in str(text or "").splitlines()]
    return LINE_BREAK.join(line for line in lines if line)


def call_text(name, tool_input):
    """The full call of a tool as a request shows it: the command of a shell
    tool, the file of a file tool, else the tool and its input as JSON. None
    for a call over MAX_CALL bytes: a request shows a call whole or not at all."""
    text = ""
    low = name.lower()
    if not isinstance(tool_input, dict):
        text = clean(name, MAX_CALL + 8)
    elif low in ("bash", "run_command"):
        text = one_line(tool_input.get("command") or tool_input.get("CommandLine") or "")
    elif low in _FILE_TOOLS:
        path = file_path_of(tool_input)
        text = one_line("{} {}".format(name, path)) if path else ""
    if not text and isinstance(tool_input, dict):
        try:
            body = json.dumps(tool_input, ensure_ascii=False, sort_keys=True)
        except (TypeError, ValueError):
            body = ""
        text = one_line("{} {}".format(name, body) if body not in ("", "{}") else name)
    return text if len(text.encode("utf-8")) <= MAX_CALL else None


def _die_with_parent():
    """Runs in the child before exec: the child gets SIGTERM when the hook ends."""
    try:
        import ctypes

        ctypes.CDLL(None, use_errno=True).prctl(1, signal.SIGTERM)  # PR_SET_PDEATHSIG
    except (OSError, AttributeError, ImportError):
        pass


class _Lines:
    """The lines of a pipe, each as a dict."""

    def __init__(self, stream):
        self.fd = stream.fileno()
        self.data = b""

    def read(self, seconds):
        """The next line, or None: no line in time, the end of the pipe, or no JSON object."""
        end = time.monotonic() + seconds
        while b"\n" not in self.data and len(self.data) < 256 * 1024:
            left = end - time.monotonic()
            if left <= 0:
                return None
            try:
                ready, _, _ = select.select([self.fd], [], [], left)
                chunk = os.read(self.fd, 65536) if ready else b""
            except OSError:
                return None
            if ready and not chunk:
                return None
            self.data += chunk
        line, _, self.data = self.data.partition(b"\n")
        try:
            parsed = json.loads(line.decode("utf-8", "replace"))
        except ValueError:
            return None
        return parsed if isinstance(parsed, dict) else None


def run_request(request, on_waiting):
    """Sends a request to Agent Fleet and waits for its answer.

    Runs `aglow run agent-fleet request` with the request on its stdin. The run
    prints one line when the request waits: on_waiting then reports the pane
    blocked, so that the reports from before the request never end it. The run
    prints the decision at its end. Returns the decision line as a dict, or None
    for no decision: no aglow, no window that shows the pane, a run that failed
    or gave no line in time. Any exit status but 0 is no decision.
    """
    if not (in_afterglow() and can_run_aglow()):
        return None
    try:
        proc = subprocess.Popen(
            ["aglow", "run", "agent-fleet", "request"],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            preexec_fn=_die_with_parent,
        )
    except (OSError, subprocess.SubprocessError):
        return None
    decision = None
    try:
        try:
            proc.stdin.write(json.dumps(request).encode("utf-8"))
            proc.stdin.close()
        except OSError:
            return None
        lines = _Lines(proc.stdout)
        first = lines.read(REQUEST_START)
        if first and first.get("waiting") is True:
            on_waiting()
            wait = first.get("wait_seconds")
            wait = wait if isinstance(wait, (int, float)) and 0 < wait <= MAX_REQUEST_WAIT else 30
            decision = lines.read(wait + 15)
        elif first and "decision" in first:
            decision = first
        if decision is not None:
            try:
                if proc.wait(timeout=5) != 0:
                    decision = None
            except subprocess.TimeoutExpired:
                decision = None
    finally:
        if proc.poll() is None:
            proc.terminate()
            try:
                proc.wait(timeout=2)
            except subprocess.TimeoutExpired:
                proc.kill()
        proc.stdout.close()
    return decision


def summarize_tool(name, tool_input):
    """A short text of a tool call for the status of the pane, which other
    programs can read: a summary that matches a secret pattern is withheld."""
    # Each text that the summary can show is checked whole: the cut of a summary can keep the start of a token.
    if isinstance(tool_input, dict) and any(is_secret(tool_input.get(key)) for key in _SUMMARY_KEYS):
        return "{}: withheld".format(clean(name, 24))
    return _summarize_tool(name, tool_input)


# The fields of a tool input that a summary shows a part of.
_SUMMARY_KEYS = (
    "toolSummary", "description", "command", "CommandLine", "pattern", "query", "Role", "subagent_type", "TypeName",
) + _PATH_KEYS


def _summarize_tool(name, tool_input):
    if not isinstance(tool_input, dict):
        return clean(name, 48)
    low = name.lower()
    if low in ("bash", "run_command"):
        summary = str(tool_input.get("toolSummary") or tool_input.get("description") or "").strip()
        if summary:
            return clean(summary, 48)
        cmd = str(tool_input.get("command") or tool_input.get("CommandLine") or "").strip()
        if cmd:
            return "Bash: " + clean(cmd.splitlines()[0], 40)
    if low in (
        "edit", "write", "read", "multiedit", "edit_file", "write_file", "read_file",
        "replace_file_content", "multi_replace_file_content",
    ):
        path = str(
            tool_input.get("file_path") or tool_input.get("Path") or tool_input.get("TargetFile") or tool_input.get("path") or ""
        )
        if path:
            return "{}: {}".format(name, clean(short_path(path), 40))
    if low.startswith("mcp__afterglow__"):
        return "Afterglow: " + clean(name[len("mcp__afterglow__"):], 32)
    if low in ("grep", "glob", "search_web"):
        pat = str(tool_input.get("pattern") or tool_input.get("query") or "")
        if pat:
            return "{}: {}".format(name, clean(pat, 36))
    if low in ("agent", "task", "invoke_subagent"):
        desc = str(
            tool_input.get("Role") or tool_input.get("description") or tool_input.get("subagent_type") or tool_input.get("TypeName") or ""
        )
        if desc:
            return "Subagent: " + clean(desc, 36)
    return clean(name, 48)


# A pull request that a command made or showed, and a server that listens.
_PR_COMMAND = re.compile(r"\b(gh\s+pr\s+(create|view)|glab\s+mr\s+(create|view))\b")
_PR_URL = re.compile(r"https://(?:github\.com/[^/\s]+/[^/\s]+/pull|gitlab\.[^/\s]+/\S+/-/merge_requests)/(\d+)\b")
_PORT_URL = re.compile(r"https?://(?:localhost|127\.0\.0\.1|0\.0\.0\.0|\[::1?\]):(\d{2,5})\b", re.IGNORECASE)
_PORT_LISTEN = re.compile(
    r"listening on\s+(?:port\s+(\d{2,5})\b|(?:https?://)?(?:\[[0-9A-Fa-f:]*\]|[A-Za-z0-9.\-]*):(\d{2,5})\b)",
    re.IGNORECASE,
)


def extract_enrichments(command, output):
    """The user variables agent_pr and agent_port from a command and its output."""
    found = {}
    if not output:
        return found
    if command and _PR_COMMAND.search(command):
        m = _PR_URL.search(output)
        if m:
            found["agent_pr"] = "#" + m.group(1)
    m = _PORT_URL.search(output) or _PORT_LISTEN.search(output)
    if m:
        port = int(next(g for g in m.groups() if g))
        if 80 <= port <= 65535:
            found["agent_port"] = str(port)
    return found


# --- The state of an Antigravity pane, for its subagents ---------------------


def state_dir():
    """$XDG_RUNTIME_DIR/afterglow-agent-fleet, private to the user, else None."""
    base = os.environ.get("XDG_RUNTIME_DIR", "")
    if not base or not os.path.isabs(base):
        return None
    path = os.path.join(base, "afterglow-agent-fleet")
    try:
        os.mkdir(path, 0o700)
    except FileExistsError:
        pass
    except OSError:
        return None
    try:
        info = os.lstat(path)
    except OSError:
        return None
    if not stat.S_ISDIR(info.st_mode) or info.st_uid != os.getuid() or info.st_mode & 0o077:
        return None
    return path


def state_paths(prefix="agy-", name=None):
    """The state file and its lock file of this pane, else (None, None). With
    name, the files of that name (a session of Claude Code) in place of the pane's."""
    pane = os.environ.get("AFTERGLOW_PANE_ID", "")
    directory = state_dir() if (pane or name) else None
    if not directory:
        return None, None
    # Pane IDs start again in each Afterglow process: its socket names the process.
    source = name if name else os.environ.get("AFTERGLOW_SOCKET", "") + "\0" + pane
    key = hashlib.sha256(source.encode()).hexdigest()[:24]
    return os.path.join(directory, prefix + key + ".json"), os.path.join(directory, prefix + key + ".lock")


class PaneState:
    """The state of the pane, locked from open to close so that two hooks do not lose a change."""

    def __init__(self, prefix="agy-", name=None):
        self.path, lock_path = state_paths(prefix, name)
        self.prefix = prefix
        self.lock = None
        self.data = {}
        if not self.path:
            return
        try:
            self.lock = os.open(lock_path, os.O_RDWR | os.O_CREAT | os.O_NOFOLLOW | os.O_CLOEXEC, 0o600)
            fcntl.flock(self.lock, fcntl.LOCK_EX)
        except OSError:
            self.close()
            self.path = None
            return
        try:
            fd = os.open(self.path, os.O_RDONLY | os.O_NOFOLLOW | os.O_CLOEXEC)
        except OSError:
            return
        with os.fdopen(fd, "rb") as f:
            info = os.fstat(f.fileno())
            if not stat.S_ISREG(info.st_mode) or time.time() - info.st_mtime > STATE_MAX_AGE:
                return
            try:
                data = json.loads(f.read(256 * 1024))
            except ValueError:
                return
            if isinstance(data, dict):
                self.data = data

    def save(self):
        if not self.path or self.lock is None:
            return
        directory = os.path.dirname(self.path)
        try:
            fd, tmp = tempfile.mkstemp(dir=directory, prefix="." + self.prefix, suffix=".tmp")
        except OSError:
            return
        try:
            with os.fdopen(fd, "w") as f:
                json.dump(self.data, f)
            os.replace(tmp, self.path)
        except OSError:
            try:
                os.unlink(tmp)
            except OSError:
                pass

    def close(self):
        if self.lock is not None:
            os.close(self.lock)
            self.lock = None

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()


def agy_env_root():
    raw = os.environ.get("ANTIGRAVITY_SOURCE_METADATA", "")
    if not raw:
        return ""
    try:
        meta = json.loads(raw)
    except ValueError:
        return ""
    return str(meta.get("rootConversationId") or "").strip() if isinstance(meta, dict) else ""


def agy_is_subagent(payload, conv_id, state):
    if payload.get("parentConversationId"):
        return True
    env_root = agy_env_root()
    if env_root and conv_id and conv_id != env_root:
        return True
    root = str(state.data.get("root_id") or "").strip()
    return bool(root and conv_id and conv_id != root)


def handle_agy(payload):
    ev = str(payload.get("hookEventName") or "")
    conv_id = str(payload.get("conversationId") or "").strip()
    with PaneState() as state:
        is_sub = agy_is_subagent(payload, conv_id, state)
        if is_sub:
            return handle_agy_subagent(payload, ev, conv_id, state)
        # The first conversation of a pane is its root, until a SessionStart names another.
        if conv_id and not state.data.get("root_id"):
            state.data["root_id"] = conv_id
            state.save()

    if ev == "PreInvocation":
        inv = payload.get("invocationNum")
        if inv is None or inv == 1:
            emit_subagent(["clear-finished"])
            set_user_vars(agent_name_var())
            emit_status("working", "Thinking…")
        return {"injectSteps": [], "terminationBehavior": ""}
    if ev == "PostToolUse":
        tc = payload.get("toolCall") if isinstance(payload.get("toolCall"), dict) else {}
        tname = str(tc.get("name") or "")
        targs = tc.get("args") if isinstance(tc.get("args"), dict) else {}
        if tname == "invoke_subagent":
            role = clean(targs.get("Role") or targs.get("TypeName") or "Subagent", 36)
            sub_type = clean(targs.get("TypeName") or "subagent", 24)
            sid = str(tc.get("id") or "sub:" + role)
            with PaneState() as state:
                pending = state.data.get("pending_roles") if isinstance(state.data.get("pending_roles"), list) else []
                pending.append({"sid": sid, "role": role})
                state.data["pending_roles"] = pending[-16:]
                state.save()
            emit_subagent(["start", sid, role, "Running ({})".format(sub_type)])
            emit_status("working", "Subagent: " + role)
        elif tname == "manage_subagents":
            act = str(targs.get("action") or "")
            if act == "kill_all":
                emit_subagent(["finish-all", "idle"])
            elif act == "kill":
                for cid in (targs.get("ConversationIds") or [])[:16]:
                    emit_subagent(["stop", str(cid), "idle"])
        elif tname == "swarm":
            # One entry for the whole swarm: a run of aglow for each worker
            # would hold the agent for seconds.
            act = str(targs.get("action") or "")
            sname = clean(targs.get("name") or "", 32)
            if act == "add" and sname:
                tasks = targs.get("tasks")
                n = targs.get("n")
                count = len(tasks) if isinstance(tasks, list) else (n if isinstance(n, int) and n > 0 else 1)
                brief = clean(targs.get("brief") or "Swarm worker", 40)
                emit_subagent(["start", "swarm:" + sname, sname, "{} workers: {}".format(count, brief)])
            elif act == "kill" and sname:
                emit_subagent(["stop", "swarm:" + sname, "idle"])
        elif tname == "run_workflow":
            wdesc = clean(targs.get("Description") or "Workflow", 36)
            emit_subagent(["start", str(tc.get("id") or "workflow"), wdesc, "Running the workflow"])
            emit_status("working", "Workflow: " + wdesc)
        elif tname:
            emit_status("working", summarize_tool(tname, targs))
        if tname == "run_command":
            output = payload.get("output") or tc.get("result") or ""
            set_user_vars(extract_enrichments(str(targs.get("CommandLine") or ""), str(output)[:256 * 1024]))
        return {}
    if ev == "Stop":
        reason = str(payload.get("terminationReason") or "")
        err = str(payload.get("error") or "")
        if reason == "ERROR" or err:
            emit_status("error", err or "The agent stopped with an error")
        elif reason == "USER_CANCELED":
            emit_subagent(["finish-all", "idle"])
            emit_status("idle")
        elif payload.get("fullyIdle") is False:
            emit_status("working", "Waiting for subagents")
        else:
            emit_subagent(["finish-all", "done", "Done"])
            emit_status("done", "Ready for review")
        return {"decision": "stop"}
    return {}


def handle_agy_subagent(payload, ev, conv_id, state):
    sub_id = conv_id or "subagent"
    roles = state.data.get("roles") if isinstance(state.data.get("roles"), dict) else {}
    sub_name = roles.get(sub_id) or ""
    # Sent after the lock goes: aglow run can take seconds, and the other
    # hooks of the pane wait for the lock.
    stopped = None
    if not sub_name:
        # The role that the root gave with invoke_subagent, in the order of the calls.
        pending = state.data.get("pending_roles") if isinstance(state.data.get("pending_roles"), list) else []
        if pending:
            claimed = pending.pop(0)
            if isinstance(claimed, dict):
                sub_name = str(claimed.get("role") or "")
                old_sid = str(claimed.get("sid") or "")
                if old_sid and old_sid != sub_id:
                    stopped = old_sid
            if sub_name:
                roles[sub_id] = sub_name
                state.data["roles"] = dict(list(roles.items())[-64:])
            state.data["pending_roles"] = pending
            state.save()
    state.close()
    if stopped:
        emit_subagent(["stop", stopped, "idle"])
    sub_name = clean(sub_name or payload.get("role") or payload.get("agentName") or "sub-" + sub_id[:6], 36)
    if ev == "PreInvocation":
        emit_subagent(["update", sub_id, "working", "--name", sub_name, "Thinking…"])
        return {"injectSteps": [], "terminationBehavior": ""}
    if ev == "PostToolUse":
        tc = payload.get("toolCall") if isinstance(payload.get("toolCall"), dict) else {}
        tname = str(tc.get("name") or "")
        if tname:
            emit_subagent(["update", sub_id, "working", "--name", sub_name, summarize_tool(tname, tc.get("args"))])
        return {}
    if ev == "Stop":
        reason = str(payload.get("terminationReason") or "")
        err = str(payload.get("error") or "")
        if reason == "ERROR" or err:
            emit_subagent(["stop", sub_id, "error", clean(err or "Subagent error", 80)])
        elif reason == "USER_CANCELED":
            emit_subagent(["stop", sub_id, "idle"])
        else:
            emit_subagent(["stop", sub_id, "done", "Done"])
        return {"decision": "stop"}
    return {}


# --- Claude Code ---------------------------------------------------------------


def claude_subagent_name(payload, aid, atype):
    direct = clean(payload.get("description") or "", 48)
    if direct:
        return direct
    candidates = []
    for key in ("agent_transcript_path", "transcript_path"):
        tp = str(payload.get(key) or "").strip()
        if tp.endswith(".jsonl") and os.path.isabs(tp):
            stem = tp[:-6]
            if aid and stem.endswith("/agent-" + aid):
                candidates.append(stem + ".meta.json")
            elif aid:
                candidates.append(stem + "/subagents/agent-" + aid + ".meta.json")
    for meta_path in candidates:
        try:
            with open(meta_path, "rb") as f:
                meta = json.loads(f.read(64 * 1024))
        except (OSError, ValueError):
            continue
        if isinstance(meta, dict):
            desc = clean(meta.get("description") or "", 48)
            if desc:
                return desc
    return atype or aid or "subagent"


def remove_old_states(directory):
    """Removes the task files of sessions that ended long ago. Their lock files
    stay: a hook of a long session can hold one, and a lock that goes would
    let two hooks of that session write at once."""
    now = time.time()
    try:
        names = os.listdir(directory)
    except OSError:
        return
    for name in names:
        if not (name.startswith("tasks-") and name.endswith(".json")):
            continue
        path = os.path.join(directory, name)
        try:
            info = os.lstat(path)
            if stat.S_ISREG(info.st_mode) and now - info.st_mtime > STATE_MAX_AGE:
                os.unlink(path)
        except OSError:
            pass


def claude_tasks(payload, completed):
    """TaskCreated and TaskCompleted: keeps the tasks of the session, and sets
    agent_progress (done/total) and agent_step (the subject of the oldest open task)."""
    session = str(payload.get("session_id") or "").strip()
    task_id = str(payload.get("task_id") or "").strip()
    if not session or not task_id or not in_afterglow():
        return
    subject = clean(payload.get("task_subject") or "", 64)
    with PaneState("tasks-", "claude-session\0" + session) as state:
        if not state.path:
            return
        new_session = not os.path.exists(state.path)
        tasks = [t for t in (state.data.get("tasks") or []) if isinstance(t, dict) and t.get("id")]
        known = next((t for t in tasks if t["id"] == task_id), None)
        if not completed and known is None and tasks and all(t.get("done") for t in tasks):
            # Every task of the last list is done: this task starts a new list.
            tasks = []
        if known is None:
            known = {"id": task_id, "subject": subject, "done": False}
            tasks.append(known)
            if len(tasks) > MAX_TASKS:
                tasks = tasks[-MAX_TASKS:]
        elif subject:
            known["subject"] = subject
        if completed:
            known["done"] = True
        state.data = {"tasks": tasks}
        state.save()
        if new_session:
            remove_old_states(os.path.dirname(state.path))
        done = sum(1 for t in tasks if t.get("done"))
        step = next((str(t.get("subject") or "") for t in tasks if not t.get("done")), "")
        # Under the lock: two task events at once set the variables in the order of their saves.
        set_user_vars({"agent_progress": "{}/{}".format(done, len(tasks)), "agent_step": step}, clear=("agent_step",))


def question_request(tool_input):
    """The questions of an AskUserQuestion call as a request gives them, or None
    for an input of another form or one that matches a secret pattern."""
    raw = tool_input.get("questions") if isinstance(tool_input, dict) else None
    if not isinstance(raw, list) or not 1 <= len(raw) <= 4:
        return None
    questions = []
    for item in raw:
        if not isinstance(item, dict):
            return None
        question = item.get("question")
        options = item.get("options")
        if not isinstance(question, str) or not question or not isinstance(options, list) or len(options) > 8:
            return None
        if len(question.encode("utf-8")) > 512 or _CONTROLS.search(question):
            return None
        labels = []
        for opt in options:
            label = opt.get("label") if isinstance(opt, dict) else None
            if not isinstance(label, str) or not label or len(label.encode("utf-8")) > 128 or _CONTROLS.search(label):
                return None
            labels.append({"label": label, "description": clean(opt.get("description") or "", 200)})
        questions.append({
            "question": question,
            "header": clean(item.get("header") or "", 32),
            "multi": item.get("multiSelect") is True,
            "options": labels,
        })
    if input_is_secret("AskUserQuestion", questions):
        return None
    return questions


def claude_question(tool_input, agent_id, label, report):
    """A question of Claude Code with --wait: the PermissionRequest of an
    AskUserQuestion call. The dialog of the terminal shows beside the request,
    and the first answer counts. Returns the answers as Claude Code takes them
    ({question text: answer}), or None for no answer from Afterglow.
    report(text) reports the pane blocked when the request waits."""
    questions = question_request(tool_input)
    if questions is None:
        return None
    request = {"v": 1, "kind": "question", "tool": "AskUserQuestion", "questions": questions}
    if agent_id:
        request.update({"agent": agent_id, "agent_name": label})
    decision = run_request(request, report)
    answers = decision.get("answers") if isinstance(decision, dict) and decision.get("decision") == "allow" else None
    asked = [q["question"] for q in questions]
    if isinstance(answers, dict) and all(isinstance(answers.get(q), str) and answers.get(q) for q in asked):
        return {q: answers[q] for q in asked}
    return None


def handle_claude(payload, wait=False):
    event = str(payload.get("hook_event_name") or "")
    agent_id = str(payload.get("agent_id") or "").strip()
    agent_type = clean(payload.get("agent_type") or "", 36)
    label = claude_subagent_name(payload, agent_id, agent_type) if agent_id else ""
    tool_name = str(payload.get("tool_name") or "")
    tool_input = payload.get("tool_input")

    def subagent_update(state, text):
        cmd = ["update", agent_id, state]
        if label:
            cmd += ["--name", label]
        emit_subagent(cmd + [text])

    if event == "SubagentStart":
        emit_subagent(["start", agent_id or "subagent", label or "subagent", "Starting…"])
    elif event == "SubagentStop":
        summary = clean(payload.get("last_assistant_message") or "", 48) or "Done"
        emit_subagent(["stop", agent_id or "subagent", "done", summary])
    elif event == "UserPromptSubmit":
        emit_subagent(["clear-finished"])
        set_user_vars(agent_name_var())
        emit_status("working", "Thinking…")
    elif event == "PreToolUse" and tool_name:
        if agent_id:
            subagent_update("working", summarize_tool(tool_name, tool_input))
        else:
            emit_status("working", summarize_tool(tool_name, tool_input))
    elif event == "PermissionRequest":
        is_question = tool_name == "AskUserQuestion"
        # Only a permission request shows the call. A question has its own form, and a plan stays in the terminal.
        shows_call = bool(tool_name) and not is_question and tool_name != "ExitPlanMode"
        call = call_text(tool_name, tool_input) if shows_call else ""
        secret = input_is_secret(tool_name, tool_input) or is_secret(call or "")
        if secret:
            detail = "Allow {}: {}".format(clean(tool_name, 32), WITHHELD)
        elif call is None:
            detail = "Allow {}: {}".format(clean(tool_name, 32), TOO_LONG)
        elif is_question:
            questions = tool_input.get("questions") if isinstance(tool_input, dict) else None
            first = questions[0] if isinstance(questions, list) and questions and isinstance(questions[0], dict) else {}
            detail = clean(first.get("question") or "Has a question", 80)
        else:
            detail = "Allow " + summarize_tool(tool_name, tool_input) if tool_name else "Needs approval"
        reported = []

        def report_blocked():
            reported.append(True)
            if agent_id:
                # Agent Fleet saves the text of a running subagent of a session pane: a question stays out of it.
                subagent_update("blocked", "Has a question" if is_question and not secret else detail)
            else:
                emit_status("blocked", detail, kind="question" if is_question else "permission")

        decision = None
        answers = None
        if wait and tool_name and not secret and call is not None:
            if is_question:
                answers = claude_question(tool_input, agent_id, label, report_blocked)
            elif shows_call:
                request = {"v": 1, "kind": "permission", "tool": clean(tool_name, 64), "text": call}
                if agent_id:
                    request.update({"agent": agent_id, "agent_name": label})
                decision = run_request(request, report_blocked)
        if not reported:
            report_blocked()
        behavior = decision.get("decision") if isinstance(decision, dict) else None
        if answers is not None:
            # The whole input goes back with the answers: updatedInput replaces the input.
            updated = dict(tool_input)
            updated["answers"] = answers
            print(json.dumps({
                "hookSpecificOutput": {
                    "hookEventName": "PermissionRequest",
                    "decision": {"behavior": "allow", "updatedInput": updated},
                }
            }))
        elif behavior == "allow":
            print(json.dumps({
                "hookSpecificOutput": {"hookEventName": "PermissionRequest", "decision": {"behavior": "allow"}}
            }))
        elif behavior == "deny":
            print(json.dumps({
                "hookSpecificOutput": {
                    "hookEventName": "PermissionRequest",
                    "decision": {"behavior": "deny", "message": "The user denied this call in Afterglow."},
                }
            }))
    elif event in ("PostToolUseFailure", "PermissionDenied") and tool_name:
        # The call failed, or Claude Code denied it: the agent goes on.
        if agent_id:
            subagent_update("working", summarize_tool(tool_name, tool_input))
        else:
            emit_status("working", summarize_tool(tool_name, tool_input))
    elif event == "PostToolUse" and tool_name:
        # After an approval the agent works again: the pane leaves blocked.
        if agent_id:
            subagent_update("working", summarize_tool(tool_name, tool_input))
        else:
            emit_status("working", summarize_tool(tool_name, tool_input))
        if tool_name in ("Bash", "mcp__afterglow__run", "mcp__afterglow__wait"):
            resp = payload.get("tool_response")
            if isinstance(resp, dict):
                output = "\n".join(str(resp.get(k) or "") for k in ("stdout", "stderr", "content"))
            else:
                output = resp if isinstance(resp, str) else ""
            command = str(tool_input.get("command") or "") if isinstance(tool_input, dict) else ""
            set_user_vars(extract_enrichments(command, output[:256 * 1024]))
    elif event == "Notification":
        # idle_prompt comes a while after Stop: the done state of Stop stays.
        ntype = str(payload.get("notification_type") or "")
        if ntype in ("permission_prompt", "elicitation_dialog"):
            emit_status(
                "blocked",
                payload.get("message") or payload.get("title") or "Needs input",
                kind="permission" if ntype == "permission_prompt" else "question",
            )
    elif event == "TaskCreated":
        claude_tasks(payload, False)
    elif event == "TaskCompleted":
        claude_tasks(payload, True)
    elif event == "Stop":
        if agent_id:
            emit_subagent(["stop", agent_id, "done", "Done"])
        else:
            emit_status("done", "Ready for review")


# --- The status line of Claude Code ----------------------------------------------


def _percent(value):
    """A percentage from 0 to 100 as an integer text, or "" for another value."""
    if isinstance(value, bool) or not isinstance(value, (int, float)) or value != value or not 0 <= value <= 100:
        return ""
    return str(int(round(value)))


def statusline_vars(data):
    """The user variables of a status line JSON. agent_context is the used part
    of the context window in percent. agent_limits has one part for each usage
    window that the JSON gives: "5h:PERCENT:RESET" and "7d:PERCENT:RESET", with
    the reset time in seconds since the epoch. A field that the JSON does not
    give leaves its variable out."""
    found = {}
    window = data.get("context_window")
    context = _percent(window.get("used_percentage")) if isinstance(window, dict) else ""
    if context:
        found["agent_context"] = context
    limits = data.get("rate_limits")
    parts = []
    for key, name in (("five_hour", "5h"), ("seven_day", "7d")):
        entry = limits.get(key) if isinstance(limits, dict) else None
        used = _percent(entry.get("used_percentage")) if isinstance(entry, dict) else ""
        if not used:
            continue
        reset = entry.get("resets_at")
        reset = str(int(reset)) if isinstance(reset, (int, float)) and not isinstance(reset, bool) and 0 < reset < 1e11 else ""
        parts.append("{}:{}:{}".format(name, used, reset))
    if parts:
        found["agent_limits"] = ",".join(parts)
    return found


def statusline(argv):
    """Reads the status line JSON, sets the variables, and gives the same JSON to the next command."""
    raw = b""
    if sys.stdin is not None and not sys.stdin.isatty():
        try:
            raw = sys.stdin.buffer.read(MAX_PAYLOAD)
        except OSError:
            raw = b""
    try:
        data = json.loads(raw.decode("utf-8", "replace")) if raw.strip() else {}
    except ValueError:
        data = {}
    try:
        if isinstance(data, dict):
            set_user_vars(statusline_vars(data))
    except Exception:  # noqa: BLE001 - the status line of the user still shows
        pass
    command = argv[1:] if argv[:1] == ["--"] else argv
    if not command:
        return 0
    try:
        done = subprocess.run(command, input=raw, check=False, preexec_fn=_die_with_parent)
    except OSError as error:
        sys.stderr.write("aglow-agent-hook: cannot run {}: {}\n".format(command[0], error))
        return 127
    return done.returncode if done.returncode >= 0 else 1


# --- SessionStart --------------------------------------------------------------

CARD_MAIN = """{header}
Use Afterglow (the `afterglow` MCP tools, `afterglow ctl` or `aglow`) instead of one-shot shell commands when it helps:
- Interactive programs (gdb, lldb, REPLs, psql, ssh, TUIs): MCP `open_pane`, `send`, `wait` and `read`, or `afterglow ctl split`, `send-text`, `wait` and `get-text`.
- Dev servers, build watchers and emulators: start them in their own pane and `wait` until they are ready. The logs stay, and the user can attach with `afterglow mux attach NAME`.
- Errors in other panes: `afterglow ctl ls` and `afterglow ctl get-text --pane N --last-output`.
- Screenshots and previews: MCP `screenshot`, `afterglow ctl screenshot FILE`, or `aglow run agent-fleet render-preview PATH_OR_URL`.
- Status for the Agent Fleet sidebar: `aglow run agent-fleet report STATE "MESSAGE"` (working, blocked, done or error), `afterglow ctl set-user-var agent_progress=2/5 agent_pr=#N agent_port=PORT`, and `aglow run agent-fleet subagent start|update|stop`.
Load the `afterglow-terminal` skill for terminal work with several steps."""

CARD_SUBAGENT = """{header}
You are a subagent in an Afterglow workspace that you share with other agents:
- With the `afterglow` MCP tools, open a tab of your own (`open_pane` with `where="tab"`), and do not write into panes that you did not open. Close only your own panes, and never pass `end_session=true`.
- Do not run `aglow run agent-fleet notify-done` or `report done`: they change the state of the parent's pane. The hooks report your state."""


def session_start(mode, payload):
    is_agy = mode == "--agy" or (mode == "auto" and "hookEventName" in payload)
    is_subagent = bool(payload.get("agent_id"))
    if is_agy and not is_subagent:
        conv_id = str(payload.get("conversationId") or "").strip()
        env_root = agy_env_root()
        # The event itself says whether a subagent starts. The stored root does
        # not: it can be the root of the session before this one.
        is_subagent = bool(payload.get("parentConversationId")) or bool(env_root and conv_id and conv_id != env_root)
        if not is_subagent and conv_id:
            with PaneState() as state:
                # A new root conversation starts a new state. The same root keeps its roles.
                if state.data.get("root_id") != conv_id:
                    state.data = {"root_id": conv_id}
                    state.save()

    parts = []
    if os.environ.get("AFTERGLOW_PANE_ID"):
        parts.append("pane=" + clean(os.environ["AFTERGLOW_PANE_ID"], 16))
    if os.environ.get("AFTERGLOW_SESSION"):
        parts.append("mux_session=" + clean(os.environ["AFTERGLOW_SESSION"], 64))
    if shutil.which("aglow"):
        parts.append("aglow=available")
    kind = "subagent" if is_subagent else "terminal"
    header = "Afterglow {} integration is active{}.".format(kind, " (" + ", ".join(parts) + ")" if parts else "")
    msg = (CARD_SUBAGENT if is_subagent else CARD_MAIN).format(header=header)
    if is_agy:
        print(json.dumps({"injectSteps": [{"systemMessage": {"systemMessage": msg}}]}))
    else:
        print(msg)


def read_payload():
    if sys.stdin is None or sys.stdin.isatty():
        return {}
    try:
        raw = sys.stdin.buffer.read(MAX_PAYLOAD)
        parsed = json.loads(raw.decode("utf-8", "replace")) if raw.strip() else {}
    except (OSError, ValueError):
        return {}
    return parsed if isinstance(parsed, dict) else {}


def main(argv):
    command = argv[1] if len(argv) > 1 else "hook"
    if command == "report":
        state = argv[2] if len(argv) > 2 else ""
        if state not in STATES:
            sys.stderr.write("usage: aglow-agent-hook.sh <working|blocked|done|error|idle> [MESSAGE...]\n")
            return 1
        set_user_vars(agent_name_var())
        emit_status(state, " ".join(argv[3:]))
        return 0
    if command == "session-start":
        mode = argv[2] if len(argv) > 2 else "auto"
        payload = read_payload()
        if not in_afterglow():
            if mode == "--agy":
                print("{}")
            return 0
        session_start(mode, payload)
        return 0
    if command == "statusline":
        return statusline(argv[2:])
    payload = read_payload()
    if command == "agy" or "hookEventName" in payload:
        out = handle_agy(payload)
        print(json.dumps(out if out is not None else {}))
        return 0
    handle_claude(payload, wait="--wait" in argv[2:])
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv))
    except Exception:  # noqa: BLE001 - a hook must never fail the agent's action
        if len(sys.argv) > 1 and sys.argv[1] == "agy":
            print("{}")
        sys.exit(0)
