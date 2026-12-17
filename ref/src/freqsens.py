"""Render frequency responses and group-delay-adjusted spectrograms."""

import sys
import wave
from argparse import ArgumentParser
from math import ceil
from pathlib import Path

import numpy as np
from matplotlib import rc_context
from matplotlib.backends.backend_agg import FigureCanvasAgg
from matplotlib.figure import Figure
from matplotlib.ticker import FuncFormatter, NullLocator
from numpy.typing import NDArray

from iq_demodulator import IQDemodulator
from tonal_filterbank import TonalFilterBank

_DEFAULT_PLOT_CUTOFF_RATIO = 0.05


def _save_png(figure: Figure, output_path: str | Path) -> None:
    output = Path(output_path)
    output.parent.mkdir(parents=True, exist_ok=True)
    figure.savefig(output, format="png", dpi=180, facecolor="white")


def plot_tonal_filterbank(
    output_path: str | Path,
    *,
    cutoff_ratio: float | None = _DEFAULT_PLOT_CUTOFF_RATIO,
    filter_order: int = 2,
) -> None:
    """Save the A0–C8 response plot at 48 kHz. Use None for the bank's cutoff default."""
    sample_rate = 48_000
    bank = TonalFilterBank(
        "A0",
        "C8",
        sample_rate_hz=sample_rate,
        cutoff_ratio=cutoff_ratio,
        filter_order=filter_order,
    )
    centers = bank.frequencies_hz
    nyquist = sample_rate / 2
    full_grid = np.linspace(-nyquist, nyquist, 12_001)
    detail_grid = np.geomspace(22, 5400, 7000)
    palette = ["#175C88", "#007C73", "#785195", "#A35430"]

    with rc_context(
        {
            "font.family": "DejaVu Sans",
            "font.size": 11,
            "text.color": "#162839",
            "axes.labelcolor": "#34495C",
            "xtick.color": "#34495C",
            "ytick.color": "#34495C",
            "axes.edgecolor": "#A5B6C4",
            "axes.axisbelow": True,
            "path.simplify": False,
        }
    ):
        figure = Figure(figsize=(12, 8.6))
        FigureCanvasAgg(figure)
        overview, detail = figure.subplots(2, 1, height_ratios=(1, 1.2))
        figure.subplots_adjust(
            left=0.095, right=0.967, top=0.835, bottom=0.135, hspace=0.56
        )
        figure.text(0.095, 0.945, "Tonal filter bank", fontsize=26, fontweight="bold")
        figure.text(
            0.095,
            0.904,
            "A0–C8  ·  88 equal-tempered channels  ·  A4 = 440 Hz  ·  Sample rate = 48 kHz",
            fontsize=11.5,
            color="#425A6E",
        )
        overview.axvspan(centers[0], centers[-1], color="#EAF3FA", zorder=0)

        for channel, center in enumerate(centers):
            cutoff = bank.cutoff_ratio * center
            # Use extra points near each peak to resolve the narrow bass channels.
            full = np.union1d(
                full_grid, np.linspace(center - 4 * cutoff, center + 4 * cutoff, 81)
            )
            close = np.union1d(detail_grid, [center - cutoff, center, center + cutoff])
            color = palette[channel % len(palette)]

            full_gain = np.abs(bank.channel_response(full, channel=channel))
            detail_gain = np.abs(bank.channel_response(close, channel=channel))
            overview.plot(
                full,
                20 * np.log10(np.maximum(full_gain, 1e-10)),
                color=color,
                alpha=0.43,
                linewidth=0.64,
            )
            detail.plot(
                close,
                20 * np.log10(np.maximum(detail_gain, 1e-10)),
                color=color,
                alpha=0.82,
                linewidth=0.78,
            )

        for axis in (overview, detail):
            axis.set_ylabel("Magnitude (dB)")
            axis.grid(True, color="#DCE5ED", linewidth=0.7)
            axis.spines[["top", "right"]].set_visible(False)
            axis.tick_params(length=3, pad=5)

        overview.set_title(
            "Full Nyquist interval", loc="left", fontweight="bold", pad=10
        )
        overview.set_xlim(-nyquist, nyquist)
        overview.set_ylim(-120, 3)
        overview.set_yticks([-120, -90, -60, -30, 0])
        overview.set_xticks(np.linspace(-nyquist, nyquist, 9))
        overview.xaxis.set_major_formatter(
            FuncFormatter(lambda hz, _: f"{hz / 1000:g}".replace("-", "−"))
        )
        overview.set_xlabel("Input frequency (kHz)")

        detail.set_title("Tonal range", loc="left", fontweight="bold", pad=10)
        detail.set_title(
            "Dashed line at −3 dB", loc="right", fontsize=10, color="#425A6E"
        )
        detail.set_xscale("log")
        detail.set_xlim(22, 5400)
        detail.set_ylim(-45, 4)
        detail.set_yticks([-40, -30, -20, -10, 0])
        octaves = [27.5 * 2**octave for octave in range(8)]
        detail.set_xticks(
            [*octaves, centers[-1]],
            [*(f"A{octave}\n{hz:g}" for octave, hz in enumerate(octaves)), "C8\n4186"],
        )
        detail.xaxis.set_minor_locator(NullLocator())
        detail.set_xlabel("Input frequency (Hz, log scale)")
        detail.axhline(
            20 * np.log10(2**-0.5),
            color="#687F92",
            linestyle=(0, (4, 4)),
            linewidth=0.8,
            zorder=0.5,
        )
        ticks = detail.get_xticklabels()
        ticks[-2].set_ha("right")
        ticks[-1].set_ha("left")
        figure.text(
            0.095,
            0.035,
            "Complex I/Q response  ·  Each channel’s −3 dB cutoff is "
            f"{100 * bank.cutoff_ratio:.4g}% of its center frequency",
            fontsize=10,
            color="#425A6E",
        )

        _save_png(figure, output_path)


def plot_frequency_response(
    output_path: str | Path,
    *,
    frequency_hz: float = 440,
    sample_rate_hz: float = 48_000,
    cutoff_ratio: float = _DEFAULT_PLOT_CUTOFF_RATIO,
    filter_order: int = 2,
) -> None:
    """Plot the magnitude and phase of one demodulator channel."""
    bank = IQDemodulator(
        [frequency_hz],
        sample_rate_hz=sample_rate_hz,
        cutoff_ratio=cutoff_ratio,
        filter_order=filter_order,
    )
    nyquist = sample_rate_hz / 2
    cutoff = cutoff_ratio * frequency_hz
    left = max(-nyquist, frequency_hz - 4 * cutoff)
    right = min(nyquist, frequency_hz + 4 * cutoff)
    frequencies = np.union1d(np.linspace(left, right, 801), [frequency_hz])
    response = bank.channel_response(frequencies, channel=0)
    phase = np.unwrap(np.angle(response))
    phase -= phase[np.searchsorted(frequencies, frequency_hz)]

    figure = Figure(figsize=(10, 6), layout="constrained")
    FigureCanvasAgg(figure)
    magnitude_axis, phase_axis = figure.subplots(2, 1, sharex=True)
    magnitude_axis.plot(frequencies, 20 * np.log10(np.maximum(np.abs(response), 1e-8)))
    magnitude_axis.set_ylabel("Magnitude (dB)")
    magnitude_axis.axhline(
        20 * np.log10(2**-0.5), color="0.45", linestyle=":", linewidth=0.8
    )
    phase_axis.plot(frequencies, np.rad2deg(phase))
    phase_axis.set_ylabel("Unwrapped phase (°)")
    phase_axis.set_xlabel("Input frequency (Hz)")
    phase_axis.set_xlim(left, right)
    for axis in (magnitude_axis, phase_axis):
        axis.grid(alpha=0.25)
        axis.axvline(frequency_hz, color="0.45", linestyle="--", linewidth=0.8)
    figure.suptitle(
        f"{frequency_hz:g} Hz channel · Butterworth order {filter_order} · "
        f"−3 dB cutoff {cutoff:g} Hz"
    )
    _save_png(figure, output_path)


def _wav_to_mono(
    data: bytes, sample_width: int, channels: int, floating_point: bool
) -> NDArray[np.float64]:
    if floating_point:
        values = np.frombuffer(data, dtype=f"=f{sample_width}")
        return values.reshape(-1, channels).mean(axis=1, dtype=np.float64)

    if sample_width == 1:
        samples = np.frombuffer(data, dtype=np.uint8).astype(np.int16) - 128
    elif sample_width == 3:
        octets = np.frombuffer(data, dtype=np.uint8).reshape(-1, 3).astype(np.int32)
        if sys.byteorder == "big":
            octets = octets[:, ::-1]
        packed = octets[:, 0] | (octets[:, 1] << 8) | (octets[:, 2] << 16)
        samples = (packed ^ 0x800000) - 0x800000
    else:
        samples = np.frombuffer(data, dtype=f"=i{sample_width}")

    return samples.reshape(-1, channels).mean(axis=1, dtype=np.float64) / (
        2 ** (8 * sample_width - 1)
    )


def _spectrogram_frames(
    audio: wave.Wave_read, bank: TonalFilterBank, hop_size: int
) -> tuple[NDArray[np.float64], NDArray[np.float64]]:
    sample_count = audio.getnframes()
    if sample_count == 0:
        raise ValueError("the WAV file contains no samples")
    if hop_size < 1:
        raise ValueError("hop size must be a positive integer")

    sample_rate = audio.getframerate()
    sample_width = audio.getsampwidth()
    floating_point = audio.getformat() == wave.WAVE_FORMAT_IEEE_FLOAT
    if floating_point and sample_width not in (4, 8):
        raise ValueError("floating-point WAV samples must use 32 or 64 bits")
    if not floating_point and sample_width not in (1, 2, 3, 4):
        raise ValueError("WAV samples must use 8-, 16-, 24-, or 32-bit PCM")
    channels = audio.getnchannels()
    delay_samples = bank.group_delay_seconds * sample_rate
    frame_count = (sample_count - 1) // hop_size + 1
    last_position = (frame_count - 1) * hop_size
    total_samples = max(
        sample_count, last_position + ceil(float(delay_samples.max())) + 1
    )
    aligned = np.zeros((frame_count, delay_samples.size), dtype=np.float64)

    # Interpolate between adjacent audio samples before decimating. The two
    # samples of a fractional delay may arrive in different input blocks.
    taps: list[tuple[int, int, float]] = []
    for channel, delay in enumerate(delay_samples):
        whole = int(delay)
        fraction = float(delay) - whole
        taps.append((channel, whole, 1 - fraction))
        if fraction:
            taps.append((channel, whole + 1, fraction))

    for start in range(0, total_samples, 8192):
        block_size = min(8192, total_samples - start)
        read_size = min(block_size, max(0, sample_count - start))
        data = audio.readframes(read_size)
        if len(data) != read_size * sample_width * channels:
            raise ValueError("truncated WAV sample data")

        samples = np.zeros(block_size, dtype=np.float64)
        samples[:read_size] = _wav_to_mono(data, sample_width, channels, floating_point)
        block = bank.process(samples)
        for channel, offset, weight in taps:
            first = max(0, (start - offset + hop_size - 1) // hop_size)
            if first >= frame_count:
                continue
            index = first * hop_size + offset - start
            stop = last_position + offset - start + 1
            values = block[index:stop:hop_size, channel]
            aligned[first : first + values.size, channel] += weight * values

    return np.arange(frame_count) * hop_size / sample_rate, aligned


def plot_spectrogram(
    audio_path: Path,
    output_path: Path,
    *,
    start_note: str = "A0",
    end_note: str = "C8",
    steps_per_semitone: int = 1,
    cutoff_ratio: float | None = None,
    filter_order: int = 2,
    hop_size: int = 128,
) -> None:
    """Plot time-aligned magnitudes from an uncompressed WAV recording."""
    if audio_path.resolve() == output_path.resolve():
        raise ValueError("the input WAV and output PNG must use different paths")

    with wave.open(str(audio_path), "rb") as audio:
        sample_rate = audio.getframerate()
        bank = TonalFilterBank(
            start_note,
            end_note,
            sample_rate_hz=sample_rate,
            steps_per_semitone=steps_per_semitone,
            cutoff_ratio=cutoff_ratio,
            filter_order=filter_order,
        )
        times, magnitudes = _spectrogram_frames(audio, bank, hop_size)
        duration = audio.getnframes() / sample_rate

    time_edges = np.concatenate(([0], (times[:-1] + times[1:]) / 2, [duration]))
    centers = bank.frequencies_hz
    half_step = 2 ** (1 / (24 * steps_per_semitone))
    frequency_edges = np.concatenate((centers / half_step, [centers[-1] * half_step]))
    levels = 20 * np.log10(np.maximum(magnitudes.T, 1e-4))

    figure = Figure(figsize=(12, 6), layout="constrained")
    FigureCanvasAgg(figure)
    axis = figure.subplots()
    mesh = axis.pcolormesh(
        time_edges, frequency_edges, levels, cmap="magma", vmin=-80, vmax=0
    )
    axis.set_yscale("log")
    axis.set_ylim(frequency_edges[0], frequency_edges[-1])
    axis.set_xlim(0, duration)
    axis.set_xlabel("Time (s), corrected for group delay")
    axis.set_ylabel("Channel frequency (Hz)")
    axis.set_title(
        f"{audio_path.name} · {start_note}–{end_note} · {sample_rate:g} Hz sample rate"
    )
    figure.colorbar(mesh, ax=axis, label="I/Q magnitude (dB re 1)")
    _save_png(figure, output_path)


def main(argv: list[str] | None = None) -> None:
    parser = ArgumentParser(prog="freqsens", description=__doc__)
    order_options = ArgumentParser(add_help=False)
    order_options.add_argument(
        "--filter-order", type=int, default=2, help="Butterworth order"
    )
    commands = parser.add_subparsers(dest="command", required=True)

    filterbank = commands.add_parser(
        "filterbank",
        parents=[order_options],
        help="plot the A0–C8 filter bank at 48 kHz",
    )
    filterbank.add_argument("output", type=Path, help="output PNG")
    cutoff_options = filterbank.add_mutually_exclusive_group()
    cutoff_options.add_argument(
        "--cutoff-ratio", type=float, default=_DEFAULT_PLOT_CUTOFF_RATIO
    )
    cutoff_options.add_argument(
        "--default-cutoff",
        action="store_const",
        const=None,
        dest="cutoff_ratio",
        help="derive the cutoff from the channel spacing",
    )

    response = commands.add_parser(
        "response",
        parents=[order_options],
        help="plot one channel’s magnitude and phase",
    )
    response.add_argument("output", type=Path, help="output PNG")
    response.add_argument(
        "--frequency", type=float, default=440, help="channel center in Hz"
    )
    response.add_argument(
        "--sample-rate", type=float, default=48_000, help="sample rate in Hz"
    )
    response.add_argument(
        "--cutoff-ratio", type=float, default=_DEFAULT_PLOT_CUTOFF_RATIO
    )

    spectrogram = commands.add_parser(
        "spectrogram",
        parents=[order_options],
        help="plot a delay-aligned WAV spectrogram",
    )
    spectrogram.add_argument("audio", type=Path, help="input uncompressed WAV")
    spectrogram.add_argument("output", type=Path, help="output PNG")
    spectrogram.add_argument("--start-note", default="A0")
    spectrogram.add_argument("--end-note", default="C8")
    spectrogram.add_argument("--steps-per-semitone", type=int, default=1)
    spectrogram.add_argument(
        "--cutoff-ratio", type=float, help="override the spacing-derived cutoff"
    )
    spectrogram.add_argument(
        "--hop-size", type=int, default=128, help="samples per plotted time step"
    )

    args = parser.parse_args(argv)
    try:
        match args.command:
            case "filterbank":
                plot_tonal_filterbank(
                    args.output,
                    cutoff_ratio=args.cutoff_ratio,
                    filter_order=args.filter_order,
                )
            case "response":
                plot_frequency_response(
                    args.output,
                    frequency_hz=args.frequency,
                    sample_rate_hz=args.sample_rate,
                    cutoff_ratio=args.cutoff_ratio,
                    filter_order=args.filter_order,
                )
            case "spectrogram":
                plot_spectrogram(
                    args.audio,
                    args.output,
                    start_note=args.start_note,
                    end_note=args.end_note,
                    steps_per_semitone=args.steps_per_semitone,
                    cutoff_ratio=args.cutoff_ratio,
                    filter_order=args.filter_order,
                    hop_size=args.hop_size,
                )
    except (EOFError, OSError, ValueError, wave.Error) as error:
        parser.error(str(error) or "invalid or truncated WAV")


def plot_filterbank_main() -> None:
    """Run the filter-bank command through its original entry point."""
    main(["filterbank", *sys.argv[1:]])


if __name__ == "__main__":
    main()
