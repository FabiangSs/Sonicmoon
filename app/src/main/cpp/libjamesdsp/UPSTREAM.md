# libjamesdsp (vendored)

This folder holds a copy of the JamesDSP native library. It is no
longer a git submodule. The sources are stored in this repository.

- Upstream: https://github.com/ThePBone/JamesDSPManager
- Branch: `extensions`
- Commit: `1b9f89dbd4b332a07724beb41d58bc2ffcb05395`
- Copied from: `Main/libjamesdsp/jni`

The CMake files use the sources in `jni/jamesdsp/jdsp`.

To update the sources, copy the new `Main/libjamesdsp/jni` content over
this folder and change the commit hash above.
