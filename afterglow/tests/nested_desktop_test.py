#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests require_private_mux of nested_desktop.py: the guard that keeps a harness with a mux daemon away from the
user's daemon, Afterglow and files. It starts no program."""
from pathlib import Path
import sys
import tempfile
import unittest

# CTest runs this file with -I, which leaves its directory out of the module path.
sys.path.insert(0, str(Path(__file__).resolve().parent))
from nested_desktop import require_private_mux  # noqa: E402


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
        for name in ("AFTERGLOW_SOCKET", "AFTERGLOW_PANE_ID", "AFTERGLOW_SESSION", "DISPLAY"):
            with self.subTest(name=name), self.assertRaisesRegex(RuntimeError, name):
                require_private_mux(dict(self.env, **{name: "1"}), self.root)


if __name__ == "__main__":
    unittest.main()
