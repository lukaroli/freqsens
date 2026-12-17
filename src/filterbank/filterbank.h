#ifndef FREQSENS_FILTERBANK_H
#define FREQSENS_FILTERBANK_H

#include <stdbool.h>
#include <stddef.h>

typedef struct freqsens_filterbank freqsens_filterbank;

/*
 * Create an equal-tempered bank with A4 = 440 Hz and inclusive note endpoints.
 * Notes use scientific pitch notation, for example A0, F#3 or Bb3. UTF-8 sharps
 * and flats are also accepted. Centers must be positive and at or below Nyquist.
 * Zero selects the default for steps_per_semitone (1), cutoff_ratio (derived
 * from the spacing so neighboring channels meet at -3 dB), and filter_order (2).
 * An explicit cutoff_ratio sets each channel's cutoff relative to its center.
 * Returns NULL for invalid settings, unrepresentable filters, or allocation failure.
 */
freqsens_filterbank *freqsens_filterbank_create(
    const char *start_note,
    const char *end_note,
    double sample_rate_hz,
    size_t steps_per_semitone,
    double cutoff_ratio,
    unsigned int filter_order);

/* Destroy a bank. Passing NULL is safe. */
void freqsens_filterbank_destroy(freqsens_filterbank *bank);

/* Restore zero filter state and zero oscillator phase. */
void freqsens_filterbank_reset(freqsens_filterbank *bank);

size_t freqsens_filterbank_channel_count(const freqsens_filterbank *bank);
double freqsens_filterbank_cutoff_ratio(const freqsens_filterbank *bank);

/* Return one value per channel in ascending pitch order.
 * The arrays belong to the bank and are valid until it is destroyed.
 */
const double *freqsens_filterbank_frequencies_hz(const freqsens_filterbank *bank);
const double *freqsens_filterbank_group_delay_seconds(const freqsens_filterbank *bank);

/*
 * Process finite real audio samples and write raw I/Q magnitudes.
 * output[sample * output_stride + channel] uses a stride in doubles of at
 * least channel_count. Input and output must not overlap. For sample_count
 * zero the call is a no-op and the buffers may be NULL.
 * Returns false for missing required pointers or invalid dimensions without
 * advancing state. Calls on one bank must be serialized. Independent banks
 * can process the same input concurrently and write to disjoint columns.
 */
bool freqsens_filterbank_process(
    freqsens_filterbank *bank,
    const double *samples,
    size_t sample_count,
    double *output,
    size_t output_stride);

/*
 * Advance the same stream and add the sum of I² + Q² to each channel's
 * accumulator. Provide channel_count doubles, initially zero for a new
 * window. The same input and non-overlap rules apply as for process.
 */
bool freqsens_filterbank_accumulate_power(
    freqsens_filterbank *bank,
    const double *samples,
    size_t sample_count,
    double *power);

#endif
