# Third-party software

Versions are pinned: submodules by commit, downloads by checksum or toolchain version. When you publish a build, include the licence text of everything marked "in the app". The MCP server contains the same components except SDL and the KaTeX fonts, and the build puts their texts in `build-web/mcp/licences`, which also serves for the web app once SDL's is added.

| Component | Version | Licence | Used for | In the app |
|---|---|---|---|---|
| [SymEngine](https://github.com/symengine/symengine) | 0.16.1, `2450a97` | MIT, `external/symengine/LICENSE` | Derivatives and simplification | yes |
| cereal, fast_float (inside SymEngine) | as shipped with SymEngine | BSD-3-Clause; MIT, Apache-2.0 or BSL-1.0 | SymEngine | yes |
| [Boost.Multiprecision and Boost.Config](https://www.boost.org) | 1.92, fetched by SymEngine's build with fixed checksums | BSL-1.0 | Exact numbers in SymEngine | yes |
| [cimgui](https://github.com/cimgui/cimgui) | `5d7cc7e` | MIT, `external/cimgui/LICENSE` | C interface to Dear ImGui | yes |
| [Dear ImGui](https://github.com/ocornut/imgui) | 1.93.1 WIP, `d88f238` | MIT, `external/cimgui/imgui/LICENSE.txt` | Interface | yes |
| [cimplot](https://github.com/cimgui/cimplot) | `1894cd2` | MIT, `external/cimplot/LICENSE` | C interface to ImPlot | yes |
| [ImPlot](https://github.com/epezent/implot) | 1.1 WIP, `851cdbd` | MIT, `external/cimplot/implot/LICENSE` | Plots | yes |
| [SDL](https://libsdl.org) | 3.2.30 on the web, from Emscripten; the system's SDL3 on the desktop | Zlib | Window and input | yes |
| [Emscripten](https://emscripten.org) runtime | 5.0.0 | MIT or NCSA; musl MIT; libc++ Apache-2.0 with LLVM exception | Web build | yes |
| Karla Regular | with Dear ImGui | SIL OFL 1.1 | Body text | yes |
| Cousine Regular | with Dear ImGui | SIL OFL 1.1 | Model editor | yes |
| [KaTeX fonts](https://github.com/KaTeX/KaTeX) Main Regular, Math Italic, Size2 and Size4 | KaTeX 0.16.28, unchanged copies in `assets/fonts` | SIL OFL 1.1, `docs/licences/fonts-OFL.txt` | Formulas, and the logo in `assets/logo`, drawn from two of their outlines | yes, not in the MCP server |
| Roboto Medium | with Dear ImGui | Apache-2.0 | Pane titles | yes |
| [MCP TypeScript client](https://github.com/modelcontextprotocol/typescript-sdk) and its 13 dependencies | 2.6.0, `tests/mcp/official/package-lock.json` | see each package | One compatibility test of the MCP server | no |
| [Unity](https://github.com/ThrowTheSwitch/Unity) | 2.7.0, `b6763fb` | MIT, `external/Unity/LICENSE.txt` | Tests | no |
| [NIST StRD](https://www.itl.nist.gov/div898/strd/) data | retrieved 2026-12-23 | US government work | Reference fits in `tests/data/nist` | no |
