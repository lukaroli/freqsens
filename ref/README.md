# Python reference implementation

`IQDemodulator` tracks a set of frequencies in a stream of real samples. Each
channel mixes the input to baseband, applies a one-pole low-pass to I and Q,
and returns the magnitude. `lowpass_hz` sets the filter's digital −3 dB cutoff.

```python
from iq_demodulator import IQDemodulator

demodulator = IQDemodulator([440, 880], sample_rate_hz=8000, lowpass_hz=10)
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
