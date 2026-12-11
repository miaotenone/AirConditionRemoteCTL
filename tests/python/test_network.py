"""Run real network adapters with pinned JSON and fake board/radio/task boundaries."""

import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
JSON = ROOT / ".pio/libdeps/esp32dev/ArduinoJson/src"


@unittest.skipUnless(JSON.is_dir(), "run platformio run -e esp32dev to install JSON dependency")
class NetworkTests(unittest.TestCase):
    def test_network_worker_and_portal_adapters(self):
        subprocess.run(
            [sys.executable, str(ROOT / "scripts/run_network_tests.py")], cwd=ROOT, check=True
        )
