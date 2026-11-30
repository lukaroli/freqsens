# Python reference implementation

`IQDemodulator` tracks a set of frequencies in a stream of real samples. Each
channel mixes the input to baseband, applies a second-order Butterworth low-pass
to I and Q, and returns the magnitude. The digital −3 dB cutoff for each channel
is its target frequency multiplied by `cutoff_ratio`. A ratio of `0.05` gives
cutoffs of 22 Hz and 44 Hz for targets of 440 Hz and 880 Hz, respectively.
Target frequencies must be positive and at or below Nyquist. The resulting
cutoffs must be above zero and below Nyquist.

```python
from iq_demodulator import IQDemodulator

demodulator = IQDemodulator([440, 880], sample_rate_hz=8000, cutoff_ratio=0.05)
first = demodulator.process_sample(1.0)
next_samples = demodulator.process([0.9, 0.7, 0.4])
```

The channels follow the order of the input frequencies. The filter and
oscillator state carry across calls. `process` returns one row per sample.
The output is raw I/Q magnitude. A settled real tone centered on a channel
yields about half its peak amplitude when the filter sufficiently rejects its
negative-frequency image.

Run the example and checks from `ref/`.

```sh
uv run --locked ref
uv run --locked ruff check
uv run --locked ruff format --check
uv run --locked ty check
```

## Reproduce the tonal filter bank plot

From the repository root, render the 88 channels from A0 to C8 at 48 kHz with a
5% cutoff ratio.

```sh
uv run --locked --project ref plot-tonal-filterbank doc/images/tonal_filterbank.png
```

The same generator is available as `tonal_filterbank.plot_tonal_filterbank(path)`.
