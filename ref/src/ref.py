from math import tau

import numpy as np

from iq_demodulator import IQDemodulator


def main() -> None:
    """Demonstrate frequency tracking on a unit-amplitude tone."""
    sample_rate_hz = 8000
    frequencies = [1000, 2000]
    time = np.arange(sample_rate_hz) / sample_rate_hz
    samples = np.cos(tau * frequencies[0] * time)

    demodulator = IQDemodulator(
        frequencies, sample_rate_hz=sample_rate_hz, cutoff_ratio=0.05
    )
    magnitudes = demodulator.process(samples)
    for frequency, magnitude in zip(frequencies, magnitudes[-1], strict=True):
        print(f"{frequency} Hz: {magnitude:.4f}")


if __name__ == "__main__":
    main()
