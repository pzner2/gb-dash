# GB Dash CE

Geometry Dash for the TI-84 Plus CE (Python), native C with the CE C/C++ Toolchain + graphx.
Port of "GB Dash" by TiTi.

## Modules so far
1. Build pipeline + fixed-timestep loop + frame-time readout (`src/m1_timing.c`)
2. GBDK shim: video-memory emulation + 160x144 software renderer (`src/gb_shim.*`, demo in `src/m2_demo.c`)

Launcher (`src/main.c`): [2nd] = Module 1 test, [enter] = Module 2 demo, [clear] = quit.

## Build
Push to GitHub, open the Actions tab, download the `GBDASH` artifact (`GBDASH.8xp`).
The toolchain version is pinned in `.github/workflows/build.yml` (`CEDEV_VERSION`).
Needs the matching CE C Libraries (clibs) on the calculator.
