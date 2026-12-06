import io
import wave
from math import tau
from unittest import TestCase

import numpy as np
from numpy.testing import assert_allclose

from freqsens import _spectrogram_frames
from tonal_filterbank import TonalFilterBank


class SpectrogramTest(TestCase):
    def test_spectrogram_aligns_envelopes_with_different_group_delays(self) -> None:
        sample_rate = 8000
        hop_size = 40
        event_time = 0.35
        time = np.arange(9600) / sample_rate
        envelope = np.exp(-0.5 * ((time - event_time) / 0.055) ** 2)
        samples = 0.4 * envelope * (np.cos(tau * 220 * time) + np.cos(tau * 440 * time))
        pcm = np.round(samples * 32767).astype("<i2")

        wav = io.BytesIO()
        with wave.open(wav, "wb") as writer:
            writer.setparams((1, 2, sample_rate, len(pcm), "NONE", "not compressed"))
            writer.writeframes(pcm.tobytes())
        wav.seek(0)
        bank = TonalFilterBank(
            "A3", "A4", sample_rate_hz=sample_rate, cutoff_ratio=0.05
        )
        with wave.open(wav, "rb") as reader:
            times, aligned = _spectrogram_frames(reader, bank, hop_size)

        self.assertEqual(aligned.shape, (240, 13))
        assert_allclose(times, time[::hop_size])
        peak_times = times[np.argmax(aligned[:, [0, -1]], axis=0)]
        assert_allclose(
            peak_times, event_time, rtol=0, atol=hop_size / sample_rate + 1e-12
        )
