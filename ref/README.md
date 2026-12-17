# Python reference implementation

`IQDemodulator` tracks a set of frequencies in a stream of real samples. Each
channel mixes the input to baseband, applies a Butterworth low-pass to I and Q,
and returns the magnitude. `filter_order` accepts positive integers and defaults
to 2. Higher orders give steeper rejection and add group delay. Each channel's
digital −3 dB cutoff is its target frequency multiplied by `cutoff_ratio`.
A ratio of `0.05` gives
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

## Equal-tempered filter bank

`TonalFilterBank` takes an inclusive note range in scientific pitch notation
such as `A0`, `F#3`, or `Bb3`. The grid uses A4 = 440 Hz. The default of one
step per semitone gives 12 channels per octave. Set `steps_per_semitone` to
`2` for 24 or `4` for 48.

```python
from tonal_filterbank import TonalFilterBank

bank = TonalFilterBank(
    "A0", "C8", sample_rate_hz=48_000, steps_per_semitone=2, filter_order=4
)
magnitudes = bank.process([0.1, 0.2, 0.3])  # Shape (3, 175)
frequencies = bank.frequencies_hz
delays = bank.group_delay_seconds
```

The cutoff defaults to the ratio that makes neighboring channels meet at their
−3 dB points. Pass `cutoff_ratio` to set it explicitly. The frequency and
center-frequency group-delay arrays match the columns of the magnitude output.

## Run the tests and checks

Run these commands from `ref/`.

```sh
uv run --locked python -m unittest discover -s test -v
uv run --locked ruff check
uv run --locked ruff format --check
uv run --locked ty check
```

## Plot with the `freqsens` CLI

Run these commands from the repository root.

```sh
uv run --locked --project ref freqsens filterbank doc/images/tonal_filterbank.png
uv run --locked --project ref freqsens response channel.png --frequency 440 --filter-order 4
uv run --locked --project ref freqsens spectrogram recording.wav spectrogram.png
```

`filterbank` plots the 88 channels from A0 to C8 at 48 kHz with the original 5%
cutoff ratio. Use `--default-cutoff` for the spacing-derived cutoff. `response`
shows magnitude and phase around one channel’s passband.

`spectrogram` reads 8-, 16-, 24-, or 32-bit integer PCM and 32- or 64-bit
floating-point WAV at the recorded sample rate and averages the audio channels
to mono. It uses A0–C8 and the spacing-derived cutoff by default.
Set `--start-note` and `--end-note` for a
different pitch range, with all channels at or below the recording's Nyquist
frequency. Each envelope is shifted earlier by its center-frequency group
delay using linear interpolation between adjacent audio samples before the
plotting hop is applied. The analysis adds silence at the end to account for
the delay and plots the recording's original duration.
