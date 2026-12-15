# freqsens

Freqsens tracks the strength of selected frequencies in a signal over time. It serves a similar purpose to the short-time Fourier transform (STFT) and processes samples as they arrive using a bank of I/Q demodulators.

Each demodulator mixes the input with a complex oscillator to shift its target frequency to zero. It low-pass filters the in-phase (I) and quadrature (Q) components, then takes the magnitude of the filtered result to estimate the signal strength near that frequency. The cutoff scales with the target frequency, giving every channel the same relative bandwidth.

## Repo structure

```
ref/ - python library that contains the reference implementation of the algorithm
doc/ - documentation
src/ - optimized c implementation
app/ - standalone spectrogram viewer and shared application code
test/ - test the optimized against the reference implementation
```

## Linux spectrogram viewer

The standalone C viewer opens on a near-overhead view of the 3D spectrogram.
New samples enter on the right, and pitch rises from A0 at the bottom to C8
at the top. The viewer starts capturing from the default microphone and displays
the signal in Inferno. It buffers the faster channels to align them with the
lowest channel's group delay.

Build with a C11 compiler, Make, CMake 3.24 or newer, Ninja, pkg-config, and
development headers for FreeType, EGL, and OpenGL ES. SDL3 3.4.22 is bundled
in `app/lib/`. Make verifies the release archive's SHA-256 and builds SDL3
statically from the bundled source. The Dockerfile installs the build tools
and Linux audio and display development packages.

```sh
make -j
./build/app/linux/freqsens
```

The devcontainer also installs the arm64 viewer dependencies on amd64 hosts.
To include them in a standalone Docker build, pass
`--build-arg INSTALL_ARM64_APP_DEPS=1`. Build the arm64 viewer in that image with
`make -j TARGET_TRIPLE=aarch64-linux-gnu`. Its binary is written to
`build/aarch64-linux-gnu/app/linux/freqsens`.

Click the gear or press `O` to overlay the left options panel on the full-window
spectrogram. It offers 12, 24, or 48 tones per octave, Butterworth orders 1–8,
and Inferno, Magma, or Viridis. Drag the filter ratio slider from 0.5% to
10% and release to apply it, or select **Auto** for the spacing-derived ratio.
Changing the filter settings starts a new analysis history.

The **Color range** slider sets the dBFS levels for the first and last colors
in the palette. The default range is −72 to 0 dBFS, and the handles can move
between −100 and 0 dBFS. A narrower range makes smaller level differences
produce larger color changes. The slider recolors the visible history as you drag.

The build copies the bundled Manrope font and the Manrope and SDL3 licenses
into the app's `assets/` directory next to the executable.

Drag the plot to orbit in 3D, scroll to zoom, press `R` for the near-overhead
view, and press `Esc` to quit.

`make core` builds `build/src/libfreqsens.a` without the app dependencies.
Object files mirror `src/` and `app/` under `build/`. The build accepts `CC`, `AR`,
`BUILD_DIR`, and `SIMD=0` to omit the explicit SIMD hints. Application targets
load `app/$(PLATFORM)/build.mk` with `PLATFORM=linux` by default. The shared
analysis and GLES2 renderer live in `app/common/`, with SDL setup and audio
capture in `app/linux/`.
