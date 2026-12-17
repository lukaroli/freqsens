from math import pi, tau
from unittest import TestCase

import numpy as np
from numpy.testing import assert_allclose, assert_array_equal
from numpy.typing import ArrayLike

from iq_demodulator import IQDemodulator


class IQDemodulatorTest(TestCase):
    def test_tracks_a_centered_tone_and_rejects_off_channel_energy(self) -> None:
        sample_rate = 8000
        bank = IQDemodulator(
            [1600, 1000, 2200], sample_rate_hz=sample_rate, cutoff_ratio=0.02
        )
        time = np.arange(4000) / sample_rate
        output = bank.process(np.cos(tau * 1000 * time + 0.7))

        self.assertEqual(output.shape, (4000, 3))
        settled = output[-1000:]
        assert_allclose(settled[:, 1], 0.5, rtol=0, atol=1e-4)
        self.assertLess(float(np.max(settled[:, [0, 2]])), 0.01)

    def test_channels_match_the_proportional_butterworth_response(self) -> None:
        sample_rate = 48_000
        centers = [400, 4000]

        for order in (1, 2, 3, 4, 8):
            bank = IQDemodulator(
                centers,
                sample_rate_hz=sample_rate,
                cutoff_ratio=0.05,
                filter_order=order,
            )
            for channel, center in enumerate(centers):
                with self.subTest(center=center, order=order):
                    cutoff = 0.05 * center
                    offsets = np.array([0, -cutoff, cutoff, 5 * cutoff, -2 * center])
                    actual = bank.channel_response(center + offsets, channel=channel)
                    warped = np.tan(pi * offsets / sample_rate)
                    warped_cutoff = np.tan(pi * cutoff / sample_rate)
                    expected = 1 / np.sqrt(1 + (warped / warped_cutoff) ** (2 * order))
                    assert_allclose(np.abs(actual), expected, rtol=1e-8, atol=0)

    def test_center_frequency_group_delay_matches_the_phase_slope(self) -> None:
        centers = [4000, 400]
        for order in (1, 2, 5):
            bank = IQDemodulator(
                centers, sample_rate_hz=48_000, cutoff_ratio=0.05, filter_order=order
            )
            for channel, center in enumerate(centers):
                with self.subTest(center=center, order=order):
                    offset = 0.002
                    response = bank.channel_response(
                        np.array([center - offset, center + offset]), channel=channel
                    )
                    phase_change = np.angle(response[1] / response[0])
                    expected_delay = -phase_change / (4 * pi * offset)
                    assert_allclose(
                        bank.group_delay_seconds[channel], expected_delay, rtol=1e-7
                    )

    def test_cascaded_stream_matches_its_steady_state_response(self) -> None:
        sample_rate = 8000
        center = 1000
        tone = 1070
        time = np.arange(4000) / sample_rate
        samples = np.cos(tau * tone * time)
        bank = IQDemodulator(
            [center], sample_rate_hz=sample_rate, cutoff_ratio=0.05, filter_order=5
        )

        positive, negative = bank.channel_response(
            np.array([tone, -tone], dtype=float), channel=0
        )
        baseband = (
            positive * np.exp(1j * tau * (tone - center) * time)
            + negative * np.exp(-1j * tau * (tone + center) * time)
        ) / 2
        output = np.concatenate(
            [bank.process(samples[:731]), bank.process(samples[731:])]
        )
        assert_allclose(output[-1000:, 0], np.abs(baseband[-1000:]), atol=1e-10)

    def test_chunked_and_sample_processing_match_a_single_batch(self) -> None:
        samples = np.random.default_rng(42).standard_normal(2305)
        whole = IQDemodulator([1000, 400], sample_rate_hz=8000, cutoff_ratio=0.05)
        stream = IQDemodulator([1000, 400], sample_rate_hz=8000, cutoff_ratio=0.05)

        first = stream.process_sample(float(samples[0]))
        middle = stream.process(samples[1:93])
        empty = stream.process([])
        last = stream.process(samples[93:])

        self.assertEqual(first.shape, (2,))
        self.assertEqual(empty.shape, (0, 2))
        assert_array_equal(
            np.concatenate([first[None, :], middle, empty, last]),
            whole.process(samples),
        )

    def test_invalid_configuration_raises_value_error(self) -> None:
        cases: list[tuple[ArrayLike, float, float]] = [
            ([], 8000, 0.05),
            ([[440]], 8000, 0.05),
            ([440 + 1j], 8000, 0.05),
            ([0], 8000, 0.05),
            ([4001], 8000, 0.05),
            ([float("nan")], 8000, 0.05),
            ([440], float("inf"), 0.05),
            ([440], 8000, 0),
            ([4000], 8000, 1),
            ([440], 8000, 1e-12),
        ]
        for frequencies, sample_rate, cutoff_ratio in cases:
            with (
                self.subTest(
                    frequencies=frequencies, rate=sample_rate, ratio=cutoff_ratio
                ),
                self.assertRaises(ValueError),
            ):
                IQDemodulator(
                    frequencies, sample_rate_hz=sample_rate, cutoff_ratio=cutoff_ratio
                )

    def test_invalid_filter_order_raises_value_error(self) -> None:
        for order in (0, -1, True):
            with self.subTest(order=order), self.assertRaises(ValueError):
                IQDemodulator(
                    [440], sample_rate_hz=8000, cutoff_ratio=0.05, filter_order=order
                )

    def test_invalid_samples_leave_the_stream_state_intact(self) -> None:
        bank = IQDemodulator([440], sample_rate_hz=8000, cutoff_ratio=0.05)
        reference = IQDemodulator([440], sample_rate_hz=8000, cutoff_ratio=0.05)
        warmup = [0.2, 0.4, 0.1]
        bank.process(warmup)
        reference.process(warmup)

        invalid_batches: list[ArrayLike] = [[1.0, float("nan")], [[1.0]], [1j]]
        for samples in invalid_batches:
            with self.subTest(samples=samples), self.assertRaises(ValueError):
                bank.process(samples)
        with self.assertRaises(ValueError):
            bank.process_sample(float("inf"))

        remaining = [0.5, 0.4, 0.3]
        assert_array_equal(bank.process(remaining), reference.process(remaining))
