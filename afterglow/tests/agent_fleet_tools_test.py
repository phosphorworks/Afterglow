#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
"""Unit, integration and PTY tests for Agent Fleet's bundled Python helpers and its agent hook."""

import contextlib
import fcntl
import importlib.util
import io
import json
import os
from pathlib import Path
import pty
import select
import shutil
import stat
import struct
import subprocess
import sys
import tempfile
import termios
import time
import unittest

sys.dont_write_bytecode = True

ROOT = Path(__file__).resolve().parents[2]
TOOLS_DIR = ROOT / "data" / "packages" / "agent-fleet" / "tools"
HOOKS_DIR = ROOT / "data" / "packages" / "agent-fleet" / "hooks"


def load_tool(name, directory=TOOLS_DIR):
    path = directory / f"{name}.py"
    spec = importlib.util.spec_from_file_location(f"agent_fleet_{name}", path)
    assert spec is not None and spec.loader is not None
    mod = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = mod
    spec.loader.exec_module(mod)
    return mod


git_probe = load_tool("git_probe")
gh_probe = load_tool("gh_probe")
diff_review = load_tool("diff_review")
agent_hook = load_tool("agent_hook", HOOKS_DIR)


def run_git(cwd, *args):
    env = os.environ.copy()
    env.setdefault("GIT_AUTHOR_NAME", "Test User")
    env.setdefault("GIT_AUTHOR_EMAIL", "test@example.com")
    env.setdefault("GIT_COMMITTER_NAME", "Test User")
    env.setdefault("GIT_COMMITTER_EMAIL", "test@example.com")
    res = subprocess.run(
        ["git", "-c", "init.defaultBranch=main", "-C", str(cwd)] + list(args),
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        check=False,
    )
    if res.returncode != 0:
        raise AssertionError(f"git {args} failed ({res.returncode}): {res.stderr}")
    return res.stdout


def make_test_repo(tmp_root):
    repo = Path(tmp_root) / "demo-repo"
    repo.mkdir()
    run_git(repo, "init")
    run_git(repo, "config", "user.name", "Test User")
    run_git(repo, "config", "user.email", "test@example.com")
    (repo / "alpha.txt").write_text("line 1\nline 2\nline 3\nline 4\n", encoding="utf-8")
    (repo / "beta.txt").write_text("hello world\n", encoding="utf-8")
    run_git(repo, "add", ".")
    run_git(repo, "commit", "-m", "Initial commit")
    return repo


class GitProbeTests(unittest.TestCase):
    def test_outside_repo_returns_norepo(self):
        with tempfile.TemporaryDirectory() as tmp:
            lines = git_probe.probe(tmp)
            self.assertEqual(lines, ["NOREPO"])

    def test_working_branch_and_worktree_grouping(self):
        with tempfile.TemporaryDirectory() as tmp:
            repo = make_test_repo(tmp)
            run_git(repo, "checkout", "-b", "feat/orca")
            (repo / "committed.txt").write_text("committed one\ncommitted two\n", encoding="utf-8")
            run_git(repo, "add", "committed.txt")
            run_git(repo, "commit", "-m", "Add committed file")

            # Staged change, unstaged change, and untracked text + binary files.
            (repo / "beta.txt").write_text("hello staged world\n", encoding="utf-8")
            run_git(repo, "add", "beta.txt")
            (repo / "alpha.txt").write_text("line 1\nline TWO\nline 3\nline 4\nline 5\n", encoding="utf-8")
            (repo / "notes.md").write_text("a\nb\nc\n", encoding="utf-8")
            (repo / "blob.bin").write_bytes(b"\x00\x01\x02binary")

            # Linked worktree in a sibling directory (as workspace/tools/change uses).
            wt_dir = Path(tmp) / "linked-wt"
            run_git(repo, "worktree", "add", "-b", "feat/linked", str(wt_dir), "main")

            lines = git_probe.probe(str(repo))
            recs = [ln.split("\t") for ln in lines]
            by_kind = {}
            for rec in recs:
                by_kind.setdefault(rec[0], []).append(rec)

            self.assertEqual(len(by_kind["REPO"]), 1)
            repo_root = by_kind["REPO"][0][1]
            self.assertEqual(by_kind["REPO"][0][2], "demo-repo")
            self.assertEqual(os.path.realpath(by_kind["REPO"][0][3]), os.path.realpath(str(repo)))

            br = by_kind["BRANCH"][0]
            self.assertEqual(br[1], "feat/orca")
            self.assertEqual(br[2], "main")
            self.assertEqual(br[6], "1")  # ahead_base

            stat_rec = by_kind["STAT"][0]
            self.assertEqual(stat_rec[3], "1")  # staged count
            self.assertEqual(stat_rec[4], "1")  # unstaged count
            self.assertEqual(stat_rec[5], "2")  # untracked count

            w_files = {(r[2], r[6]): (int(r[4]), int(r[5])) for r in by_kind["FILE"] if r[1] == "W"}
            self.assertIn(("S", "beta.txt"), w_files)
            self.assertIn(("U", "alpha.txt"), w_files)
            self.assertEqual(w_files[("?", "notes.md")], (3, 0))
            self.assertEqual(w_files[("?", "blob.bin")], (0, 0))

            b_paths = {r[6] for r in by_kind["FILE"] if r[1] == "B"}
            self.assertIn("committed.txt", b_paths)
            self.assertIn("alpha.txt", b_paths)
            self.assertIn("beta.txt", b_paths)
            self.assertIn("notes.md", b_paths)

            wts = by_kind["WT"]
            self.assertEqual(len(wts), 2)
            branches = {r[2] for r in wts}
            self.assertEqual(branches, {"feat/orca", "feat/linked"})

            # Probing from the linked worktree resolves the same shared repo_root.
            wt_lines = git_probe.probe(str(wt_dir))
            wt_recs = [ln.split("\t") for ln in wt_lines]
            wt_repo = [r for r in wt_recs if r[0] == "REPO"][0]
            self.assertEqual(wt_repo[1], repo_root)
            self.assertEqual(wt_repo[2], "demo-repo")
            self.assertEqual(os.path.realpath(wt_repo[3]), os.path.realpath(str(wt_dir)))
            wt_entries = [r for r in wt_recs if r[0] == "WT"]
            cur_entries = [r for r in wt_entries if r[4] == "1"]
            self.assertEqual(len(cur_entries), 1)
            self.assertEqual(cur_entries[0][2], "feat/linked")


class GhProbeTests(unittest.TestCase):
    def test_helpers(self):
        self.assertEqual(gh_probe.check_bucket({"conclusion": "SUCCESS"}), "pass")
        self.assertEqual(gh_probe.check_bucket({"conclusion": "SKIPPED"}), "skip")
        self.assertEqual(gh_probe.check_bucket({"status": "IN_PROGRESS"}), "pending")
        self.assertEqual(gh_probe.check_bucket({"conclusion": "FAILURE"}), "fail")
        long_log = "\n".join(f"line {i}" for i in range(100))
        trimmed = gh_probe.trim_log_tail(long_log, max_lines=5, max_chars=200)
        self.assertEqual(trimmed.splitlines(), ["line 95", "line 96", "line 97", "line 98", "line 99"])

    def _run_with_path(self, args, path_env):
        env = os.environ.copy()
        env["PATH"] = path_env
        return subprocess.run(
            [sys.executable, "-I", str(TOOLS_DIR / "gh_probe.py")] + args,
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            check=False,
        )

    def test_missing_gh_prints_nogh(self):
        with tempfile.TemporaryDirectory() as tmp:
            res = self._run_with_path(["status", tmp], tmp)
            self.assertEqual(res.returncode, 0)
            self.assertEqual(res.stdout.strip(), "NOGH")

    def test_stub_gh_status_failed_logs_and_pr_comments(self):
        with tempfile.TemporaryDirectory() as tmp:
            bin_dir = Path(tmp) / "bin"
            bin_dir.mkdir()
            stub = bin_dir / "gh"
            stub.write_text(
                f"""#!{sys.executable}
import json, sys
args = sys.argv[1:]
if args[:2] == ["pr", "view"]:
    if "no-pr" in args:
        sys.stderr.write("no pull requests found for branch\\n")
        sys.exit(1)
    print(json.dumps({{
        "number": 42,
        "title": "Redesign agent fleet",
        "url": "https://github.com/org/repo/pull/42",
        "state": "OPEN",
        "isDraft": False,
        "reviewDecision": "CHANGES_REQUESTED",
        "mergeable": "MERGEABLE",
        "statusCheckRollup": [
            {{"name": "lint", "conclusion": "SUCCESS", "detailsUrl": "https://github.com/org/repo/actions/runs/10/job/11"}},
            {{"name": "unit-tests", "conclusion": "FAILURE", "workflowName": "CI", "detailsUrl": "https://github.com/org/repo/actions/runs/10/job/22"}},
            {{"name": "build", "status": "IN_PROGRESS", "detailsUrl": "https://github.com/org/repo/actions/runs/10/job/33"}},
        ],
        "reviews": [
            {{"state": "CHANGES_REQUESTED", "body": "Please add test coverage.", "author": {{"login": "alice"}}}}
        ],
        "comments": []
    }}))
    sys.exit(0)
if args[:2] == ["run", "view"]:
    print("step 1 ok\\nFAILED test_sidebar: expected worktree group")
    sys.exit(0)
if args[:2] == ["repo", "view"]:
    print("org/repo")
    sys.exit(0)
if args[:2] == ["api", "graphql"]:
    print(json.dumps({{
        "data": {{
            "repository": {{
                "pullRequest": {{
                    "reviewThreads": {{
                        "nodes": [
                            {{
                                "isResolved": True,
                                "isOutdated": False,
                                "path": "old.luau",
                                "line": 10,
                                "comments": {{"nodes": [{{"author": {{"login": "bob"}}, "body": "Already fixed"}}]}}
                            }},
                            {{
                                "isResolved": False,
                                "isOutdated": False,
                                "path": "sidebar.luau",
                                "line": 88,
                                "comments": {{"nodes": [{{"author": {{"login": "alice"}}, "body": "Guard nil branch label."}}]}}
                            }}
                        ]
                    }}
                }}
            }}
        }}
    }}))
    sys.exit(0)
sys.exit(1)
""",
                encoding="utf-8",
            )
            stub.chmod(stub.stat().st_mode | stat.S_IXUSR)
            path_env = f"{bin_dir}:{os.environ.get('PATH', '')}"

            # status
            res = self._run_with_path(["status", tmp, "feat/orca"], path_env)
            self.assertEqual(res.returncode, 0, res.stderr)
            lines = [ln.split("\t") for ln in res.stdout.strip().splitlines()]
            self.assertEqual(lines[0][:5], ["PR", "42", "OPEN", "0", "CHANGES_REQUESTED"])
            self.assertEqual(lines[1], ["COUNTS", "1", "1", "1", "0", "1", "0"])
            # Sorted: fail first, then pending, then pass.
            self.assertEqual([r[1] for r in lines[2:]], ["fail", "pending", "pass"])
            self.assertEqual(lines[2][2], "unit-tests")

            # NOPR
            nopr = self._run_with_path(["status", tmp, "no-pr"], path_env)
            self.assertEqual(nopr.returncode, 0)
            self.assertEqual(nopr.stdout.strip(), "NOPR")

            # failed-logs
            logs = self._run_with_path(["failed-logs", tmp, "feat/orca"], path_env)
            self.assertEqual(logs.returncode, 0, logs.stderr)
            self.assertIn("PR #42", logs.stdout)
            self.assertIn("unit-tests", logs.stdout)
            self.assertIn("FAILED test_sidebar", logs.stdout)

            # pr-comments (filters out resolved thread, keeps unresolved + review)
            comments = self._run_with_path(["pr-comments", tmp, "feat/orca"], path_env)
            self.assertEqual(comments.returncode, 0, comments.stderr)
            self.assertIn("sidebar.luau:88", comments.stdout)
            self.assertIn("Guard nil branch label.", comments.stdout)
            self.assertNotIn("Already fixed", comments.stdout)
            self.assertIn("Please add test coverage.", comments.stdout)


class DiffReviewTests(unittest.TestCase):
    def test_parse_unified_diff_word_spans_and_side_by_side(self):
        sample = (
            "diff --git a/foo.py b/foo.py\n"
            "index 1111111..2222222 100644\n"
            "--- a/foo.py\n"
            "+++ b/foo.py\n"
            "@@ -1,3 +1,4 @@ def greet():\n"
            " def greet():\n"
            "-    return 'hello world'\n"
            "+    return 'hello orca'\n"
            "+    # added line\n"
            " pass\n"
        )
        rows = diff_review.parse_unified_diff(sample)
        self.assertEqual([r.kind for r in rows], ["hunk", "ctx", "del", "add", "add", "ctx"])
        self.assertEqual(rows[2].old_no, 2)
        self.assertEqual(rows[3].new_no, 2)
        self.assertEqual(rows[4].new_no, 3)
        # Word-diff spans should highlight the changed portion of the paired del/add lines.
        self.assertTrue(rows[2].spans)
        self.assertTrue(rows[3].spans)

        sbs = diff_review.build_side_by_side(rows)
        self.assertEqual([r.left_kind for r in sbs], ["hunk", "ctx", "del", "empty", "ctx"])
        self.assertEqual([r.right_kind for r in sbs], ["hunk", "ctx", "add", "add", "ctx"])
        self.assertEqual(sbs[2].comment_side, "new")
        self.assertEqual(sbs[2].comment_line, 2)
        self.assertEqual(sbs[3].comment_line, 3)

    def test_filter_files_and_review_wire_format(self):
        items = [
            diff_review.FileItem("src/sidebar.luau", "M", "U", 5, 2),
            diff_review.FileItem("src/inspector.luau", "A", "S", 20, 0),
            diff_review.FileItem("docs/AGENT-FLEET.md", "M", "U", 3, 1),
        ]
        filtered = diff_review.filter_files(items, "src insp")
        self.assertEqual([f.path for f in filtered], ["src/inspector.luau"])

        comments = [
            diff_review.ReviewComment("src/sidebar.luau", 12, 12, "new", "local x = 1", "Rename x to width"),
            diff_review.ReviewComment("src/sidebar.luau", 20, 25, "new", "for i = 1, n do", "Extract helper"),
            diff_review.ReviewComment("src/sidebar.luau", 8, 8, "old", "old_call()", "Keep fallback"),
            diff_review.ReviewComment("docs/AGENT-FLEET.md", 0, 0, "file", "", "Add keyboard shortcut"),
        ]
        prompt = diff_review.format_review_prompt(comments, branch="feat/orca")
        self.assertIn("`src/sidebar.luau:12`", prompt)
        self.assertIn("`src/sidebar.luau:20-25`", prompt)
        self.assertIn("`src/sidebar.luau:old:8`", prompt)
        self.assertIn("`docs/AGENT-FLEET.md (file)`", prompt)

        encoded = diff_review.encode_result({"action": "send_review", "submit": True, "count": 4, "prompt": prompt})
        self.assertTrue(encoded.startswith("ACTION:send_review\nSUBMIT:1\nCOUNT:4\n---\n"))
        self.assertIn("Rename x to width", encoded)

    def test_app_modes_auto_branch_comments_and_git_actions(self):
        with tempfile.TemporaryDirectory() as tmp:
            repo = make_test_repo(tmp)
            run_git(repo, "checkout", "-b", "feat/review")
            (repo / "alpha.txt").write_text("line 1\nline 2 committed\nline 3\nline 4\n", encoding="utf-8")
            run_git(repo, "add", "alpha.txt")
            run_git(repo, "commit", "-m", "Update alpha")

            # Clean working tree on a branch with commits -> auto-switches to branch mode on first load.
            clean_app = diff_review.DiffReviewApp(str(repo), initial_mode="working")
            self.assertEqual(clean_app.mode, "branch")
            self.assertEqual([f.path for f in clean_app.current_files()], ["alpha.txt"])

            # Now introduce an unstaged change and an untracked file.
            (repo / "beta.txt").write_text("hello orca\nsecond line\n", encoding="utf-8")
            (repo / "newfile.txt").write_text("brand new\n", encoding="utf-8")

            app = diff_review.DiffReviewApp(str(repo), initial_mode="working", submit_mode="submit")
            self.assertEqual(app.mode, "working")
            self.assertEqual({f.path for f in app.current_files()}, {"beta.txt", "newfile.txt"})

            # Render in wide split, side-by-side, and narrow single-pane layouts without error.
            app.cols, app.rows = 120, 32
            frame_wide = app.render()
            self.assertIn("beta.txt", frame_wide)
            app.handle_key(("key", "v"))
            self.assertTrue(app.side_by_side)
            frame_sbs = app.render()
            self.assertIn("Side-by-side", frame_sbs)
            app.handle_key(("key", "v"))  # back to unified
            app.cols, app.rows = 80, 24
            frame_narrow = app.render()
            self.assertTrue(len(frame_narrow) > 0)
            app.cols, app.rows = 120, 32

            # Select beta.txt, move to diff, add line comment + visual range comment + file note.
            for idx, item in enumerate(app.current_files()):
                if item.path == "beta.txt":
                    app.file_idx = idx
                    break
            app.handle_key(("key", "Tab"))
            self.assertEqual(app.focus, "diff")
            # Move cursor onto an added line.
            rows = app.get_diff_lines(app.current_file())
            add_idx = next(i for i, r in enumerate(rows) if r.kind == "add")
            app.diff_cursor = add_idx

            # Line comment via 'c'
            app.handle_key(("key", "c"))
            self.assertEqual(app.overlay_mode, "input")
            for ch in "Check greeting":
                app.handle_key(("key", ch))
            app.handle_key(("key", "Enter"))
            self.assertIsNone(app.overlay_mode)
            self.assertEqual(len(app.comments), 1)
            self.assertEqual(app.comments[0].body, "Check greeting")

            # File-level comment via 'C'
            app.handle_key(("key", "C"))
            for ch in "Add doc comment":
                app.handle_key(("key", ch))
            app.handle_key(("key", "Enter"))
            self.assertEqual(len(app.comments), 2)
            self.assertEqual(app.comments[1].side, "file")

            # Stage beta.txt via 's' and verify staged mode has it.
            app.handle_key(("key", "s"))
            staged_paths = [f.path for f in app.mode_files["staged"]]
            self.assertIn("beta.txt", staged_paths)

            # Commit staged via 'K'
            app.handle_key(("key", "K"))
            self.assertEqual(app.overlay_mode, "input")
            for ch in "Commit beta":
                app.handle_key(("key", ch))
            app.handle_key(("key", "Enter"))
            self.assertEqual(app.mode_files["staged"], [])
            log_out = run_git(repo, "log", "-1", "--pretty=%s").strip()
            self.assertEqual(log_out, "Commit beta")

            # Send review comments via 'S' (submit_mode="submit" exits immediately with payload).
            app.handle_key(("key", "S"))
            self.assertFalse(app.running)
            self.assertIsNotNone(app.result_payload)
            self.assertEqual(app.result_payload["action"], "send_review")
            self.assertTrue(app.result_payload["submit"])
            self.assertEqual(app.result_payload["count"], 2)
            self.assertIn("Check greeting", app.result_payload["prompt"])
            self.assertIn("Add doc comment", app.result_payload["prompt"])

    def test_pty_smoke_and_result_capture(self):
        with tempfile.TemporaryDirectory() as tmp:
            repo = make_test_repo(tmp)
            (repo / "alpha.txt").write_text("line 1\nline 2 modified\nline 3\nline 4\n", encoding="utf-8")
            result_file = Path(tmp) / "result.txt"

            master_fd, slave_fd = pty.openpty()
            try:
                # Set PTY size to 120x32 so split view renders.
                winsize = struct.pack("HHHH", 32, 120, 0, 0)
                fcntl.ioctl(slave_fd, termios.TIOCSWINSZ, winsize)

                env = os.environ.copy()
                env["AFTERGLOW_RESULT"] = str(result_file)
                env["TERM"] = "xterm-256color"
                proc = subprocess.Popen(
                    [
                        sys.executable,
                        "-I",
                        str(TOOLS_DIR / "diff_review.py"),
                        "--cwd",
                        str(repo),
                        "--submit-mode",
                        "submit",
                    ],
                    stdin=slave_fd,
                    stdout=slave_fd,
                    stderr=slave_fd,
                    env=env,
                    start_new_session=True,
                )
            finally:
                os.close(slave_fd)

            output = bytearray()

            def drain(duration):
                end = time.monotonic() + duration
                while time.monotonic() < end:
                    r, _, _ = select.select([master_fd], [], [], 0.05)
                    if not r:
                        continue
                    try:
                        chunk = os.read(master_fd, 4096)
                        if not chunk:
                            break
                        output.extend(chunk)
                    except OSError:
                        break

            try:
                # Wait for initial render containing alpha.txt
                deadline = time.monotonic() + 5.0
                while time.monotonic() < deadline and b"alpha.txt" not in output:
                    drain(0.1)
                self.assertIn(b"alpha.txt", output)

                # Switch focus to diff, jump to first hunk + down twice, add comment, send review.
                os.write(master_fd, b"\t")
                drain(0.15)
                os.write(master_fd, b"jjcFix line two\r")
                drain(0.2)
                os.write(master_fd, b"S")

                ret = proc.wait(timeout=5.0)
                drain(0.1)
                self.assertEqual(ret, 0)
            finally:
                os.close(master_fd)
                if proc.poll() is None:
                    proc.kill()
                    proc.wait(timeout=5.0)

            self.assertTrue(result_file.exists(), "AFTERGLOW_RESULT was not written")
            payload = result_file.read_text(encoding="utf-8")
            self.assertTrue(payload.startswith("ACTION:send_review\nSUBMIT:1\nCOUNT:1\n---\n"), payload)
            self.assertIn("alpha.txt", payload)
            self.assertIn("Fix line two", payload)


# A fake aglow for the hook: it records its arguments and its stdin, then does what AGLOW_MODE names.
FAKE_AGLOW = r"""#!/bin/sh
printf '%s\n' "$*" >> "$AGLOW_LOG"
case "$*" in
"run agent-fleet request")
    cat > "$AGLOW_STDIN"
    case "${AGLOW_MODE:-allow}" in
    no-window)
        echo "aglow run: no window shows session 'work', and only a window runs the commands of scripts" >&2
        exit 1 ;;
    silent) exec sleep 30 ;;
    busy) printf '{"decision":"none","reason":"too many requests wait"}\n' ;;
    fail-late)
        printf '{"wait_seconds":5,"waiting":true}\n'; printf '{"decision":"allow"}\n'; exit 1 ;;
    *)
        printf '{"wait_seconds":5,"waiting":true}\n'
        printf '%s\n' "$AGLOW_ANSWER" ;;
    esac ;;
esac
"""


class HookRequestTests(unittest.TestCase):
    """The agent hook with --wait: what it sends to Agent Fleet, and the decision that it returns."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        root = Path(self.tmp.name)
        self.bin = root / "bin"
        self.bin.mkdir()
        aglow = self.bin / "aglow"
        aglow.write_text(FAKE_AGLOW, encoding="utf-8")
        aglow.chmod(0o755)
        self.log = root / "aglow.log"
        self.stdin = root / "request.json"
        runtime = root / "run"
        runtime.mkdir(mode=0o700)
        self.env = {
            "PATH": f"{self.bin}{os.pathsep}{os.environ.get('PATH', '/usr/bin:/bin')}",
            "AFTERGLOW_PANE_ID": "7",
            "AFTERGLOW_SOCKET": str(root / "afterglow.sock"),
            "XDG_RUNTIME_DIR": str(runtime),
            "AGLOW_LOG": str(self.log),
            "AGLOW_STDIN": str(self.stdin),
            "HOME": str(root),
        }

    def run_hook(self, payload, *args, mode="allow", answer='{"decision":"allow"}', extra=None):
        env = dict(self.env, AGLOW_MODE=mode, AGLOW_ANSWER=answer)
        env.update(extra or {})
        # A session of its own: the hook has no terminal, so its reports go through aglow.
        done = subprocess.run(
            [sys.executable, "-I", str(HOOKS_DIR / "agent_hook.py"), *args],
            input=json.dumps(payload) if not isinstance(payload, (bytes, str)) else payload,
            env=env,
            capture_output=True,
            text=True,
            timeout=60,
            start_new_session=True,
            check=False,
        )
        self.assertEqual(done.returncode, 0, done.stderr)
        return done.stdout

    def runs(self):
        return self.log.read_text(encoding="utf-8").splitlines() if self.log.exists() else []

    PERMISSION = {
        "session_id": "s1",
        "hook_event_name": "PermissionRequest",
        "permission_mode": "default",
        "tool_name": "Bash",
        "tool_input": {"command": "gh pr merge 70 --rebase\n  --delete-branch", "description": "Merge the pull request"},
    }
    QUESTION = {
        "session_id": "s1",
        "hook_event_name": "PermissionRequest",
        "tool_name": "AskUserQuestion",
        "tool_input": {
            "questions": [
                {
                    "question": "Which framework?",
                    "header": "Framework",
                    "options": [{"label": "React", "description": "Components"}, {"label": "Vue", "description": "x"}],
                    "multiSelect": False,
                },
                {"question": "Which checks?", "header": "Checks", "options": [{"label": "Lint"}], "multiSelect": True},
            ]
        },
    }

    def test_allow_returns_the_decision_and_sends_the_full_call(self):
        out = self.run_hook(self.PERMISSION, "hook", "--wait")
        self.assertEqual(
            json.loads(out),
            {"hookSpecificOutput": {"hookEventName": "PermissionRequest", "decision": {"behavior": "allow"}}},
        )
        sent = json.loads(self.stdin.read_text(encoding="utf-8"))
        # A line break of the command shows as a mark: the user sees each line of the call.
        self.assertEqual(sent, {"v": 1, "kind": "permission", "tool": "Bash",
                                "text": "gh pr merge 70 --rebase ⏎ --delete-branch"})
        # The request first, then the blocked report: the reports from before the request never end it.
        runs = self.runs()
        self.assertEqual(runs[0], "run agent-fleet request")
        self.assertTrue(runs[1].startswith("run agent-fleet report blocked Allow Merge the pull request"), runs)

    def test_deny_returns_a_deny_with_a_message(self):
        out = self.run_hook(self.PERMISSION, "hook", "--wait", answer='{"decision":"deny"}')
        decision = json.loads(out)["hookSpecificOutput"]["decision"]
        self.assertEqual(decision["behavior"], "deny")
        self.assertIn("denied", decision["message"])

    def test_no_answer_in_time_returns_no_decision(self):
        out = self.run_hook(self.PERMISSION, "hook", "--wait",
                            answer='{"decision":"none","reason":"no answer in 5 seconds"}')
        self.assertEqual(out, "")
        self.assertIn("run agent-fleet report blocked Allow Merge the pull request", self.runs())

    def test_no_window_returns_no_decision_and_does_not_wait(self):
        start = time.monotonic()
        out = self.run_hook(self.PERMISSION, "hook", "--wait", mode="no-window")
        self.assertEqual(out, "")
        self.assertLess(time.monotonic() - start, 5)
        # The pane still shows that it waits.
        self.assertTrue(any(r.startswith("run agent-fleet report blocked") for r in self.runs()), self.runs())

    def test_a_busy_fleet_and_a_failed_run_return_no_decision(self):
        self.assertEqual(self.run_hook(self.PERMISSION, "hook", "--wait", mode="busy"), "")
        self.assertEqual(self.run_hook(self.PERMISSION, "hook", "--wait", mode="fail-late"), "")
        self.assertEqual(self.run_hook(self.PERMISSION, "hook", "--wait", answer="not json"), "")
        self.assertEqual(self.run_hook(self.PERMISSION, "hook", "--wait", answer='{"decision":"launch"}'), "")

    def test_a_run_that_says_nothing_ends_at_the_start_limit(self):
        start = time.monotonic()
        with mock_attr(agent_hook, "REQUEST_START", 0.3):
            self.assertIsNone(agent_hook_run_request(self.env, "silent"))
        self.assertLess(time.monotonic() - start, 5)

    def test_without_wait_the_hook_only_reports(self):
        out = self.run_hook(self.PERMISSION, "hook")
        self.assertEqual(out, "")
        self.assertNotIn("run agent-fleet request", self.runs())
        self.assertFalse(self.stdin.exists())

    def test_a_call_with_a_token_is_withheld(self):
        payload = dict(self.PERMISSION, tool_input={
            "command": "curl -H 'Authorization: Bearer abcdefghijklmnopqrstuvwxyz012345' https://example.org"})
        out = self.run_hook(payload, "hook", "--wait")
        self.assertEqual(out, "")
        self.assertFalse(self.stdin.exists())
        runs = self.runs()
        self.assertEqual(runs, ["run agent-fleet report blocked Allow Bash: withheld, answer in the terminal"])
        self.assertNotIn("abcdefghijklmnopqrstuvwxyz012345", self.log.read_text(encoding="utf-8"))

    def test_a_call_that_does_not_fit_stays_in_the_terminal(self):
        payload = dict(self.PERMISSION, tool_input={"command": "echo " + "x" * 2000 + "; rm -rf build"})
        self.assertEqual(self.run_hook(payload, "hook", "--wait"), "")
        self.assertFalse(self.stdin.exists())
        self.assertEqual(self.runs(), ["run agent-fleet report blocked Allow Bash: too long to show, answer in the terminal"])

    def test_a_secret_in_a_tool_with_no_shell_is_withheld(self):
        # The token starts a line of a text value: the check reads the value, not its JSON form.
        token = "ghp_0123456789abcdefghijABCDEFGHIJ012345"
        payload = dict(self.PERMISSION, tool_name="mcp__chat__send", tool_input={"text": "the key is\n" + token})
        self.assertEqual(self.run_hook(payload, "hook", "--wait"), "")
        self.assertFalse(self.stdin.exists())
        self.assertNotIn(token, self.log.read_text(encoding="utf-8"))
        self.assertEqual(self.runs(),
                         ["run agent-fleet report blocked Allow mcp__chat__send: withheld, answer in the terminal"])

    def test_a_secret_in_a_question_or_of_a_subagent_is_withheld(self):
        question = json.loads(json.dumps(self.QUESTION))
        question["tool_input"]["questions"][0]["options"][0]["label"] = "Use password=hunter2"
        self.assertEqual(self.run_hook(question, "hook", "--wait"), "")
        self.assertFalse(self.stdin.exists())
        self.assertNotIn("hunter2", self.log.read_text(encoding="utf-8"))
        sub = dict(self.PERMISSION, agent_id="a1", agent_type="worker",
                   tool_input={"command": "curl -u admin:hunter2 https://example.org"})
        self.assertEqual(self.run_hook(sub, "hook", "--wait"), "")
        self.assertFalse(self.stdin.exists())
        self.assertNotIn("hunter2", self.log.read_text(encoding="utf-8"))

    def test_an_edit_of_code_that_names_a_token_is_sent_with_its_path_only(self):
        payload = dict(self.PERMISSION, tool_name="Write",
                       tool_input={"file_path": "/src/auth.py", "content": "token = load()\npassword: str = ''"})
        self.run_hook(payload, "hook", "--wait")
        self.assertEqual(json.loads(self.stdin.read_text(encoding="utf-8"))["text"], "Write /src/auth.py")
        self.stdin.unlink()
        env_file = dict(payload, tool_input={"file_path": "/src/.env", "content": "A=1"})
        self.assertEqual(self.run_hook(env_file, "hook", "--wait"), "")
        self.assertFalse(self.stdin.exists())

    def test_a_question_returns_its_answers_with_the_whole_input(self):
        answer = json.dumps({"decision": "allow",
                             "answers": {"Which framework?": "Vue", "Which checks?": "Lint, a dry run"}})
        out = self.run_hook(self.QUESTION, "hook", "--wait", answer=answer)
        decision = json.loads(out)["hookSpecificOutput"]
        self.assertEqual(decision["hookEventName"], "PermissionRequest")
        self.assertEqual(decision["decision"]["behavior"], "allow")
        updated = decision["decision"]["updatedInput"]
        self.assertEqual(updated["questions"], self.QUESTION["tool_input"]["questions"])
        self.assertEqual(updated["answers"], {"Which framework?": "Vue", "Which checks?": "Lint, a dry run"})
        sent = json.loads(self.stdin.read_text(encoding="utf-8"))
        self.assertEqual(sent["kind"], "question")
        self.assertEqual([q["question"] for q in sent["questions"]], ["Which framework?", "Which checks?"])
        self.assertEqual([q["multi"] for q in sent["questions"]], [False, True])
        self.assertIn("run agent-fleet report blocked Which framework?", self.runs())

    def test_a_long_question_still_goes_to_the_tab(self):
        # The limit of a call is for a permission request. A question has limits of its own.
        question = json.loads(json.dumps(self.QUESTION))
        for item in question["tool_input"]["questions"]:
            item["options"] = [{"label": f"Option {n}", "description": "d" * 190} for n in range(4)]
        self.assertGreater(len(json.dumps(question["tool_input"])), 1500)
        answer = json.dumps({"decision": "allow", "answers": {"Which framework?": "Option 1", "Which checks?": "Option 2"}})
        out = self.run_hook(question, "hook", "--wait", answer=answer)
        self.assertEqual(json.loads(out)["hookSpecificOutput"]["decision"]["updatedInput"]["answers"]["Which checks?"],
                         "Option 2")
        self.assertEqual(json.loads(self.stdin.read_text(encoding="utf-8"))["kind"], "question")

    def test_a_long_plan_reports_no_call(self):
        payload = dict(self.PERMISSION, tool_name="ExitPlanMode", tool_input={"plan": "step\n" * 600})
        self.assertEqual(self.run_hook(payload, "hook", "--wait"), "")
        self.assertEqual(self.runs(), ["run agent-fleet report blocked Allow ExitPlanMode"])

    def test_a_question_with_an_answer_missing_returns_no_decision(self):
        answer = json.dumps({"decision": "allow", "answers": {"Which framework?": "Vue"}})
        self.assertEqual(self.run_hook(self.QUESTION, "hook", "--wait", answer=answer), "")
        # A plain allow is no answer to a question.
        self.assertEqual(self.run_hook(self.QUESTION, "hook", "--wait"), "")

    def test_a_question_before_its_permission_request_does_not_wait(self):
        payload = dict(self.QUESTION, hook_event_name="PreToolUse")
        self.assertEqual(self.run_hook(payload, "hook", "--wait"), "")
        self.assertFalse(self.stdin.exists())

    def test_a_plan_stays_in_the_terminal(self):
        payload = dict(self.PERMISSION, tool_name="ExitPlanMode", tool_input={"plan": "1. Do it"})
        self.assertEqual(self.run_hook(payload, "hook", "--wait"), "")
        self.assertFalse(self.stdin.exists())

    def test_a_subagent_request_names_its_subagent(self):
        payload = dict(self.PERMISSION, agent_id="a1", agent_type="build-reviewer", description="Review the build")
        self.run_hook(payload, "hook", "--wait")
        sent = json.loads(self.stdin.read_text(encoding="utf-8"))
        self.assertEqual((sent["agent"], sent["agent_name"]), ("a1", "Review the build"))
        self.assertTrue(any(r.startswith("run agent-fleet subagent update a1 blocked") for r in self.runs()))

    def test_a_denied_or_failed_call_reports_that_the_agent_goes_on(self):
        for event in ("PostToolUseFailure", "PermissionDenied"):
            self.log.unlink(missing_ok=True)
            self.run_hook(dict(self.PERMISSION, hook_event_name=event), "hook", "--wait")
            self.assertEqual(self.runs(), ["run agent-fleet report working Merge the pull request"])


@contextlib.contextmanager
def mock_attr(module, name, value):
    old = getattr(module, name)
    setattr(module, name, value)
    try:
        yield
    finally:
        setattr(module, name, old)


def agent_hook_run_request(env, mode):
    """run_request of the hook module with the environment of a test."""
    old = dict(os.environ)
    os.environ.update(dict(env, AGLOW_MODE=mode))
    try:
        return agent_hook.run_request({"v": 1, "kind": "permission", "tool": "Bash", "text": "ls"}, lambda: None)
    finally:
        os.environ.clear()
        os.environ.update(old)


class HookSecretPatternTests(unittest.TestCase):
    """The calls that the hook withholds from Afterglow, and the calls that it sends."""

    SECRET = [
        "curl -H 'Authorization: Bearer abcdefghijklmnop' https://example.org",
        "gh auth login --with-token",
        "export GITHUB_TOKEN=ghp_0123456789abcdefghijABCDEFGHIJ012345",
        "git remote set-url origin https://user:hunter2@example.org/r.git",
        "echo ghp_0123456789abcdefghijABCDEFGHIJ012345",
        "echo github_pat_0123456789abcdefghij_ABCDEFGHIJ",
        "echo sk-ant-api03-0123456789abcdefghij",
        "aws configure set aws_access_key_id AKIAIOSFODNN7EXAMPLE",
        "echo eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiIxMjM0In0.c2lnbmF0dXJl",
        "printf '%s' '-----BEGIN OPENSSH PRIVATE KEY-----'",
        "cat .env",
        "cat config/.env.production | grep URL",
        "source ./.env",
        "cat ~/.ssh/id_ed25519",
        "openssl x509 -in server.pem -text",
        "mysql --password=hunter2 db",
        "DB_PASSWORD=hunter2 ./run",
        "curl -u admin:hunter2 https://example.org",
        "curl -H 'X-Api-Key: abc123' https://example.org",
        "docker login -u me registry.example.org",
        "sshpass -p hunter2 ssh host",
        "tool --pass hunter2",
        "echo sk_live_0123456789abcdef",
        "echo AIzaSyA0123456789abcdefghijklmnopqrstuv",
        "cat .envrc",
        "cat deploy/prod.env",
        "printenv",
        "env | sort",
        "set -e\nenv",
        "wget --user=me:hunter2 https://example.org/file",
        "curl https://example.org \\\n  -u admin:hunter2",
        "MYSQL_PWD=hunter2 mysql db",
        "/usr/bin/curl -u admin:hunter2 https://example.org",
        'sh -c "curl -u admin:hunter2 https://example.org"',
        "echo `curl -u admin:hunter2 https://example.org`",
        "curl\\\n  -u admin:hunter2 https://example.org",
        "GITHUB_TOKENS=abc ./run",
        "curl -H 'X-Auth-Tokens: abc' https://example.org",
        "curl -H 'x-access-key: abc' https://example.org",
        "gh auth token",
        "cat ~/.kube/config",
        'Write {"content": "api_key: abc123", "file_path": "/x/config.yml"}',
        'mcp__db__query {"password": "hunter2"}',
        "xoxb-0123456789-abcdefghij",
        "cat ~/.netrc",
    ]
    PLAIN = [
        "git push --force-with-lease origin main",
        "gh pr merge 70 --rebase",
        "ctest --test-dir build -j12",
        "cmake --build build --target afterglow",
        "ls -la src/environment",
        "grep -rn password_field docs/",
        "git tag v1.0.0",
        "rm -rf build",
        "cat README.md",
        "python3 tools/tokenize.py input.txt",
        "env LANG=C sort names.txt",
        "ssh -u root host uptime",
        "docker run --rm -u 1000:1000 image",
        'chown "$(id -u):$(id -g)" out',
        "sort -u names:all",
        "grep -rn process.env src/",
        "PWD=$(pwd) make",
        "tool --max-token-count=5",
        "git push -u origin HEAD:main",
        "git clone https://example.org/r.git && docker run -u 1000:1000 image",
        "echo https://example.org && sort -u a:b",
        "tool --max-tokens=4096",
        "echo tokens: 5",
        "llm --num-tokens=64 --max_tokens=128",
        "cmake -DCMAKE_BUILD_TYPE=Debug -B build",
    ]

    def test_secret_calls_are_withheld(self):
        for call in self.SECRET:
            self.assertTrue(agent_hook.is_secret(call), call)

    def test_plain_calls_are_sent(self):
        for call in self.PLAIN:
            self.assertFalse(agent_hook.is_secret(call), call)

    def test_the_summary_of_a_status_withholds_a_secret_command(self):
        self.assertEqual(agent_hook.summarize_tool("Bash", {"command": "export API_KEY=abcdef123"}), "Bash: withheld")
        self.assertEqual(agent_hook.summarize_tool("Bash", {"command": "make -j12"}), "Bash: make -j12")
        # The description of a command, a search pattern and a file name go to the status too.
        token = "ghp_0123456789abcdefghijABCDEFGHIJ012345"
        for name, tool_input in (
            ("Bash", {"command": "curl -u a:hunter2 https://example.org", "description": "Fetch the page"}),
            ("Bash", {"command": "true", "description": "Use " + token}),
            ("Grep", {"pattern": token}),
            ("Read", {"file_path": "/home/me/.ssh/id_ed25519"}),
            ("Agent", {"description": "Try password=hunter2"}),
            # The cut of the summary would keep the start of these tokens.
            ("Grep", {"pattern": "the header value is " + token}),
            ("Bash", {"command": "true", "description": "x" * 30 + " " + token}),
            ("Agent", {"description": "Call the API with the key sk-ant-api03-0123456789abcdefghij"}),
        ):
            summary = agent_hook.summarize_tool(name, tool_input)
            self.assertEqual(summary, name + ": withheld")
        # The content of a file and the prompt of a subagent are not in a summary, so they do not withhold it.
        self.assertEqual(agent_hook.summarize_tool("write_file", {"Path": "/a/b.py", "CodeContent": "token = load()"}),
                         "write_file: b.py")
        self.assertEqual(agent_hook.summarize_tool("Agent", {"description": "Review", "prompt": "check credentials: x"}),
                         "Subagent: Review")
        self.assertEqual(agent_hook.summarize_tool("write_file", {"Path": "/a/.env", "CodeContent": "A=1"}),
                         "write_file: withheld")

    def test_the_call_text(self):
        self.assertEqual(agent_hook.call_text("Bash", {"command": "a\n\tb\n\nc", "description": "d"}), "a ⏎ b ⏎ c")
        self.assertEqual(agent_hook.call_text("Write", {"file_path": "/x/y.py", "content": "print(1)"}), "Write /x/y.py")
        self.assertEqual(agent_hook.call_text("mcp__x__y", {"b": 1, "a": "z"}), 'mcp__x__y {"a": "z", "b": 1}')
        self.assertEqual(agent_hook.call_text("Tool", {}), "Tool")
        # A call is whole or not there: the limit is in bytes.
        self.assertEqual(len(agent_hook.call_text("Bash", {"command": "x" * agent_hook.MAX_CALL})), agent_hook.MAX_CALL)
        self.assertIsNone(agent_hook.call_text("Bash", {"command": "x" * (agent_hook.MAX_CALL + 1)}))
        self.assertIsNone(agent_hook.call_text("Bash", {"command": "é" * (agent_hook.MAX_CALL // 2 + 1)}))
        self.assertIsNone(agent_hook.call_text("mcp__x__y", {"text": "y" * 2000}))


class HookStatusLineTests(unittest.TestCase):
    """The status line JSON of Claude Code: the user variables that the hook sets from it."""

    SAMPLE = {
        "session_id": "s1",
        "model": {"id": "m", "display_name": "M"},
        "context_window": {"context_window_size": 200000, "used_percentage": 41.6, "remaining_percentage": 58.4},
        "rate_limits": {
            "five_hour": {"used_percentage": 23.5, "resets_at": 1738425600},
            "seven_day": {"used_percentage": 41.2, "resets_at": 1738857600},
        },
    }

    def test_all_fields(self):
        self.assertEqual(agent_hook.statusline_vars(self.SAMPLE),
                         {"agent_context": "42", "agent_limits": "5h:24:1738425600,7d:41:1738857600"})

    def test_a_missing_field_leaves_its_variable_out(self):
        no_five = json.loads(json.dumps(self.SAMPLE))
        del no_five["rate_limits"]["five_hour"]
        self.assertEqual(agent_hook.statusline_vars(no_five)["agent_limits"], "7d:41:1738857600")
        no_limits = {"context_window": {"used_percentage": 8}}
        self.assertEqual(agent_hook.statusline_vars(no_limits), {"agent_context": "8"})
        early = {"context_window": {"used_percentage": None}, "rate_limits": {}}
        self.assertEqual(agent_hook.statusline_vars(early), {})
        self.assertEqual(agent_hook.statusline_vars({}), {})
        zero = {"context_window": {"used_percentage": 0}}
        self.assertEqual(agent_hook.statusline_vars(zero), {"agent_context": "0"})

    def test_wrong_values_leave_their_variables_out(self):
        for wrong in ("42", True, -1, 101, float("nan"), [], {}):
            self.assertEqual(agent_hook.statusline_vars({"context_window": {"used_percentage": wrong}}), {}, wrong)
        limits = {"rate_limits": {"seven_day": {"used_percentage": 50, "resets_at": "soon"}, "five_hour": "x"}}
        self.assertEqual(agent_hook.statusline_vars(limits), {"agent_limits": "7d:50:"})

    def run_statusline(self, text, *command, env=None):
        with tempfile.TemporaryDirectory() as tmp:
            log = Path(tmp) / "ctl.log"
            ctl = Path(tmp) / "afterglow"
            ctl.write_text('#!/bin/sh\nprintf \'%s\\n\' "$*" >> "$CTL_LOG"\n', encoding="utf-8")
            ctl.chmod(0o755)
            full = {"PATH": f"{tmp}{os.pathsep}{os.environ.get('PATH', '/usr/bin:/bin')}", "CTL_LOG": str(log),
                    "AFTERGLOW_PANE_ID": "7", "HOME": tmp}
            full.update(env or {})
            done = subprocess.run(
                ["/bin/sh", str(HOOKS_DIR / "aglow-agent-hook.sh"), "--statusline", *command],
                input=text, env=full, capture_output=True, text=True, timeout=30, start_new_session=True, check=False)
            return done, (log.read_text(encoding="utf-8") if log.exists() else "")

    def test_it_sets_the_variables_and_runs_the_next_command_with_the_same_json(self):
        text = json.dumps(self.SAMPLE)
        done, ctl = self.run_statusline(text, "--", "sh", "-c", 'printf "next:"; cat')
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(done.stdout, "next:" + text)
        self.assertEqual(ctl, "ctl set-user-var agent_context=42 agent_limits=5h:24:1738425600,7d:41:1738857600\n")

    def test_no_command_prints_nothing_and_a_broken_json_still_runs_the_command(self):
        done, ctl = self.run_statusline(json.dumps(self.SAMPLE))
        self.assertEqual((done.returncode, done.stdout), (0, ""))
        self.assertIn("agent_context=42", ctl)
        done, ctl = self.run_statusline("{broken", "--", "sh", "-c", "cat; exit 3")
        self.assertEqual((done.returncode, done.stdout, ctl), (3, "{broken", ""))

    def test_the_command_ends_with_the_hook(self):
        with tempfile.TemporaryDirectory() as tmp:
            pid_file = Path(tmp) / "pid"
            hook = subprocess.Popen(
                ["/bin/sh", str(HOOKS_DIR / "aglow-agent-hook.sh"), "--statusline", "--", "sh", "-c",
                 f'echo $$ > {pid_file}; exec sleep 60'],
                stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, env={"PATH": os.environ.get("PATH", "/usr/bin:/bin"),
                                                                        "HOME": tmp, "TERM": "xterm"},
                start_new_session=True)
            self.addCleanup(hook.kill)
            hook.stdin.write(b"{}")
            hook.stdin.close()
            deadline = time.monotonic() + 10
            while not (pid_file.exists() and pid_file.read_text().strip()) and time.monotonic() < deadline:
                time.sleep(0.05)
            self.assertTrue(pid_file.exists() and pid_file.read_text().strip(), "the command did not start")
            child = int(pid_file.read_text())
            # Claude Code stops a status line run that a newer one replaces.
            hook.kill()
            hook.wait(timeout=5)
            gone = False
            while time.monotonic() < deadline and not gone:
                try:
                    with open(f"/proc/{child}/stat", encoding="utf-8") as f:
                        gone = f.read().rsplit(")", 1)[-1].split()[0] == "Z"
                except OSError:
                    gone = True
                time.sleep(0.05)
            self.assertTrue(gone, "the command of the status line outlived the hook")

    def test_outside_afterglow_it_sets_nothing_and_still_runs_the_command(self):
        done, ctl = self.run_statusline(json.dumps(self.SAMPLE), "--", "echo", "line",
                                        env={"AFTERGLOW_PANE_ID": "", "TERM": "xterm"})
        self.assertEqual((done.stdout, ctl), ("line\n", ""))


class HookTaskTests(unittest.TestCase):
    """TaskCreated and TaskCompleted of Claude Code: agent_progress and agent_step."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        root = Path(self.tmp.name)
        (root / "run").mkdir(mode=0o700)
        self.log = root / "ctl.log"
        ctl = root / "afterglow"
        ctl.write_text('#!/bin/sh\nprintf \'%s\\n\' "$*" >> "$CTL_LOG"\n', encoding="utf-8")
        ctl.chmod(0o755)
        self.env = {"PATH": f"{root}{os.pathsep}{os.environ.get('PATH', '/usr/bin:/bin')}", "CTL_LOG": str(self.log),
                    "AFTERGLOW_PANE_ID": "7", "XDG_RUNTIME_DIR": str(root / "run"), "HOME": str(root)}

    def event(self, name, task_id, subject="", session="s1"):
        payload = {"session_id": session, "hook_event_name": name, "task_id": task_id}
        if subject:
            payload["task_subject"] = subject
        done = subprocess.run([sys.executable, "-I", str(HOOKS_DIR / "agent_hook.py"), "hook"],
                              input=json.dumps(payload), env=self.env, capture_output=True, text=True, timeout=30,
                              start_new_session=True, check=False)
        self.assertEqual((done.returncode, done.stdout), (0, ""), done.stderr)
        return self.log.read_text(encoding="utf-8").splitlines()[-1] if self.log.exists() else ""

    def test_the_progress_and_the_oldest_open_task(self):
        self.assertEqual(self.event("TaskCreated", "1", "Read the code"),
                         "ctl set-user-var agent_progress=0/1 agent_step=Read the code")
        self.assertEqual(self.event("TaskCreated", "2", "Write the tests"),
                         "ctl set-user-var agent_progress=0/2 agent_step=Read the code")
        self.assertEqual(self.event("TaskCompleted", "1", "Read the code"),
                         "ctl set-user-var agent_progress=1/2 agent_step=Write the tests")
        # The last task: the step clears, with an empty value.
        self.assertEqual(self.event("TaskCompleted", "2"), "ctl set-user-var agent_progress=2/2 agent_step=")
        # Every task is done: the next task starts a new list.
        self.assertEqual(self.event("TaskCreated", "3", "Open the pull request"),
                         "ctl set-user-var agent_progress=0/1 agent_step=Open the pull request")

    def test_each_session_has_its_own_tasks_and_a_missing_field_sets_nothing(self):
        self.event("TaskCreated", "1", "A", session="s1")
        self.assertEqual(self.event("TaskCreated", "1", "B", session="s2"),
                         "ctl set-user-var agent_progress=0/1 agent_step=B")
        before = self.log.read_text(encoding="utf-8")
        self.event("TaskCreated", "", "No id")
        self.event("TaskCompleted", "9", "", session="")
        self.assertEqual(self.log.read_text(encoding="utf-8"), before)
        # A task that completes with no TaskCreated (the hook came later) still counts.
        self.assertEqual(self.event("TaskCompleted", "7", "Late", session="s3"),
                         "ctl set-user-var agent_progress=1/1 agent_step=")

    def test_outside_afterglow_it_keeps_no_state(self):
        self.env.update({"AFTERGLOW_PANE_ID": "", "TERM": "xterm"})
        self.event("TaskCreated", "1", "A")
        self.assertFalse((Path(self.env["XDG_RUNTIME_DIR"]) / "afterglow-agent-fleet").exists())
        self.assertFalse(self.log.exists())

    def test_the_tasks_of_an_old_session_go_and_its_lock_stays(self):
        self.event("TaskCreated", "1", "A", session="old")
        states = Path(self.env["XDG_RUNTIME_DIR"]) / "afterglow-agent-fleet"
        old = list(states.glob("tasks-*"))
        self.assertEqual(len(old), 2)
        long_ago = time.time() - agent_hook.STATE_MAX_AGE - 60
        for path in old:
            os.utime(path, (long_ago, long_ago))
        self.event("TaskCreated", "1", "B", session="new")
        for path in old:
            # A hook of a long session can hold the lock: only the tasks go.
            self.assertEqual(path.exists(), path.suffix == ".lock", path)
        self.assertEqual(len(list(states.glob("tasks-*.json"))), 1)

    def test_the_state_is_private(self):
        self.event("TaskCreated", "1", "A")
        states = Path(self.env["XDG_RUNTIME_DIR"]) / "afterglow-agent-fleet"
        self.assertEqual(stat.S_IMODE(states.stat().st_mode) & 0o077, 0)
        self.assertEqual(len(list(states.glob("tasks-*.json"))), 1)


if __name__ == "__main__":
    if shutil.which("git") is None:
        sys.exit(77)
    unittest.main(verbosity=2)
