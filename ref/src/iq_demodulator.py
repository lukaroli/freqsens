from math import isfinite, pi, sqrt, tau

import numpy as np
from numpy.typing import ArrayLike, NDArray


class IQDemodulator:
    """Track selected frequencies in a stream of real-valued samples.

    Each channel has a -3 dB low-pass cutoff of its frequency times cutoff_ratio.
    The output is the raw magnitude of the filtered I/Q signal, with one
    channel per target frequency in the order provided.
    """

    def __init__(
        self, frequencies: ArrayLike, *, sample_rate_hz: float, cutoff_ratio: float
    ) -> None:
        if not isfinite(sample_rate_hz) or sample_rate_hz <= 0:
            raise ValueError("sample_rate_hz must be finite and positive")

        if not isfinite(cutoff_ratio) or cutoff_ratio <= 0:
            raise ValueError("cutoff_ratio must be finite and positive")

        targets = np.asarray(frequencies)
        if targets.ndim != 1 or targets.size == 0 or np.iscomplexobj(targets):
            raise ValueError("frequencies must be a nonempty 1-D array of real values")
        targets = targets.astype(np.float64, copy=False)
        if not np.all((0 < targets) & (targets <= sample_rate_hz / 2)):
            raise ValueError("frequencies must be positive and at or below Nyquist")

        normalized_frequencies = targets / sample_rate_hz
        normalized_cutoffs = cutoff_ratio * normalized_frequencies
        if not np.all((0 < normalized_cutoffs) & (normalized_cutoffs < 0.5)):
            raise ValueError("each cutoff must be above zero and below Nyquist")

        # Prewarp each cutoff for the bilinear transform of a Butterworth biquad.
        warped_cutoff = np.tan(pi * normalized_cutoffs)
        cutoff_squared = warped_cutoff**2
        damping = sqrt(2) * warped_cutoff
        scale = 1 / (1 + damping + cutoff_squared)
        self._b0 = cutoff_squared * scale
        self._b1 = 2 * self._b0
        self._a1 = 2 * (cutoff_squared - 1) * scale
        self._a2 = (1 - damping + cutoff_squared) * scale

        self._sample_rate_hz = sample_rate_hz
        self._frequencies_hz = targets.copy()
        self._group_delay_seconds = sqrt(2) / (2 * warped_cutoff) / sample_rate_hz
        self._phase_step = tau * normalized_frequencies
        self._phase = np.zeros(targets.size, dtype=np.float64)
        self._delay_1 = np.zeros(targets.size, dtype=np.complex128)
        self._delay_2 = np.zeros_like(self._delay_1)

    @property
    def frequencies_hz(self) -> NDArray[np.float64]:
        """Return the channel centers in output order."""
        return self._frequencies_hz.copy()

    @property
    def group_delay_seconds(self) -> NDArray[np.float64]:
        """Return the group delay at each channel's center frequency."""
        return self._group_delay_seconds.copy()

    def channel_response(
        self, frequencies_hz: NDArray[np.float64], *, channel: int
    ) -> NDArray[np.complex128]:
        """Return the complex gain at signed input frequencies for one channel."""
        offsets_hz = frequencies_hz - self._frequencies_hz[channel]
        delay = np.exp(-2j * pi * offsets_hz / self._sample_rate_hz)
        b0, b1 = self._b0[channel], self._b1[channel]
        a1, a2 = self._a1[channel], self._a2[channel]
        return (b0 + delay * (b1 + delay * b0)) / (1 + delay * (a1 + delay * a2))

    def process_sample(self, sample: float) -> NDArray[np.float64]:
        """Advance by one sample and return a magnitude for each target."""
        if not isfinite(sample):
            raise ValueError("sample must be finite")

        mixed = sample * np.exp(-1j * self._phase)
        self._phase = (self._phase + self._phase_step) % tau

        # Transposed direct form II applies the same real coefficients to I and Q.
        filtered = self._b0 * mixed + self._delay_1
        self._delay_1 = self._b1 * mixed - self._a1 * filtered + self._delay_2
        self._delay_2 = self._b0 * mixed - self._a2 * filtered
        return np.abs(filtered)

    def process(self, samples: ArrayLike) -> NDArray[np.float64]:
        """Return a (samples, frequencies) array, continuing the stream."""
        values = np.asarray(samples)
        if values.ndim != 1 or np.iscomplexobj(values):
            raise ValueError("samples must be a 1-D array of real values")
        values = values.astype(np.float64, copy=False)
        if not np.all(np.isfinite(values)):
            raise ValueError("samples must be finite")

        magnitudes = np.empty((values.size, self._phase.size), dtype=np.float64)
        for index, sample in enumerate(values):
            magnitudes[index] = self.process_sample(float(sample))
        return magnitudes
