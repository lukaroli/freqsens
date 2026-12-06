from unittest import TestCase

import numpy as np
from numpy.testing import assert_allclose, assert_array_equal

from iq_demodulator import IQDemodulator
from tonal_filterbank import TonalFilterBank


class TonalFilterBankTest(TestCase):
    def test_default_grid_includes_every_note_from_a0_to_c8(self) -> None:
        bank = TonalFilterBank("A0", "C8", sample_rate_hz=48_000)
        centers = bank.frequencies_hz

        self.assertEqual(centers.shape, (88,))
        assert_allclose(centers[[0, 48, 87]], [27.5, 440.0, 4186.00904481])
        assert_allclose(centers[1:] / centers[:-1], 2 ** (1 / 12), rtol=1e-12)

    def test_subdivisions_retain_semitone_centers(self) -> None:
        semitones = TonalFilterBank("A0", "C8", sample_rate_hz=48_000).frequencies_hz

        for steps, expected_count in [(2, 175), (3, 262), (4, 349)]:
            with self.subTest(steps=steps):
                bank = TonalFilterBank(
                    "A0", "C8", sample_rate_hz=48_000, steps_per_semitone=steps
                )
                centers = bank.frequencies_hz
                self.assertEqual(centers.shape, (expected_count,))
                assert_array_equal(centers[::steps], semitones)
                spacing_cents = 1200 * np.log2(centers[1:] / centers[:-1])
                assert_allclose(spacing_cents, 100 / steps, rtol=0, atol=1e-10)

    def test_sharps_and_flats_support_enharmonic_endpoints(self) -> None:
        for start, end, frequency in [
            ("A#4", "Bb4", 466.16376152),
            ("B♯3", "C4", 261.62556530),
            ("C♭4", "B3", 246.94165063),
        ]:
            with self.subTest(start=start, end=end):
                bank = TonalFilterBank(start, end, sample_rate_hz=48_000)
                assert_allclose(bank.frequencies_hz, [frequency])

    def test_default_cutoff_aligns_neighboring_half_power_points(self) -> None:
        for steps in (1, 2, 4):
            with self.subTest(steps=steps):
                bank = TonalFilterBank(
                    "A4", "A#4", sample_rate_hz=48_000, steps_per_semitone=steps
                )
                low, high = bank.frequencies_hz[:2]
                crossover = np.array([2 / (1 / low + 1 / high)])
                for channel in (0, 1):
                    response = bank.channel_response(crossover, channel=channel)
                    assert_allclose(np.abs(response) ** 2, 0.5, rtol=1e-8, atol=0)

    def test_custom_cutoff_and_streaming_match_the_underlying_demodulator(self) -> None:
        bank = TonalFilterBank(
            "A4",
            "A#4",
            sample_rate_hz=8000,
            steps_per_semitone=2,
            cutoff_ratio=0.05,
            filter_order=4,
        )
        centers = bank.frequencies_hz
        manual = IQDemodulator(
            centers, sample_rate_hz=8000, cutoff_ratio=0.05, filter_order=4
        )

        self.assertEqual(bank.cutoff_ratio, 0.05)
        assert_array_equal(bank.group_delay_seconds, manual.group_delay_seconds)
        self.assertTrue(np.all(np.diff(bank.group_delay_seconds) < 0))

        # Returned metadata can be used without changing the configured channels.
        bank.frequencies_hz[:] = 0
        bank.group_delay_seconds[:] = 0
        assert_array_equal(bank.frequencies_hz, manual.frequencies_hz)
        assert_array_equal(bank.group_delay_seconds, manual.group_delay_seconds)

        samples = [0.2, -0.5, 0.3, 0.9]
        first = bank.process_sample(samples[0])
        rest = bank.process(samples[1:])
        assert_array_equal(
            np.concatenate([first[None, :], rest]), manual.process(samples)
        )

    def test_invalid_note_ranges_and_settings_raise_value_error(self) -> None:
        for start, end, sample_rate, steps, ratio in [
            ("H4", "C8", 48_000, 1, None),
            ("C8", "A0", 48_000, 1, None),
            ("A0", "C8", 8000, 1, None),
            ("A0", "C8", 0, 1, None),
            ("A0", "C8", 48_000, 0, None),
            ("A0", "C8", 48_000, True, None),
            ("A0", "C8", 48_000, 1, 0),
        ]:
            with (
                self.subTest(
                    start=start, end=end, rate=sample_rate, steps=steps, ratio=ratio
                ),
                self.assertRaises(ValueError),
            ):
                TonalFilterBank(
                    start,
                    end,
                    sample_rate_hz=sample_rate,
                    steps_per_semitone=steps,
                    cutoff_ratio=ratio,
                )
