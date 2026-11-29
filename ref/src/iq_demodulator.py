from math import hypot, isfinite, pi, sin, tau

import numpy as np
from numpy.typing import ArrayLike, NDArray


class IQDemodulator:
    """Track selected frequencies in a stream of real-valued samples.

    The output is the raw magnitude of the filtered I/Q signal, with one
    channel per target frequency in the order provided.
    """

    def __init__(
        self, frequencies: ArrayLike, *, sample_rate_hz: float, lowpass_hz: float
    ) -> None:
        if not isfinite(sample_rate_hz) or sample_rate_hz <= 0:
            raise ValueError("sample_rate_hz must be finite and positive")

        normalized_cutoff = lowpass_hz / sample_rate_hz
        if not 0 < normalized_cutoff < 0.5:
            raise ValueError("lowpass_hz must be between zero and Nyquist")

        targets = np.asarray(frequencies)
        if targets.ndim != 1 or targets.size == 0 or np.iscomplexobj(targets):
            raise ValueError("frequencies must be a nonempty 1-D array of real values")
        targets = targets.astype(np.float64, copy=False)
        if not np.all((0 <= targets) & (targets <= sample_rate_hz / 2)):
            raise ValueError("frequencies must be between zero and Nyquist, inclusive")

        # Set the digital one-pole filter's -3 dB point to the requested cutoff.
        sine = sin(pi * normalized_cutoff)
        self._alpha = 2 * sine / (hypot(1, sine) + sine)
        self._phase_step = tau * (targets / sample_rate_hz)
        self._phase = np.zeros(targets.size, dtype=np.float64)
        self._baseband = np.zeros(targets.size, dtype=np.complex128)

    def process_sample(self, sample: float) -> NDArray[np.float64]:
        """Advance by one sample and return a magnitude for each target."""
        if not isfinite(sample):
            raise ValueError("sample must be finite")

        mixed = sample * np.exp(-1j * self._phase)
        self._phase = (self._phase + self._phase_step) % tau
        self._baseband += self._alpha * (mixed - self._baseband)
        return np.abs(self._baseband)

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
