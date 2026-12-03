# Vendored: WORLD (M. Morise)

- Upstream: https://github.com/mmorise/World
- Commit: f8dd5fb289db6a7f7f704497752bf32b258f9151 (the exact version
  OpenUtau's built-in worldline resampler pins)
- Files kept: src/*.cpp needed for Harvest / CheapTrick / D4C / Synthesis,
  src/world/*.h, LICENSE.txt. dio.cpp / stonemask.cpp / codec.cpp /
  synthesisrealtime.cpp and the tools/tests are not compiled.
- Patch applied: cpp/third_party/world.patch from
  https://github.com/stakira/OpenUtau (adds per-bin tension and per-frame
  breathiness / voicing gains to Synthesis, plus a D4C spectrum guard).
- Local symbol renames: Ooura FFT internals and matlabfunctions helpers are
  prefixed with w1_ so they do not collide with tn_fnds' own older
  WORLD-derived sources (dio.cpp / fft.cpp / matlabfunctions.cpp).
- License: modified BSD (see LICENSE.txt). tn_fndScream itself stays MIT.
