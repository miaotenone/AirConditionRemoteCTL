"""Run the real main orchestration; firmware dependencies enable real JSON parsing."""

import os
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
JSON = ROOT / ".pio/libdeps/esp32dev/ArduinoJson/src"


@unittest.skipUnless(JSON.is_dir(), "run platformio run -e esp32dev to install JSON dependency")
class MainTests(unittest.TestCase):
    def test_offline_startup_and_local_control_arbitration(self):
        with tempfile.TemporaryDirectory(prefix="main-control-") as directory:
            executable = Path(directory) / ("main.exe" if os.name == "nt" else "main")
            subprocess.run(
                [
                    os.environ.get("CXX", "g++"),
                    "-std=c++17",
                    "-Wall",
                    "-Wextra",
                    "-Werror",
                    "-I",
                    str(ROOT / "tests/native/main_stubs"),
                    "-I",
                    str(ROOT / "src"),
                    "-I",
                    str(JSON),
                    str(ROOT / "tests/native/main_test.cpp"),
                    *(
                        str(ROOT / "src" / name)
                        for name in (
                            "ac_control.cpp",
                            "control_policy.cpp",
                            "failsafe.cpp",
                            "ac_state.cpp",
                            "ac_encoder.cpp",
                        )
                    ),
                    "-o",
                    str(executable),
                ],
                cwd=ROOT,
                check=True,
            )
            subprocess.run([str(executable)], cwd=ROOT, check=True)
            subprocess.run([str(executable), "local-boot"], cwd=ROOT, check=True)
            subprocess.run([str(executable), "storage-fault"], cwd=ROOT, check=True)
