#!/usr/bin/env bash
# Build the pinned LV2 host dependencies (lv2, zix, serd, sord, sratom, lilv).
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Usage:
#   ./build-deps.sh --android --abi arm64-v8a --api-level 29 --out <prefix>
#   ./build-deps.sh --native --out <prefix>
#
# Options:
#   --android          Cross-compile with the Android NDK (default: --native).
#   --native           Build for the machine that runs the script (used for tests).
#   --abi <abi>        Android ABI. Only arm64-v8a is supported at this stage.
#   --api-level <n>    Android API level, default 29 (Sonicmoon minSdk).
#   --out <prefix>     Install prefix. Default: <this dir>/prefix/<mode>-<abi>.
#   --jobs <n>         Parallel build jobs. Default: CPU count.
#   --ndk <path>       NDK path. Default: $ANDROID_NDK_HOME or $ANDROID_NDK_LATEST_HOME.
#
# Requirements: curl, tar, sha256sum, meson, ninja, and for --android the NDK.
#
# Output layout (prefix):
#   include/lv2/...        LV2 headers
#   include/lilv-0/lilv/lilv.h Lilv headers
#   include/serd-0/...     Serd/Sord/Sratom/Zix headers
#   lib/lib*.a             Static libraries
#   lib/pkgconfig/*.pc     pkg-config files
#
# Nothing here is run in the Freebuff sandbox. GitHub Actions runs it.

set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

MODE="native"
ABI="arm64-v8a"
API_LEVEL="29"
PREFIX=""
JOBS=""
NDK="${ANDROID_NDK_HOME:-${ANDROID_NDK_LATEST_HOME:-}}"
CACHE_DIR="${SONICMOON_LV2_DEPS_CACHE:-$HERE/.cache}"

PACKAGES=(lv2 zix serd sord sratom lilv)

usage() {
  sed -n '5,20p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
}

while [ $# -gt 0 ]; do
  case "$1" in
    --android) MODE="android"; shift ;;
    --native) MODE="native"; shift ;;
    --abi) ABI="$2"; shift 2 ;;
    --api-level) API_LEVEL="$2"; shift 2 ;;
    --out) PREFIX="$2"; shift 2 ;;
    --jobs) JOBS="$2"; shift 2 ;;
    --ndk) NDK="$2"; shift 2 ;;
    -h|--help) usage; exit 0 ;;
    *) echo "error: unknown argument: $1" >&2; exit 2 ;;
  esac
done

if [ -z "$JOBS" ]; then
  JOBS="$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)"
fi

if [ -z "$PREFIX" ]; then
  if [ "$MODE" = "android" ]; then
    PREFIX="$HERE/prefix/$ABI"
  else
    PREFIX="$HERE/prefix/native"
  fi
fi

# shellcheck disable=SC1091
source "$HERE/versions.env"

WORK="$PREFIX/.build"
mkdir -p "$PREFIX" "$WORK" "$CACHE_DIR"

CROSS_FILE=""

if [ "$MODE" = "android" ]; then
  case "$ABI" in
    arm64-v8a) TRIPLE="aarch64-linux-android" ;;
    *) echo "error: ABI '$ABI' is not supported yet; only arm64-v8a is enabled" >&2; exit 2 ;;
  esac

  if [ -z "$NDK" ]; then
    echo "error: --android needs an NDK. Set ANDROID_NDK_HOME or pass --ndk." >&2
    exit 2
  fi

  NDK_HOST_TAG="${NDK_HOST_TAG:-linux-x86_64}"
  TOOLCHAIN="$NDK/toolchains/llvm/prebuilt/$NDK_HOST_TAG"

  if [ ! -d "$TOOLCHAIN" ]; then
    echo "error: NDK toolchain not found at $TOOLCHAIN" >&2
    exit 2
  fi

  CROSS_FILE="$WORK/android-$ABI-$API_LEVEL.ini"
  cat > "$CROSS_FILE" <<EOF
[binaries]
c = '$TOOLCHAIN/bin/${TRIPLE}${API_LEVEL}-clang'
ar = '$TOOLCHAIN/bin/llvm-ar'
strip = '$TOOLCHAIN/bin/llvm-strip'
ranlib = '$TOOLCHAIN/bin/llvm-ranlib'
pkg-config = 'pkg-config'

[properties]
needs_exe_wrapper = true
# No sys_root on purpose: Meson prefixes every pkg-config include path with it,
# so -isystem paths were incorrectly prefixed by the cross sysroot and sord could
# not find serd/serd.h. The NDK clang already uses its own sysroot.

[host_machine]
system = 'android'
cpu_family = 'aarch64'
cpu = 'aarch64'
endian = 'little'

[built-in options]
c_args = ['-fPIC', '-D_GNU_SOURCE', '-D_POSIX_C_SOURCE=200809L', '-D__ANDROID_API__=${API_LEVEL}']
c_link_args = []
EOF

  echo "== Android cross build: abi=$ABI api=$API_LEVEL ndk=$NDK"
else
  echo "== Native build for LV2 host tests"
fi

export PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig"
export PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig"

meson_options_for() {
  case "$1" in
    lv2)    echo "-Dtests=disabled -Dplugins=disabled -Ddocs=disabled" ;;
    zix)    echo "-Dtests=disabled -Dtests_cpp=disabled -Dbenchmarks=disabled -Ddocs=disabled -Dhtml=disabled" ;;
    serd)   echo "-Dtests=disabled -Dtools=disabled -Ddocs=disabled" ;;
    sord)   echo "-Dtests=disabled -Dtools=disabled -Ddocs=disabled -Dman=disabled" ;;
    sratom) echo "-Dtests=disabled -Ddocs=disabled" ;;
    lilv)   echo "-Dtests=disabled -Dtools=disabled -Ddocs=disabled -Dbindings_py=disabled -Dbindings_cpp=disabled -Ddynmanifest=disabled" ;;
    *) echo "" ;;
  esac
}

# Print the end of a Meson log to the job output so a failure is readable in the
# Actions UI without downloading the artifacts.
show_failure() {
  local step="$1" pkg="$2" log="$3" line=""
  echo "" >&2
  echo "error: $step failed for $pkg (log: $log)" >&2
  # Annotations are readable through the check-runs API without a login, so the
  # real error line stays visible even when the job log needs a session.
  local matches=""
  if [ -f "$log" ]; then
    matches="$(grep -iE 'error|failed|fatal|undefined reference|cannot find' "$log" | tail -n 8 || true)"
  fi
  if [ -n "$matches" ]; then
    while IFS= read -r line; do
      echo "::error title=$step $pkg::$line" >&2
    done <<< "$matches"
  fi
  echo "----- last 60 lines of $log -----" >&2
  tail -n 60 "$log" >&2 || true
  echo "---------------------------------" >&2
  exit 1
}

fetch_package() {
  local name="$1" version url sha archive
  version="$(eval "printf '%s' \"\${${name^^}_VERSION}\"")"
  url="$(eval "printf '%s' \"\${${name^^}_URL}\"")"
  sha="$(eval "printf '%s' \"\${${name^^}_SHA256}\"")"

  archive="$CACHE_DIR/$(basename "$url")"

  if [ ! -f "$archive" ]; then
    echo "-- downloading $(basename "$url")" >&2
    # Timeouts keep a stalled download from hanging the CI job for minutes.
    curl -fsSL --retry 3 --retry-delay 2 --retry-all-errors \
      --connect-timeout 20 --max-time 300 -o "$archive.part" "$url"
    mv "$archive.part" "$archive"
  fi

  echo "$sha  $archive" | sha256sum -c - >&2

  if [ ! -d "$WORK/$name-$version" ]; then
    tar -xf "$archive" -C "$WORK"
  fi

  echo "$WORK/$name-$version"
}

for pkg in "${PACKAGES[@]}"; do
  srcdir="$(fetch_package "$pkg")"
  builddir="$WORK/build-$pkg-$MODE-$ABI"

  echo "== $pkg: $srcdir -> $builddir"

  rm -rf "$builddir"

  cross_args=()
  if [ "$MODE" = "android" ]; then
    cross_args=(--cross-file "$CROSS_FILE")
  fi

  setup_log="$WORK/meson-setup-$pkg.log"
  compile_log="$WORK/meson-compile-$pkg.log"
  install_log="$WORK/meson-install-$pkg.log"

  # Word splitting of the option string is intended.
  # shellcheck disable=SC2046
  if ! meson setup "$builddir" "$srcdir" \
    --prefix "$PREFIX" \
    --libdir lib \
    --default-library static \
    --buildtype release \
    --wrap-mode nodownload \
    "${cross_args[@]}" \
    $(meson_options_for "$pkg") \
    > "$setup_log" 2>&1; then
    show_failure "meson setup" "$pkg" "$setup_log"
  fi

  if ! meson compile -C "$builddir" -j "$JOBS" > "$compile_log" 2>&1; then
    show_failure "meson compile" "$pkg" "$compile_log"
  fi

  if ! meson install -C "$builddir" --only-changed > "$install_log" 2>&1; then
    show_failure "meson install" "$pkg" "$install_log"
  fi
done

echo "== Dependencies installed in $PREFIX"
find "$PREFIX/include" -maxdepth 1 -mindepth 1 -type d | sort
find "$PREFIX/lib" -maxdepth 1 -name '*.a' | sort
