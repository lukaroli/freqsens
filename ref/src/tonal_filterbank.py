"""Build equal-tempered filter banks."""

from math import isfinite, log, tanh
from re import fullmatch

import numpy as np
from numpy.typing import ArrayLike, NDArray

from iq_demodulator import IQDemodulator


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
