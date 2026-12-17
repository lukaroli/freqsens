#ifndef FREQSENS_DEMODULATOR_H
#define FREQSENS_DEMODULATOR_H

#include <stdbool.h>
#include <stddef.h>

typedef struct freqsens_demodulator freqsens_demodulator;

/*
 * Create a bank of Butterworth-filtered I/Q channels in the supplied order.
 * Centers must be positive and at or below Nyquist. Each -3 dB cutoff is
 * center * cutoff_ratio and must be above zero and below Nyquist.
 * Returns NULL for invalid settings, unrepresentable coefficients, or an
 * allocation failure. The bank does not retain frequencies_hz.
 */
freqsens_demodulator *freqsens_demodulator_create(
    const double *frequencies_hz,
    size_t channel_count,
    double sample_rate_hz,
    double cutoff_ratio,
    unsigned int filter_order);

/* Destroy a bank. Passing NULL is safe. */
void freqsens_demodulator_destroy(freqsens_demodulator *bank);

/* Restore zero filter state and zero oscillator phase. */
void freqsens_demodulator_reset(freqsens_demodulator *bank);

/* Return one center-frequency group delay per channel, in seconds.
 * The array belongs to the bank and is valid until it is destroyed.
 */
const double *freqsens_demodulator_group_delay_seconds(
    const freqsens_demodulator *bank);

/*
 * Process finite real audio samples and write raw I/Q magnitudes.
 * output[sample * output_stride + channel] uses a stride in doubles of at
 * least channel_count. Input and output must not overlap. For sample_count
 * zero the call is a no-op and the buffers may be NULL.
 * Returns false for missing required pointers or invalid dimensions without
 * advancing state.
 * Calls on one bank must be serialized. Independent banks may process the
 * same input concurrently and write to disjoint output columns.
 * Compile with -O3 -DFREQSENS_ENABLE_SIMD -fno-math-errno and the target's
 * SIMD flags to request channel vectorization with Clang or GCC. Link with libm.
 */
bool freqsens_demodulator_process(
    freqsens_demodulator *bank,
    const double *samples,
    size_t sample_count,
    double *output,
    size_t output_stride);

/*
 * Advance the same stream and add the sum of I² + Q² to each channel's
 * accumulator. Provide channel_count doubles, initially zero for a new
 * window. The same input and non-overlap rules apply as for process.
 */
bool freqsens_demodulator_accumulate_power(
    freqsens_demodulator *bank,
    const double *samples,
    size_t sample_count,
    double *power);

#endif
