"""Build and plot equal-tempered filter banks."""

from argparse import ArgumentParser
from math import isfinite, log, tanh
from pathlib import Path
from re import fullmatch

import numpy as np
from numpy.typing import ArrayLike, NDArray

from iq_demodulator import IQDemodulator

_DEFAULT_PLOT_CUTOFF_RATIO = 0.05


def _note_number(note: str) -> int:
    match = fullmatch(r"([A-Ga-g])([#♯b♭]?)(-?[0-9]+)", note)
    if match is None:
        raise ValueError(f"expected a note such as A0 or F#3, got {note!r}")

    letter, accidental, octave = match.groups()
    semitone = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}
    offset = {"": 0, "#": 1, "♯": 1, "b": -1, "♭": -1}
    return 12 * (int(octave) + 1) + semitone[letter.upper()] + offset[accidental]


class TonalFilterBank:
    """Track an inclusive range of equal-tempered pitches with A4 at 440 Hz."""

    def __init__(
        self,
        start_note: str,
        end_note: str,
        *,
        sample_rate_hz: float,
        steps_per_semitone: int = 1,
        cutoff_ratio: float | None = None,
        filter_order: int = 2,
    ) -> None:
        if (
            isinstance(steps_per_semitone, bool)
            or not isinstance(steps_per_semitone, int)
            or steps_per_semitone <= 0
        ):
            raise ValueError("steps_per_semitone must be a positive integer")
        if not isfinite(sample_rate_hz) or sample_rate_hz <= 0:
            raise ValueError("sample_rate_hz must be finite and positive")

        start = _note_number(start_note)
        end = _note_number(end_note)
        if end < start:
            raise ValueError("end_note must be at or above start_note")

        # Check the endpoints before allocating the channel grid.
        try:
            start_hz = 440 * 2.0 ** ((start - 69) / 12)
            end_hz = 440 * 2.0 ** ((end - 69) / 12)
        except OverflowError as error:
            raise ValueError(
                "notes must be positive and at or below Nyquist"
            ) from error
        if start_hz <= 0 or end_hz > sample_rate_hz / 2:
            raise ValueError("notes must be positive and at or below Nyquist")

        if cutoff_ratio is None:
            # Place the -3 dB points of adjacent channels at the same frequency.
            tones_per_octave = 12 * steps_per_semitone
            cutoff_ratio = tanh(log(2) / (2 * tones_per_octave))

        steps = np.arange((end - start) * steps_per_semitone + 1)
        pitches = start + steps / steps_per_semitone
        frequencies = 440 * 2.0 ** ((pitches - 69) / 12)
        self._demodulator = IQDemodulator(
            frequencies,
            sample_rate_hz=sample_rate_hz,
            cutoff_ratio=cutoff_ratio,
            filter_order=filter_order,
        )
        self._cutoff_ratio = cutoff_ratio

    @property
    def frequencies_hz(self) -> NDArray[np.float64]:
        """Return the channel centers in ascending pitch order."""
        return self._demodulator.frequencies_hz

    @property
    def group_delay_seconds(self) -> NDArray[np.float64]:
        """Return center-frequency group delays in channel order."""
        return self._demodulator.group_delay_seconds

    @property
    def cutoff_ratio(self) -> float:
        """Return the -3 dB cutoff as a fraction of each channel's center."""
        return self._cutoff_ratio

    def channel_response(
        self, frequencies_hz: NDArray[np.float64], *, channel: int
    ) -> NDArray[np.complex128]:
        """Return the complex gain at signed input frequencies for one channel."""
        return self._demodulator.channel_response(frequencies_hz, channel=channel)

    def process_sample(self, sample: float) -> NDArray[np.float64]:
        """Advance the stream by one sample and return one magnitude per channel."""
        return self._demodulator.process_sample(sample)

    def process(self, samples: ArrayLike) -> NDArray[np.float64]:
        """Continue the stream and return magnitudes shaped (samples, channels)."""
        return self._demodulator.process(samples)


def plot_tonal_filterbank(
    output_path: str | Path,
    *,
    cutoff_ratio: float | None = _DEFAULT_PLOT_CUTOFF_RATIO,
    filter_order: int = 2,
) -> None:
    """Save the A0–C8 response plot at 48 kHz. Use None for the bank's cutoff default."""
    from matplotlib import rc_context
    from matplotlib.backends.backend_agg import FigureCanvasAgg
    from matplotlib.figure import Figure
    from matplotlib.ticker import FuncFormatter, NullLocator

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

        output = Path(output_path)
        output.parent.mkdir(parents=True, exist_ok=True)
        figure.savefig(output, format="png", dpi=180, facecolor="white")


def main() -> None:
    parser = ArgumentParser(description="Plot the A0–C8 tonal filter bank.")
    parser.add_argument("output_path", type=Path, help="path to the output PNG")
    parser.add_argument(
        "--default-cutoff",
        action="store_const",
        const=None,
        default=_DEFAULT_PLOT_CUTOFF_RATIO,
        dest="cutoff_ratio",
        help="derive the cutoff from the channel spacing",
    )
    parser.add_argument("--filter-order", type=int, default=2, help="Butterworth order")
    args = parser.parse_args()
    plot_tonal_filterbank(
        args.output_path, cutoff_ratio=args.cutoff_ratio, filter_order=args.filter_order
    )
