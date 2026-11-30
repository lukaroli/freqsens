"""Render the reference filter bank for the 88 equal-tempered piano notes."""

from argparse import ArgumentParser
from pathlib import Path

import numpy as np
from matplotlib import rc_context
from matplotlib.backends.backend_agg import FigureCanvasAgg
from matplotlib.figure import Figure
from matplotlib.ticker import FuncFormatter, NullLocator

from iq_demodulator import IQDemodulator


def plot_tonal_filterbank(output_path: str | Path) -> None:
    """Save the A0–C8 response plot at 48 kHz with a 5% cutoff ratio."""
    sample_rate = 48_000
    cutoff_ratio = 0.05
    notes = np.arange(21, 109)
    centers = 440 * 2.0 ** ((notes - 69) / 12)
    bank = IQDemodulator(centers, sample_rate_hz=sample_rate, cutoff_ratio=cutoff_ratio)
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
            cutoff = cutoff_ratio * center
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
            "Complex I/Q response  ·  Each channel’s −3 dB cutoff is 5% of its center frequency",
            fontsize=10,
            color="#425A6E",
        )

        output = Path(output_path)
        output.parent.mkdir(parents=True, exist_ok=True)
        figure.savefig(output, format="png", dpi=180, facecolor="white")


def main() -> None:
    parser = ArgumentParser(description="Plot the A0–C8 tonal filter bank.")
    parser.add_argument("output_path", type=Path, help="path to the output PNG")
    plot_tonal_filterbank(parser.parse_args().output_path)
