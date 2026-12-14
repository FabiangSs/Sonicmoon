# LV2 dependencies (pinned)

This directory builds the four RDF/plugin libraries that the LV2 host needs, plus the LV2
headers and `.ttl` specifications. Nothing is vendored as source and nothing is committed as a
binary: `build-deps.sh` downloads the pinned archives, checks their SHA-256, and builds them with
Meson.

| Package | Version | License | Produces |
|---|---|---|---|
| lv2 | 1.18.10 | ISC / 0BSD | headers, `.ttl`, `lv2.pc` |
| zix | 0.6.2 | ISC | `libzix-0.a` |
| serd | 0.32.10 | ISC | `libserd-0.a` |
| sord | 0.16.20 | ISC | `libsord-0.a` |
| sratom | 0.6.14 | ISC | `libsratom-0.a` |
| lilv | 0.28.0 | ISC | `liblilv-0.a` |

serd must be 0.32.0 or newer: lilv 0.28.0 uses `SERD_UNSPECIFIED`, which older serd headers do
not define, and the lilv build then fails.

Versions and hashes live in [versions.env](versions.env). See
[docs/LV2_ANDROID_BUILD.md](../../../../../../docs/LV2_ANDROID_BUILD.md) for the full build flow.

## Why Meson and not CMake / NDK

lilv, serd, sord, sratom, zix and lv2 all use Meson upstream. Running Meson once per dependency
outside Gradle is simpler and less fragile than maintaining our own source lists and generated
headers inside CMake. Gradle never calls Meson: the dependencies are built by a separate GitHub
Actions job and consumed as a prefix of headers and static libraries.

## Android

```bash
./build-deps.sh --android --abi arm64-v8a --api-level 29 --out /path/to/prefix
```

The script writes a Meson cross file for the NDK, builds every package as a static library with
`-fPIC`, and installs into `--out`. Only `arm64-v8a` is enabled at this stage.

## Native (for the host tests)

```bash
./build-deps.sh --native --out /path/to/prefix
```

The native build exists only so the host and the gain plugin can be tested on the CI runner with
the exact same library versions used on Android.

## Cache

Downloaded archives are stored in `SONICMOON_LV2_DEPS_CACHE` (default `./.cache`). GitHub Actions
caches that directory with a key derived from `versions.env`. `prefix/` and `.cache/` are ignored
by Git.
