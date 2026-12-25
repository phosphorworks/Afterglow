#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests the guards of nested_desktop.py that keep a harness away from the user's session. require_private_mux keeps a
harness with a mux daemon away from the user's daemon, Afterglow and files. run_on_private_bus gives the private bus,
and each program of the run, a private environment, and the bus starts no service. The bus case starts a private
dbus-run-session, with gdbus as its client, and skips without them."""
import json
import os
from pathlib import Path
import re
import shutil
import sys
import tempfile
import unittest
from unittest import mock

# CTest runs this file with -I, which leaves its directory out of the module path.
sys.path.insert(0, str(Path(__file__).resolve().parent))
from nested_desktop import PRIVATE_ROOT, private_environment, private_root, require_private_mux, run_on_private_bus  # noqa: E402,E501


class RequirePrivateMux(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory(prefix="afterglow-guard-")
        self.addCleanup(self.directory.cleanup)
        self.root = Path(self.directory.name)
        self.env = {"XDG_RUNTIME_DIR": str(self.root / "run"), "XDG_STATE_HOME": str(self.root / "state"),
                    "XDG_CONFIG_HOME": str(self.root), "XDG_DATA_HOME": str(self.root / "data"),
                    "HOME": str(self.root), "WAYLAND_DISPLAY": "afterglow-headless-1"}

    def test_a_private_environment_passes(self):
        require_private_mux(self.env, self.root)

    def test_each_directory_must_be_in_the_root(self):
        for name in ("XDG_RUNTIME_DIR", "XDG_STATE_HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "HOME"):
            for value in ("/run/user/1000", str(self.root) + "-other", ""):
                with self.subTest(name=name, value=value), self.assertRaisesRegex(RuntimeError, name):
                    require_private_mux(dict(self.env, **{name: value}), self.root)
            missing = dict(self.env)
            del missing[name]
            with self.subTest(name=name, value=None), self.assertRaisesRegex(RuntimeError, name):
                require_private_mux(missing, self.root)

    def test_the_display_must_be_a_nested_one(self):
        for display in ("wayland-0", ""):
            with self.subTest(display=display), self.assertRaisesRegex(RuntimeError, "WAYLAND_DISPLAY"):
                require_private_mux(dict(self.env, WAYLAND_DISPLAY=display), self.root)

    def test_no_variable_may_name_the_users_afterglow(self):
        for name in ("AFTERGLOW_SOCKET", "AFTERGLOW_PANE_ID", "AFTERGLOW_SESSION", "PHOSPHOR_SOCKET",
                     "PHOSPHOR_APPEARANCE_SOCKET", "PHOSPHOR_PLACEMENT_SOCKET", "DISPLAY"):
            with self.subTest(name=name), self.assertRaisesRegex(RuntimeError, name):
                require_private_mux(dict(self.env, **{name: "1"}), self.root)


# Runs on the private bus of run_on_private_bus. Writes its own environment, the environment of the dbus-daemon of
# the bus, which a service that the bus starts gets too, and the result of a call that would start a service, to
# the JSON file that its argument names.
PROBE = r"""
import json, os, re, subprocess, sys
def gdbus(*args):
    return subprocess.run(["gdbus", "call", "--session", *args], capture_output=True, text=True, timeout=20)
owner = gdbus("--dest", "org.freedesktop.DBus", "--object-path", "/org/freedesktop/DBus",
              "--method", "org.freedesktop.DBus.GetConnectionUnixProcessID", "org.freedesktop.DBus")
pid = re.search(r"uint32 (\d+)", owner.stdout).group(1)
with open(f"/proc/{pid}/environ", "rb") as environ:
    daemon = dict(entry.decode().split("=", 1) for entry in environ.read().split(b"\0") if b"=" in entry)
try:
    # A service that the bus starts never takes the name, so the bus answers when it ends or at its own time limit.
    ping = gdbus("--dest", "org.phosphor_works.Stub", "--object-path", "/", "--method", "org.freedesktop.DBus.Peer.Ping")
    status, error = ping.returncode, ping.stderr
except subprocess.TimeoutExpired:
    status, error = None, "no answer in 20 s"
with open(sys.argv[1], "w") as out:
    json.dump({"own": dict(os.environ), "daemon": daemon, "status": status, "error": error}, out)
"""

# The service that the bus starts for a call to org.phosphor_works.Stub. Writes its environment to its argument.
STUB = r"""
import json, os, sys
with open(sys.argv[1], "w") as out:
    json.dump(dict(os.environ), out)
"""


class PrivateEnvironment(unittest.TestCase):
    """private_environment and private_root, without a bus."""

    def setUp(self):
        self.directory = tempfile.TemporaryDirectory(prefix="afterglow-guard-")
        self.addCleanup(self.directory.cleanup)
        self.root = Path(self.directory.name) / "private"
        self.user = Path(self.directory.name) / "user"
        self.base = {"PATH": "/usr/bin", "LANG": "C.UTF-8", "HOME": str(self.user),
                     "XDG_RUNTIME_DIR": "/run/user/1000", "XDG_CONFIG_HOME": str(self.user / ".config"),
                     "XDG_DATA_DIRS": f"{self.user}/.local/share/flatpak/exports/share:/usr/share",
                     "XDG_CONFIG_DIRS": "/etc/xdg", "XDG_CURRENT_DESKTOP": "KDE", "XDG_SESSION_ID": "2",
                     "WAYLAND_DISPLAY": "wayland-0", "DISPLAY": ":0", "XAUTHORITY": str(self.user / ".Xauthority"),
                     "AFTERGLOW_SOCKET": "/run/user/1000/afterglow.sock", "AFTERGLOW_PANE_ID": "3",
                     "PHOSPHOR_SOCKET": "/run/user/1000/phosphor.sock",
                     "PHOSPHOR_APPEARANCE_SOCKET": "/run/user/1000/phosphor-appearance.sock",
                     "PHOSPHOR_PLACEMENT_SOCKET": "/run/user/1000/phosphor-placement-wayland-0.sock",
                     "DBUS_SESSION_BUS_ADDRESS": "unix:path=/run/user/1000/bus",
                     "DBUS_SYSTEM_BUS_ADDRESS": "unix:path=/run/dbus/system_bus_socket",
                     "SSH_AUTH_SOCK": "/run/user/1000/ssh", "TMUX": "/tmp/tmux-1000/default,1,0",
                     "AT_SPI_BUS_ADDRESS": "unix:path=/run/user/1000/at-spi/bus", "NOTIFY_SOCKET": "/run/notify",
                     "WEZTERM_UNIX_SOCKET": "/run/user/1000/wezterm", "NVIM": "/run/user/1000/nvim.0",
                     "VSCODE_IPC_HOOK_CLI": "/run/user/1000/vscode.sock"}

    def test_directories_are_private(self):
        env = private_environment(self.root, self.base)
        for name in ("HOME", "XDG_RUNTIME_DIR", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME",
                     "XDG_STATE_HOME"):
            with self.subTest(name=name):
                self.assertTrue(Path(env[name]).is_relative_to(self.root), env[name])
                self.assertTrue(Path(env[name]).is_dir())
        self.assertEqual(Path(env["XDG_RUNTIME_DIR"]).stat().st_mode & 0o777, 0o700)
        self.assertEqual(env[PRIVATE_ROOT], str(self.root))

    def test_session_variables_go(self):
        env = private_environment(self.root, self.base)
        for name in ("WAYLAND_DISPLAY", "DISPLAY", "XAUTHORITY", "AFTERGLOW_SOCKET", "AFTERGLOW_PANE_ID",
                     "PHOSPHOR_SOCKET", "PHOSPHOR_APPEARANCE_SOCKET", "PHOSPHOR_PLACEMENT_SOCKET",
                     "DBUS_SESSION_BUS_ADDRESS",
                     "DBUS_SYSTEM_BUS_ADDRESS", "SSH_AUTH_SOCK", "TMUX",
                     "XDG_SESSION_ID", "AT_SPI_BUS_ADDRESS", "NOTIFY_SOCKET", "WEZTERM_UNIX_SOCKET", "NVIM",
                     "VSCODE_IPC_HOOK_CLI"):
            with self.subTest(name=name):
                self.assertNotIn(name, env)
        self.assertEqual((env["PATH"], env["LANG"], env["XDG_CURRENT_DESKTOP"]), ("/usr/bin", "C.UTF-8", "KDE"))

    def test_search_paths_in_the_home_go(self):
        env = private_environment(self.root, self.base)
        self.assertEqual((env["XDG_DATA_DIRS"], env["XDG_CONFIG_DIRS"]), ("/usr/share", "/etc/xdg"))
        only_home = private_environment(self.root, dict(self.base, XDG_DATA_DIRS=f"{self.user}/share"))
        self.assertNotIn("XDG_DATA_DIRS", only_home)

    def test_private_root_needs_the_private_environment(self):
        env = dict(private_environment(self.root, self.base), DBUS_SESSION_BUS_ADDRESS="unix:path=/tmp/bus")
        with mock.patch.dict(os.environ, env, clear=True):
            self.assertEqual(private_root(), self.root.resolve())
        for name, value in ((PRIVATE_ROOT, None), ("DBUS_SESSION_BUS_ADDRESS", None), ("HOME", str(self.user)),
                            ("XDG_RUNTIME_DIR", "/run/user/1000")):
            changed = dict(env)
            if value is None:
                del changed[name]
            else:
                changed[name] = value
            with self.subTest(name=name), mock.patch.dict(os.environ, changed, clear=True), \
                    self.assertRaisesRegex(RuntimeError, "run_on_private_bus"):
                private_root()


@unittest.skipUnless(shutil.which("dbus-run-session") and shutil.which("gdbus"), "needs dbus-run-session and gdbus")
class PrivateBus(unittest.TestCase):
    """run_on_private_bus in the environment of a user whose data directory offers a service on the session bus."""

    def setUp(self):
        self.directory = tempfile.TemporaryDirectory(prefix="afterglow-guard-")
        self.addCleanup(self.directory.cleanup)
        tmp = Path(self.directory.name)
        self.user = tmp / "user"
        self.stub_out = tmp / "stub.json"
        self.probe_out = tmp / "probe.json"
        (tmp / "stub.py").write_text(STUB)
        (tmp / "probe.py").write_text(PROBE)
        self.probe = tmp / "probe.py"
        # A stock session bus reads the service files of each directory in XDG_DATA_DIRS, and in XDG_DATA_HOME.
        # The stub is in a system directory, which the private environment keeps: only the configuration of the
        # bus can keep it from starting.
        services = tmp / "system/dbus-1/services"
        services.mkdir(parents=True)
        (self.user / ".local/share").mkdir(parents=True)
        (services / "org.phosphor_works.Stub.service").write_text(
            f"[D-BUS Service]\nName=org.phosphor_works.Stub\nExec={sys.executable} -I {tmp / 'stub.py'} "
            f"{self.stub_out}\n")
        self.session = {"HOME": str(self.user), "XDG_DATA_HOME": str(self.user / ".local/share"),
                        "XDG_CONFIG_HOME": str(self.user / ".config"), "XDG_CACHE_HOME": str(self.user / ".cache"),
                        "XDG_STATE_HOME": str(self.user / ".local/state"), "XDG_RUNTIME_DIR": str(self.user / "run"),
                        "XDG_DATA_DIRS": f"{self.user}/.local/share/flatpak/exports/share:{tmp}/system:/usr/share",
                        "AT_SPI_BUS_ADDRESS": f"unix:path={self.user}/run/at-spi/bus",
                        "WAYLAND_DISPLAY": "wayland-user", "DISPLAY": ":42",
                        "AFTERGLOW_SOCKET": str(self.user / "run/afterglow.sock"), "AFTERGLOW_PANE_ID": "7",
                        "DBUS_SESSION_BUS_ADDRESS": f"unix:path={self.user}/run/bus",
                        "DBUS_SYSTEM_BUS_ADDRESS": f"unix:path={self.user}/system_bus_socket"}

    def assert_private(self, env, own):
        for name, value in env.items():
            with self.subTest(own=own, name=name):
                self.assertNotIn(str(self.user), value)
        for name in ("WAYLAND_DISPLAY", "DISPLAY", "AFTERGLOW_SOCKET", "AFTERGLOW_PANE_ID", "DBUS_SYSTEM_BUS_ADDRESS",
                     "AT_SPI_BUS_ADDRESS"):
            with self.subTest(own=own, name=name):
                self.assertNotIn(name, env)
        root = Path(env.get(PRIVATE_ROOT, "/nonexistent"))
        for name in ("HOME", "XDG_RUNTIME_DIR", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME",
                     "XDG_STATE_HOME"):
            with self.subTest(own=own, name=name):
                self.assertTrue(Path(env.get(name, "/")).is_relative_to(root), (name, env.get(name), root))

    def test_the_bus_starts_no_service_and_sees_no_session_of_the_user(self):
        with mock.patch.dict(os.environ, self.session):
            status = run_on_private_bus([sys.executable, "-I", self.probe, self.probe_out], 60)
        if self.stub_out.exists():
            self.fail(f"the private bus started a service, with the environment {self.stub_out.read_text()}")
        self.assertEqual(status, 0)
        result = json.loads(self.probe_out.read_text())
        self.assertNotIn(result["status"], (0, None), result["error"])
        self.assertIn("org.freedesktop.DBus.Error.ServiceUnknown", result["error"])
        self.assert_private(result["own"], True)
        self.assert_private(result["daemon"], False)
        self.assertNotEqual(result["own"]["DBUS_SESSION_BUS_ADDRESS"], self.session["DBUS_SESSION_BUS_ADDRESS"])
        # The private directory goes with the run.
        self.assertFalse(Path(result["own"][PRIVATE_ROOT]).exists())


if __name__ == "__main__":
    unittest.main()
