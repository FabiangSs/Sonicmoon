#!/usr/bin/env python3
"""Static consistency checks for the Sonicmoon LV2 module.

SPDX-License-Identifier: GPL-3.0-or-later

These checks catch the mistakes that only a build would show otherwise:
a plugin symbol that does not match its TTL, a C file that is not compiled,
a TTL file that the manifest points to but does not exist, or an incomplete
pin in versions.env.

They do not compile anything and do not replace GitHub Actions builds.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GAIN_BUNDLE = ROOT / "plugins" / "gain"

errors: list[str] = []


def read(path: Path) -> str:
    try:
        return path.read_text(encoding="utf-8")
    except OSError as exc:
        errors.append(f"cannot read {path.relative_to(ROOT)}: {exc}")
        return ""


def check_manifest_binary() -> None:
    manifest = read(GAIN_BUNDLE / "manifest.ttl")
    cmake = read(ROOT / "CMakeLists.txt")

    match = re.search(r"lv2:binary\s+<([^>]+)>", manifest)
    if not match:
        errors.append("manifest.ttl: no lv2:binary entry")
        return

    binary = match.group(1)
    expected_module = Path(binary).stem
    if f'OUTPUT_NAME "{expected_module}"' not in cmake:
        errors.append(
            f"CMakeLists.txt: the gain target does not use OUTPUT_NAME \"{expected_module}\" "
            f"but manifest.ttl declares <{binary}>"
        )

    for name in ("gain.ttl", "manifest.ttl", "gain.c"):
        if not (GAIN_BUNDLE / name).is_file():
            errors.append(f"gain bundle is missing {name}")

    see_also = re.search(r"rdfs:seeAlso\s+<([^>]+)>", manifest)
    if see_also and not (GAIN_BUNDLE / Path(see_also.group(1)).name).is_file():
        errors.append(f"manifest.ttl points to a missing file: {see_also.group(1)}")


def check_port_symbols() -> None:
    source = read(GAIN_BUNDLE / "gain.c")
    ttl = read(GAIN_BUNDLE / "gain.ttl")

    enum_match = re.search(r"typedef\s+enum\s+SonicmoonGainPort\s*\{(.*?)\}", source, re.S)
    if not enum_match:
        errors.append("gain.c: SonicmoonGainPort enum not found")
        return

    c_ports = [
        (int(index), name.lower())
        for name, index in re.findall(r"SONICMOON_GAIN_([A-Z][A-Z0-9_]*)\s*=\s*(\d+)",
                                      enum_match.group(1))
    ]
    index_ports = [
        (int(index), symbol)
        for index, symbol in re.findall(r'lv2:index\s+(\d+)\s*;\s*\n\s*lv2:symbol\s+"([a-z0-9_]+)"',
                                        ttl)
    ]

    if not c_ports:
        errors.append("gain.c: no port constants found")
    if sorted(c_ports) != sorted(index_ports):
        errors.append(
            "port mismatch between gain.c and gain.ttl:\n"
            f"  C  : {sorted(c_ports)}\n"
            f"  TTL: {sorted(index_ports)}"
        )

    declared = {symbol for _, symbol in index_ports}
    switch = set(re.findall(r"SONICMOON_GAIN_([A-Z][A-Z0-9_]*)\s*:", source))
    switch_symbols = {name.lower() for name in switch}
    missing = switch_symbols - declared
    if missing:
        errors.append(f"connect_port handles ports that are not in gain.ttl: {sorted(missing)}")


def check_cmake_sources() -> None:
    cmake = read(ROOT / "CMakeLists.txt")

    for subdirectory in ("host", "runtime"):
        on_disk = {path.name for path in (ROOT / subdirectory).glob("*.c")}
        listed = set(re.findall(rf"{subdirectory}/([A-Za-z0-9_]+\.c)", cmake))
        missing = on_disk - listed
        if missing:
            errors.append(f"CMakeLists.txt does not compile {subdirectory}/{sorted(missing)}")
        unknown = listed - on_disk
        if unknown:
            errors.append(f"CMakeLists.txt lists missing sources: {sorted(unknown)}")

    for option in (
        "SONICMOON_ENABLE_LV2",
        "SONICMOON_LV2_DEPS_PREFIX",
        "sonicmoon_lv2_host",
        "sonicmoon_lv2_runtime",
        "sonicmoon_lv2_gain",
    ):
        if option not in cmake:
            errors.append(f"CMakeLists.txt: {option} is not defined")


def check_versions() -> None:
    versions = read(ROOT / "dependencies" / "versions.env")

    for package in ("LV2", "ZIX", "SERD", "SORD", "SRATOM", "LILV"):
        version = re.search(rf"^{package}_VERSION=(\S+)$", versions, re.M)
        url = re.search(rf"^{package}_URL=(\S+)$", versions, re.M)
        sha = re.search(rf"^{package}_SHA256=([0-9a-f]{{64}})$", versions, re.M)

        if not version:
            errors.append(f"versions.env: {package}_VERSION is missing")
        if not url:
            errors.append(f"versions.env: {package}_URL is missing")
        if not sha:
            errors.append(f"versions.env: {package}_SHA256 is missing or not a SHA-256")
        if version and url and version.group(1) not in url.group(1):
            errors.append(
                f"versions.env: {package}_URL does not include version {version.group(1)}"
            )


def check_scripts() -> None:
    script = ROOT / "dependencies" / "build-deps.sh"
    text = read(script)
    if not text.startswith("#!/usr/bin/env bash"):
        errors.append("build-deps.sh: missing bash shebang")
    if not script.stat().st_mode & 0o111:
        errors.append("build-deps.sh: file is not executable")
    for flag in ("--android", "--native", "--abi", "--api-level", "--out"):
        if flag not in text:
            errors.append(f"build-deps.sh: option {flag} is not handled")


def main() -> int:
    check_manifest_binary()
    check_port_symbols()
    check_cmake_sources()
    check_versions()
    check_scripts()

    if errors:
        print("LV2 static checks failed:")
        for error in errors:
            print(f"  - {error}")
        return 1

    print("LV2 static checks OK: manifest, ports, CMake sources, versions and scripts")
    return 0


if __name__ == "__main__":
    sys.exit(main())
