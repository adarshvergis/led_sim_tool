# Vendored third-party sources

The sources are copied unmodified from the upstream release tarballs. Only the files the build needs are kept.

| Library   | Version | Commit                                   | Licence           | Files kept |
|-----------|---------|------------------------------------------|-------------------|------------|
| Dear ImGui | v1.93.1 | 1ddd7ee13d12cf2663ca175141e38398fab39711 | MIT               | core `imgui*.cpp/h`, `imstb_*.h`, `imconfig.h`, `backends/imgui_impl_win32.*`, `backends/imgui_impl_opengl3*` |
| ImPlot    | v1.1    | 819f200639455a58b6b3d4156b70e4271aeb2d00 | MIT               | `implot.cpp/h`, `implot_internal.h`, `implot_items.cpp` |
| miniaudio | 0.11.26 | 877ea4a7c2601c7b0f2a44e83dfac42e6470fea6 | Public domain / MIT-0 | `miniaudio.h` (the implementation is compiled from `src/app/miniaudio_impl.c`) |

Upstream URLs:
- https://github.com/ocornut/imgui/archive/refs/tags/v1.93.1.tar.gz (sha256 `ab054563b427b32d3096a1bd975813d355aaabecfeb537f13cfda9d1dedfe2af`)
- https://github.com/epezent/implot/archive/refs/tags/v1.1.tar.gz (sha256 `f13e1e111db2df1687e1568644429c2184eb5115867dc76bb0a8bd17a2e72ae8`)
- https://github.com/mackron/miniaudio/archive/refs/tags/0.11.26.tar.gz (sha256 `838ba55a21c9142adf7b76bdc4351e5cd8b7ae128f46b25ec25f94ae9969c600`)

To update: download the new tarball, copy over the same file list, then rebuild with `scripts/clean_build.sh`.
