# Third-party notices — Sonicmoon LV2 module

The LV2 host in `app/src/main/cpp/lv2/` builds against the following libraries. No source is
vendored in this repository: `dependencies/build-deps.sh` downloads pinned archives, checks their
SHA-256 and builds them with Meson. Licenses are kept in the extracted sources, and the versions
and hashes are recorded in `dependencies/versions.env` and `docs/LV2_ANDROID_BUILD.md`.

| Project | Version | License | Copyright |
|---|---|---|---|
| LV2 | 1.18.10 | ISC (some files 0BSD) | David Robillard and LV2 contributors |
| Lilv | 0.28.0 | ISC | David Robillard and Lilv contributors |
| Serd | 0.30.16 | ISC | David Robillard and Serd contributors |
| Sord | 0.16.20 | ISC | David Robillard and Sord contributors |
| Sratom | 0.6.14 | ISC | David Robillard and Sratom contributors |
| Zix | 0.6.2 | ISC | David Robillard and Zix contributors |

ISC is a permissive license and is compatible with the GPLv3 license of Sonicmoon. The combined
application is distributed under GPLv3.

Links:

- https://github.com/lv2/lv2
- https://github.com/lv2/lilv
- https://github.com/drobilla/serd
- https://github.com/drobilla/sord
- https://github.com/lv2/sratom
- https://github.com/drobilla/zix

The LV2 host code, the runtime chain and the test gain plugin in this directory are original work
of the Sonicmoon project and are licensed under GPL-3.0-or-later, like the rest of the application.

No code was copied from AAP-LV2, GuitarRackCraft, Opiqo Kitty/Multi or NNAGA. Their structure was
used as a reference only, as described in `docs/AUDIO_LV2_OBOE_AUDIT.md`.
