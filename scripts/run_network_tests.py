#!/usr/bin/env python3
"""Compile the network policy and narrow hardware-adapter native suites."""

import argparse
import os
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SUITES = {
    "network_policy": ("network_policy.cpp", "wifi_policy.cpp"),
    "network_config": ("network_config.cpp",),
    "network_worker": (
        "net_mqtt.cpp",
        "wifi_scan.cpp",
        "config_store.cpp",
        "network_config.cpp",
        "network_policy.cpp",
        "wifi_policy.cpp",
        "ac_state.cpp",
        "ac_encoder.cpp",
    ),
    "network_portal": (
        "net_mqtt.cpp",
        "web_config.cpp",
        "wifi_scan.cpp",
        "portal_page.cpp",
        "serial_console.cpp",
        "config_store.cpp",
        "network_config.cpp",
        "network_policy.cpp",
        "wifi_policy.cpp",
        "ac_state.cpp",
        "ac_encoder.cpp",
    ),
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default=os.environ.get("CXX", "g++"))
    parser.add_argument("--compiler-arg", action="append", default=[])
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build/network-agent")
    parser.add_argument(
        "--arduinojson-include",
        type=Path,
        default=ROOT / ".pio/libdeps/esp32dev/ArduinoJson/src",
    )
    args = parser.parse_args()
    compiler = shutil.which(args.compiler)
    if compiler is None:
        parser.error(f"compiler not found: {args.compiler}")
    if not (args.arduinojson_include / "ArduinoJson.h").is_file():
        parser.error("pinned ArduinoJson headers required; set --arduinojson-include")
    build = args.build_dir.resolve()
    build.mkdir(parents=True, exist_ok=True)
    suffix = ".exe" if os.name == "nt" else ""
    for name, sources in SUITES.items():
        executable = build / f"{name}_test{suffix}"
        executable.unlink(missing_ok=True)
        command = [compiler, *args.compiler_arg, "-std=c++17", "-Wall", "-Wextra", "-Werror"]
        if name in ("network_worker", "network_portal"):
            command += [
                "-I",
                str(ROOT / "tests/native/network_stubs"),
                "-I",
                str(args.arduinojson_include),
            ]
        command += [
            "-I",
            str(ROOT / "src"),
            str(ROOT / "tests/native" / f"{name}_test.cpp"),
            *(str(ROOT / "src" / source) for source in sources),
            "-o",
            str(executable),
        ]
        print(f"== {name} ==", flush=True)
        subprocess.run(command, cwd=ROOT, check=True)
        subprocess.run([str(executable)], cwd=ROOT, check=True)
        if name == "network_worker":
            for option in (
                "--allocation-failure",
                "--brand-save",
                "--heartbeat-rollover",
                "--unprovisioned",
                "--publication-retries",
                "--mqtt-failover",
                "--scan-coordination",
                "--association-before-scan",
            ):
                subprocess.run([str(executable), option], cwd=ROOT, check=True)
        if name == "network_portal":
            for option in ("--boot-recovery", "--late-raw-r", "--commit-handoff", "--mqtt-edit"):
                subprocess.run([str(executable), option], cwd=ROOT, check=True)
    print("All 4 network suites, 8 extra worker scenarios and 4 extra portal scenarios passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
