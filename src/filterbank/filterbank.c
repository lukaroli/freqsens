#include "filterbank.h"

#include "../demodulator/demodulator.h"

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct freqsens_filterbank {
    freqsens_demodulator *demodulator;
    size_t channel_count;
    double cutoff_ratio;
    double frequencies_hz[];
};

static bool note_number(const char *note, int *number)
{
    static const char letters[] = "CDEFGABcdefgab";
    static const int semitones[] = {0, 2, 4, 5, 7, 9, 11};
    if (note == NULL || *note == '\0') {
        return false;
    }
    const char *letter = strchr(letters, *note);
    if (letter == NULL) {
        return false;
    }

    const char *octave_start = note + 1;
    int accidental = 0;
    if (*octave_start == '#' || *octave_start == 'b') {
        accidental = *octave_start == '#' ? 1 : -1;
        ++octave_start;
    } else if (strncmp(octave_start, "\xe2\x99\xaf", 3) == 0) {
        accidental = 1;
        octave_start += 3;
    } else if (strncmp(octave_start, "\xe2\x99\xad", 3) == 0) {
        accidental = -1;
        octave_start += 3;
    }

    const char *first_digit = octave_start + (*octave_start == '-');
    if (*first_digit < '0' || *first_digit > '9') {
        return false;
    }

    char *end;
    long octave = strtol(octave_start, &end, 10);
    if (*end != '\0' || octave < INT_MIN / 12 || octave > (INT_MAX - 24) / 12) {
        return false;
    }
    *number = 12 * (int)octave + 12 + semitones[(letter - letters) % 7] + accidental;
    return true;
}

static double pitch_frequency(double note)
{
    return 440.0 * exp2((note - 69.0) / 12.0);
}

freqsens_filterbank *freqsens_filterbank_create(
    const char *start_note,
    const char *end_note,
    double sample_rate_hz,
    size_t steps_per_semitone,
    double cutoff_ratio,
    unsigned int filter_order)
{
    int start;
    int end;
    if (!isfinite(sample_rate_hz) || sample_rate_hz <= 0.0 ||
        !isfinite(cutoff_ratio) || cutoff_ratio < 0.0 ||
        !note_number(start_note, &start) || !note_number(end_note, &end) || end < start) {
        return NULL;
    }

    // Validate the pitch range before sizing or allocating the grid.
    double lowest = pitch_frequency(start);
    double highest = pitch_frequency(end);
    if (!(lowest > 0.0 && highest <= sample_rate_hz / 2.0)) {
        return NULL;
    }

    if (steps_per_semitone == 0) {
        steps_per_semitone = 1;
    }
    if (cutoff_ratio == 0.0) {
        cutoff_ratio = tanh(log(2.0) / (24.0 * (double)steps_per_semitone));
    }
    if (filter_order == 0) {
        filter_order = 2;
    }

    uint64_t semitone_count = (uint64_t)((int64_t)end - start);
    size_t max_channels = (SIZE_MAX - sizeof(freqsens_filterbank)) / sizeof(double);
    if (semitone_count > (max_channels - 1) / steps_per_semitone) {
        return NULL;
    }
    size_t channel_count = (size_t)semitone_count * steps_per_semitone + 1;
    freqsens_filterbank *bank = malloc(sizeof(*bank) + channel_count * sizeof(double));
    if (bank == NULL) {
        return NULL;
    }

    for (size_t channel = 0; channel < channel_count; ++channel) {
        double pitch = (double)start + (double)channel / (double)steps_per_semitone;
        bank->frequencies_hz[channel] = pitch_frequency(pitch);
    }
    bank->demodulator = freqsens_demodulator_create(
        bank->frequencies_hz, channel_count, sample_rate_hz, cutoff_ratio, filter_order);
    if (bank->demodulator == NULL) {
        free(bank);
        return NULL;
    }
    bank->channel_count = channel_count;
    bank->cutoff_ratio = cutoff_ratio;
    return bank;
}

void freqsens_filterbank_destroy(freqsens_filterbank *bank)
{
    if (bank != NULL) {
        freqsens_demodulator_destroy(bank->demodulator);
        free(bank);
    }
}

void freqsens_filterbank_reset(freqsens_filterbank *bank)
{
    freqsens_demodulator_reset(bank->demodulator);
}

size_t freqsens_filterbank_channel_count(const freqsens_filterbank *bank)
{
    return bank->channel_count;
}

double freqsens_filterbank_cutoff_ratio(const freqsens_filterbank *bank)
{
    return bank->cutoff_ratio;
}

const double *freqsens_filterbank_frequencies_hz(const freqsens_filterbank *bank)
{
    return bank->frequencies_hz;
}

const double *freqsens_filterbank_group_delay_seconds(const freqsens_filterbank *bank)
{
    return freqsens_demodulator_group_delay_seconds(bank->demodulator);
}

bool freqsens_filterbank_process(
    freqsens_filterbank *bank,
    const double *samples,
    size_t sample_count,
    double *output,
    size_t output_stride)
{
    return bank != NULL && freqsens_demodulator_process(
        bank->demodulator, samples, sample_count, output, output_stride);
}

bool freqsens_filterbank_accumulate_power(
    freqsens_filterbank *bank,
    const double *samples,
    size_t sample_count,
    double *power)
{
    return bank != NULL && freqsens_demodulator_accumulate_power(
        bank->demodulator, samples, sample_count, power);
}
