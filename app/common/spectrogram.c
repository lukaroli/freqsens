#include "spectrogram.h"

#include "filterbank/filterbank.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { block_samples = 256 };

struct spectrogram {
    freqsens_filterbank *bank;
    size_t channels;
    size_t hop;
    size_t hop_samples;
    size_t history_next;
    size_t raw_next;
    size_t raw_rows;
    double *magnitudes;
    double *power;
    double *offsets;
    double *raw;
    float *history_db;
};

static void clear_history(spectrogram *model)
{
    for (size_t i = 0; i < SPECTROGRAM_ROWS * model->channels; ++i) {
        model->history_db[i] = SPECTROGRAM_MIN_DB;
    }
}

spectrogram *spectrogram_create(unsigned int sample_rate, size_t steps_per_semitone,
                                double cutoff_ratio, unsigned int filter_order)
{
    spectrogram *model = calloc(1, sizeof(*model));
    if (model == NULL) {
        return NULL;
    }
    model->bank = freqsens_filterbank_create("A0", "C8", sample_rate, steps_per_semitone,
                                             cutoff_ratio, filter_order);
    if (model->bank == NULL) {
        spectrogram_destroy(model);
        return NULL;
    }

    model->channels = freqsens_filterbank_channel_count(model->bank);
    model->hop = sample_rate / 75;
    const double *delays = freqsens_filterbank_group_delay_seconds(model->bank);
    double max_delay = delays[0];
    size_t channels = model->channels;
    model->raw_rows = (size_t)ceil(max_delay * sample_rate / (double)model->hop) + 2;
    model->history_db = malloc(SPECTROGRAM_ROWS * channels * sizeof(*model->history_db));
    model->raw = calloc(model->raw_rows * channels, sizeof(*model->raw));
    model->power = calloc(channels, sizeof(*model->power));
    model->offsets = malloc(channels * sizeof(*model->offsets));
    model->magnitudes = malloc(block_samples * channels * sizeof(*model->magnitudes));
    if (model->history_db == NULL || model->raw == NULL || model->power == NULL ||
        model->offsets == NULL || model->magnitudes == NULL) {
        spectrogram_destroy(model);
        return NULL;
    }
    for (size_t channel = 0; channel < channels; ++channel) {
        model->offsets[channel] = (max_delay - delays[channel]) * sample_rate / (double)model->hop;
    }
    clear_history(model);
    return model;
}

void spectrogram_destroy(spectrogram *model)
{
    if (model != NULL) {
        freqsens_filterbank_destroy(model->bank);
        free(model->magnitudes);
        free(model->offsets);
        free(model->power);
        free(model->raw);
        free(model->history_db);
        free(model);
    }
}

void spectrogram_reset(spectrogram *model)
{
    freqsens_filterbank_reset(model->bank);
    model->hop_samples = 0;
    model->history_next = 0;
    model->raw_next = 0;
    clear_history(model);
    memset(model->raw, 0, model->raw_rows * model->channels * sizeof(*model->raw));
    memset(model->power, 0, model->channels * sizeof(*model->power));
}

static void finish_hop(spectrogram *model)
{
    size_t channels = model->channels;
    size_t latest = model->raw_next;
    double *raw = model->raw + latest * channels;
    float *history = model->history_db + model->history_next * channels;
    const double amplitude_floor = pow(10.0, SPECTROGRAM_MIN_DB / 20.0);

    for (size_t channel = 0; channel < channels; ++channel) {
        raw[channel] = sqrt(model->power[channel] / (double)model->hop);
        model->power[channel] = 0.0;
    }
    // Give each faster channel the additional delay needed to match the slowest.
    for (size_t channel = 0; channel < channels; ++channel) {
        double offset = model->offsets[channel];
        size_t whole = (size_t)offset;
        size_t newer = (latest + model->raw_rows - whole) % model->raw_rows;
        size_t older = (newer + model->raw_rows - 1) % model->raw_rows;
        double a = model->raw[newer * channels + channel];
        double b = model->raw[older * channels + channel];
        double magnitude = a + (offset - (double)whole) * (b - a);
        history[channel] = (float)(20.0 * log10(fmax(2.0 * magnitude, amplitude_floor)));
    }
    model->raw_next = (latest + 1) % model->raw_rows;
    model->history_next = (model->history_next + 1) % SPECTROGRAM_ROWS;
    model->hop_samples = 0;
}

void spectrogram_push(spectrogram *model, const float *samples, size_t count)
{
    double block[block_samples];
    while (count != 0) {
        size_t length = model->hop - model->hop_samples;
        if (length > count) {
            length = count;
        }
        if (length > block_samples) {
            length = block_samples;
        }
        for (size_t sample = 0; sample < length; ++sample) {
            block[sample] = isfinite(samples[sample]) ? samples[sample] : 0.0;
        }
        freqsens_filterbank_process(model->bank, block, length, model->magnitudes, model->channels);
        for (size_t sample = 0; sample < length; ++sample) {
            const double *row = model->magnitudes + sample * model->channels;
            for (size_t channel = 0; channel < model->channels; ++channel) {
                model->power[channel] += row[channel] * row[channel];
            }
        }

        model->hop_samples += length;
        if (model->hop_samples == model->hop) {
            finish_hop(model);
        }
        samples += length;
        count -= length;
    }
}

size_t spectrogram_channels(const spectrogram *model) { return model->channels; }

double spectrogram_cutoff_ratio(const spectrogram *model)
{
    return freqsens_filterbank_cutoff_ratio(model->bank);
}

const float *spectrogram_row_db(const spectrogram *model, size_t age)
{
    size_t index = (model->history_next + SPECTROGRAM_ROWS - 1 - age) % SPECTROGRAM_ROWS;
    return model->history_db + index * model->channels;
}
