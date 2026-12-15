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

Build with a C11 compiler, Make, pkg-config, SDL2, FreeType, and OpenGL ES 2.0 development
headers. On Debian or Ubuntu, install `build-essential`, `pkg-config`,
`libsdl2-dev`, `libfreetype-dev`, and `libgles-dev`.

```sh
make -j
./build/app/linux/freqsens
```

Click the gear or press `O` to overlay the left options panel on the full-window
spectrogram. It offers 12, 24, or 48 tones per octave, Butterworth orders 1–8,
and Inferno, Magma, or Viridis. Drag the filter ratio slider from 0.5% to
10% and release to apply it, or select **Auto** for the spacing-derived ratio.
Changing the filter settings starts a new analysis history.

The **Color range** slider sets the dBFS levels for the first and last colors
in the palette. The default range is −72 to 0 dBFS, and the handles can move
between −100 and 0 dBFS. A narrower range makes smaller level differences
produce larger color changes. The slider recolors the visible history as you drag.

The build copies the bundled Manrope font and its license from `assets/` into
the app's `assets/` directory next to the executable.

Drag the plot to orbit in 3D, scroll to zoom, press `R` for the near-overhead
view, and press `Esc` to quit.

`make core` builds `build/src/libfreqsens.a` without the app dependencies.
Object files mirror `src/` and `app/` under `build/`. The build accepts `CC`, `AR`,
`BUILD_DIR`, and `SIMD=0` to omit the explicit SIMD hints. Application targets
load `app/$(PLATFORM)/build.mk` with `PLATFORM=linux` by default. The shared
analysis and GLES2 renderer live in `app/common/`, with SDL setup and audio
capture in `app/linux/`.
