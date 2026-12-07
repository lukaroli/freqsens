#ifndef FREQSENS_APP_SPECTROGRAM_H
#define FREQSENS_APP_SPECTROGRAM_H

#include <stddef.h>

enum { SPECTROGRAM_ROWS = 181 };

typedef struct spectrogram spectrogram;

spectrogram *spectrogram_create(unsigned int sample_rate, size_t steps_per_semitone,
                                double cutoff_ratio, unsigned int filter_order);
void spectrogram_destroy(spectrogram *model);
void spectrogram_reset(spectrogram *model);
void spectrogram_push(spectrogram *model, const float *samples, size_t count);
size_t spectrogram_channels(const spectrogram *model);
double spectrogram_history_seconds(const spectrogram *model);
double spectrogram_delay_seconds(const spectrogram *model);
const float *spectrogram_row(const spectrogram *model, size_t age);

#endif
