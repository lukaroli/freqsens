from math import cos, isfinite, pi, tau

import numpy as np
from numpy.typing import ArrayLike, NDArray

_NORMALIZE_INTERVAL = 1024


class IQDemodulator:
    """Track selected frequencies in a stream of real-valued samples.

    Each channel has a -3 dB low-pass cutoff of its frequency times cutoff_ratio.
    The output is the raw magnitude of the filtered I/Q signal, with one
    channel per target frequency in the order provided.
    """

    def __init__(
        self,
        frequencies: ArrayLike,
        *,
        sample_rate_hz: float,
        cutoff_ratio: float,
        filter_order: int = 2,
    ) -> None:
        if not isfinite(sample_rate_hz) or sample_rate_hz <= 0:
            raise ValueError("sample_rate_hz must be finite and positive")

        if not isfinite(cutoff_ratio) or cutoff_ratio <= 0:
            raise ValueError("cutoff_ratio must be finite and positive")

        if (
            isinstance(filter_order, bool)
            or not isinstance(filter_order, int)
            or filter_order <= 0
        ):
            raise ValueError("filter_order must be a positive integer")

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

        # Prewarp the cutoffs and bilinear-transform each analog pole section.
        warped_cutoff = np.tan(pi * normalized_cutoffs)
        cutoff_squared = warped_cutoff**2

        sections = []
        pole_pairs, real_pole = divmod(filter_order, 2)
        delay_factor = float(real_pole)
        if real_pole:
            # Odd orders have a real pole in addition to the conjugate pairs.
            scale = 1 / (1 + warped_cutoff)
            b0 = warped_cutoff * scale
            a1 = (warped_cutoff - 1) * scale
            if np.any(np.abs(a1) >= 1):
                raise ValueError("cutoff produces an unstable first-order section")
            zero = np.zeros_like(warped_cutoff)
            sections.append((b0, b0, zero, a1, zero))

        # Run the most heavily damped pairs first to limit internal peaks.
        for pair in range(pole_pairs):
            angle = pi * (2 * pair + 1 + real_pole) / (2 * filter_order)
            damping_factor = 2 * cos(angle)
            damping = damping_factor * warped_cutoff
            scale = 1 / (1 + damping + cutoff_squared)
            b0 = cutoff_squared * scale
            a1 = 2 * (cutoff_squared - 1) * scale
            a2 = (1 - damping + cutoff_squared) * scale
            # Reject poles rounded onto or outside the unit circle in float64.
            if np.any((np.abs(a2) >= 1) | (1 + a1 + a2 <= 0) | (1 - a1 + a2 <= 0)):
                raise ValueError("cutoff produces an unstable second-order section")
            sections.append((b0, 2 * b0, b0, a1, a2))
            delay_factor += damping_factor

        self._sections = sections
        self._sample_rate_hz = sample_rate_hz
        self._frequencies_hz = targets.copy()
        # Center-frequency group delays add across the cascade.
        self._group_delay_seconds = delay_factor / (2 * warped_cutoff) / sample_rate_hz
        self._rotation = np.exp(-1j * tau * normalized_frequencies)
        self._rotation[normalized_frequencies == 0.5] = -1
        self._oscillator = np.ones(targets.size, dtype=np.complex128)
        self._until_normalize = _NORMALIZE_INTERVAL
        self._delay_1 = np.zeros((len(sections), targets.size), dtype=np.complex128)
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
        response = np.ones_like(delay)
        for b0, b1, b2, a1, a2 in self._sections:
            numerator = b0[channel] + delay * (b1[channel] + delay * b2[channel])
            denominator = 1 + delay * (a1[channel] + delay * a2[channel])
            response *= numerator / denominator
        return response

    def process_sample(self, sample: float) -> NDArray[np.float64]:
        """Advance by one sample and return a magnitude for each target."""
        if not isfinite(sample):
            raise ValueError("sample must be finite")

        filtered = sample * self._oscillator
        self._oscillator *= self._rotation
        self._until_normalize -= 1
        if self._until_normalize == 0:
            self._oscillator /= np.abs(self._oscillator)
            self._until_normalize = _NORMALIZE_INTERVAL

        # Transposed direct form II with the same real coefficients for I and Q.
        for section, (b0, b1, b2, a1, a2) in enumerate(self._sections):
            output = b0 * filtered + self._delay_1[section]
            self._delay_1[section] = (
                b1 * filtered - a1 * output + self._delay_2[section]
            )
            self._delay_2[section] = b2 * filtered - a2 * output
            filtered = output
        return np.abs(filtered)

    def process(self, samples: ArrayLike) -> NDArray[np.float64]:
        """Return a (samples, frequencies) array, continuing the stream."""
        values = np.asarray(samples)
        if values.ndim != 1 or np.iscomplexobj(values):
            raise ValueError("samples must be a 1-D array of real values")
        values = values.astype(np.float64, copy=False)
        if not np.all(np.isfinite(values)):
            raise ValueError("samples must be finite")

        magnitudes = np.empty((values.size, self._oscillator.size), dtype=np.float64)
        for index, sample in enumerate(values):
            magnitudes[index] = self.process_sample(float(sample))
        return magnitudes
