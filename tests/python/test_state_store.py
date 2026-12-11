"""Exercise the real storage adapter with only ESP32 NVS replaced."""

import os
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


class StateStoreTests(unittest.TestCase):
    def test_checked_persistence_and_legacy_upgrade(self):
        with tempfile.TemporaryDirectory(prefix="state-store-") as directory:
            executable = Path(directory) / ("store.exe" if os.name == "nt" else "store")
            subprocess.run(
                [
                    os.environ.get("CXX", "g++"),
                    "-std=c++17",
                    "-Wall",
                    "-Wextra",
                    "-Werror",
                    "-I",
                    str(ROOT / "tests/native/store_stubs"),
                    "-I",
                    str(ROOT / "tests/native/display_stubs"),
                    "-I",
                    str(ROOT / "src"),
                    str(ROOT / "tests/native/state_store_test.cpp"),
                    str(ROOT / "src/state_store.cpp"),
                    "-o",
                    str(executable),
                ],
                cwd=ROOT,
                check=True,
            )
            subprocess.run([str(executable)], cwd=ROOT, check=True)
