#include "demodulator.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#if defined(FREQSENS_ENABLE_SIMD) && defined(__clang__)
#define FREQSENS_SIMD _Pragma("clang loop vectorize(enable)")
#elif defined(FREQSENS_ENABLE_SIMD) && defined(__GNUC__)
#define FREQSENS_SIMD _Pragma("GCC ivdep")
#else
#define FREQSENS_SIMD
#endif

static const double pi = 3.14159265358979323846;
enum { oscillator_planes = 7, section_planes = 7, normalize_interval = 1024 };

struct biquad {
    double *b0;
    bool first_order;
    double *a1;
    double *a2;
    double *delay_i1;
    double *delay_i2;
    double *delay_q1;
    double *delay_q2;
};

struct freqsens_demodulator {
    size_t channel_count;
    size_t section_count;
    unsigned int until_normalize;
    double *storage;
    double *oscillator_i;
    double *oscillator_q;
    double *rotation_i;
    double *rotation_q;
    double *signal_i;
    double *signal_q;
    double *group_delay;
    struct biquad sections[];
};

static double *take_plane(double **next, size_t channel_count)
{
    double *plane = *next;
    *next += channel_count;
    return plane;
}

static void assign_planes(freqsens_demodulator *bank)
{
    size_t count = bank->channel_count;
    double *next = bank->storage;
    bank->oscillator_i = take_plane(&next, count);
    bank->oscillator_q = take_plane(&next, count);
    bank->rotation_i = take_plane(&next, count);
    bank->rotation_q = take_plane(&next, count);
    bank->signal_i = take_plane(&next, count);
    bank->signal_q = take_plane(&next, count);
    bank->group_delay = take_plane(&next, count);

    for (size_t section = 0; section < bank->section_count; ++section) {
        struct biquad *filter = &bank->sections[section];
        filter->b0 = take_plane(&next, count);
        filter->a1 = take_plane(&next, count);
        filter->a2 = take_plane(&next, count);
        filter->delay_i1 = take_plane(&next, count);
        filter->delay_i2 = take_plane(&next, count);
        filter->delay_q1 = take_plane(&next, count);
        filter->delay_q2 = take_plane(&next, count);
    }
}

/* Bilinear transform of a real pole or a conjugate pole pair. */
static bool design_sections(
    freqsens_demodulator *bank, unsigned int order, double sample_rate_hz)
{
    bool odd_order = order % 2 != 0;
    double delay_factor = 0.0;
    for (size_t section = 0; section < bank->section_count; ++section) {
        struct biquad *filter = &bank->sections[section];
        bool first_order = odd_order && section == 0;
        filter->first_order = first_order;
        double angle = pi * (2.0 * (double)section + !odd_order) / (2.0 * order);
        double damping_factor = first_order ? 1.0 : 2.0 * cos(angle);
        delay_factor += damping_factor;

        for (size_t channel = 0; channel < bank->channel_count; ++channel) {
            double warped = bank->signal_i[channel];
            if (first_order) {
                double scale = 1.0 / (1.0 + warped);
                filter->b0[channel] = warped * scale;
                filter->a1[channel] = (warped - 1.0) * scale;
                if (fabs(filter->a1[channel]) >= 1.0) {
                    return false;
                }
            } else {
                double squared = warped * warped;
                double damping = damping_factor * warped;
                double scale = 1.0 / (1.0 + damping + squared);
                double a1 = 2.0 * (squared - 1.0) * scale;
                double a2 = (1.0 - damping + squared) * scale;
                if (fabs(a2) >= 1.0 || 1.0 + a1 + a2 <= 0.0 || 1.0 - a1 + a2 <= 0.0) {
                    return false;
                }

                filter->b0[channel] = squared * scale;
                filter->a1[channel] = a1;
                filter->a2[channel] = a2;
            }
        }
    }

    for (size_t channel = 0; channel < bank->channel_count; ++channel) {
        bank->group_delay[channel] = delay_factor / (2.0 * bank->signal_i[channel]) / sample_rate_hz;
        if (!isfinite(bank->group_delay[channel])) {
            return false;
        }
    }
    return true;
}

freqsens_demodulator *freqsens_demodulator_create(
    const double *frequencies_hz,
    size_t channel_count,
    double sample_rate_hz,
    double cutoff_ratio,
    unsigned int filter_order)
{
    if (frequencies_hz == NULL || channel_count == 0 || filter_order == 0 ||
        !isfinite(sample_rate_hz) || sample_rate_hz <= 0.0 ||
        !isfinite(cutoff_ratio) || cutoff_ratio <= 0.0) {
        return NULL;
    }

    size_t section_count = filter_order / 2 + filter_order % 2;
    if (section_count > (SIZE_MAX - sizeof(freqsens_demodulator)) / sizeof(struct biquad) ||
        section_count > (SIZE_MAX - oscillator_planes) / section_planes) {
        return NULL;
    }
    size_t planes = oscillator_planes + section_count * section_planes;
    if (channel_count > SIZE_MAX / sizeof(double) / planes) {
        return NULL;
    }

    freqsens_demodulator *bank = malloc(sizeof(*bank) + section_count * sizeof(struct biquad));
    if (bank == NULL) {
        return NULL;
    }
    bank->storage = calloc(planes * channel_count, sizeof(double));
    if (bank->storage == NULL) {
        free(bank);
        return NULL;
    }
    bank->channel_count = channel_count;
    bank->section_count = section_count;
    assign_planes(bank);

    for (size_t channel = 0; channel < channel_count; ++channel) {
        double frequency = frequencies_hz[channel];
        if (!(frequency > 0.0 && frequency <= sample_rate_hz / 2.0)) {
            freqsens_demodulator_destroy(bank);
            return NULL;
        }
        double normalized = frequency / sample_rate_hz;
        double cutoff = cutoff_ratio * normalized;
        if (!(cutoff > 0.0 && cutoff < 0.5)) {
            freqsens_demodulator_destroy(bank);
            return NULL;
        }

        double angle = 2.0 * pi * normalized;
        bank->rotation_i[channel] = cos(angle);
        bank->rotation_q[channel] = normalized == 0.5 ? 0.0 : -sin(angle);
        bank->signal_i[channel] = tan(pi * cutoff);
    }
    if (!design_sections(bank, filter_order, sample_rate_hz)) {
        freqsens_demodulator_destroy(bank);
        return NULL;
    }

    freqsens_demodulator_reset(bank);
    return bank;
}

void freqsens_demodulator_destroy(freqsens_demodulator *bank)
{
    if (bank != NULL) {
        free(bank->storage);
        free(bank);
    }
}

void freqsens_demodulator_reset(freqsens_demodulator *bank)
{
    size_t count = bank->channel_count;
    bank->until_normalize = normalize_interval;
    for (size_t channel = 0; channel < count; ++channel) {
        bank->oscillator_i[channel] = 1.0;
        bank->oscillator_q[channel] = 0.0;
    }
    for (size_t section = 0; section < bank->section_count; ++section) {
        const struct biquad *filter = &bank->sections[section];
        memset(filter->delay_i1, 0, 4 * count * sizeof(double));
    }
}

const double *freqsens_demodulator_group_delay_seconds(const freqsens_demodulator *bank)
{
    return bank->group_delay;
}

static void mix_sample(freqsens_demodulator *bank, double sample)
{
    double *restrict i = bank->oscillator_i;
    double *restrict q = bank->oscillator_q;
    double *restrict signal_i = bank->signal_i;
    double *restrict signal_q = bank->signal_q;
    const double *restrict rotation_i = bank->rotation_i;
    const double *restrict rotation_q = bank->rotation_q;
    size_t count = bank->channel_count;

    FREQSENS_SIMD
    for (size_t channel = 0; channel < count; ++channel) {
        double x = i[channel];
        double y = q[channel];
        double u = rotation_i[channel];
        double v = rotation_q[channel];
        signal_i[channel] = sample * x;
        signal_q[channel] = sample * y;
        i[channel] = x * u - y * v;
        q[channel] = x * v + y * u;
    }

    if (--bank->until_normalize == 0) {
        // One inverse-square-root Newton step corrects roundoff near unit length.
        FREQSENS_SIMD
        for (size_t channel = 0; channel < count; ++channel) {
            double x = i[channel];
            double y = q[channel];
            double scale = 1.5 - 0.5 * (x * x + y * y);
            i[channel] = x * scale;
            q[channel] = y * scale;
        }
        bank->until_normalize = normalize_interval;
    }
}

static void filter_section(
    const struct biquad *filter,
    double *restrict signal_i,
    double *restrict signal_q,
    size_t count)
{
    const double *restrict b0 = filter->b0;
    const double *restrict a1 = filter->a1;
    const double *restrict a2 = filter->a2;
    double *restrict i1 = filter->delay_i1;
    double *restrict i2 = filter->delay_i2;
    double *restrict q1 = filter->delay_q1;
    double *restrict q2 = filter->delay_q2;

    // The bilinear Butterworth numerators are b0 * [1, 1] or b0 * [1, 2, 1].
    if (filter->first_order) {
        FREQSENS_SIMD
        for (size_t channel = 0; channel < count; ++channel) {
            double x = b0[channel] * signal_i[channel];
            double y = b0[channel] * signal_q[channel];
            double i = x + i1[channel];
            double q = y + q1[channel];
            i1[channel] = x - a1[channel] * i;
            q1[channel] = y - a1[channel] * q;
            signal_i[channel] = i;
            signal_q[channel] = q;
        }
        return;
    }

    FREQSENS_SIMD
    for (size_t channel = 0; channel < count; ++channel) {
        double x = b0[channel] * signal_i[channel];
        double y = b0[channel] * signal_q[channel];
        double i = x + i1[channel];
        double q = y + q1[channel];
        i1[channel] = 2.0 * x - a1[channel] * i + i2[channel];
        q1[channel] = 2.0 * y - a1[channel] * q + q2[channel];
        i2[channel] = x - a2[channel] * i;
        q2[channel] = y - a2[channel] * q;
        signal_i[channel] = i;
        signal_q[channel] = q;
    }
}

static void filter_sample(freqsens_demodulator *bank, double sample)
{
    mix_sample(bank, sample);
    for (size_t section = 0; section < bank->section_count; ++section) {
        filter_section(&bank->sections[section], bank->signal_i, bank->signal_q, bank->channel_count);
    }
}

bool freqsens_demodulator_process(
    freqsens_demodulator *bank,
    const double *samples,
    size_t sample_count,
    double *output,
    size_t output_stride)
{
    if (bank == NULL) {
        return false;
    }
    if (sample_count == 0) {
        return true;
    }
    size_t count = bank->channel_count;
    if (samples == NULL || output == NULL || output_stride < count ||
        sample_count - 1 > (SIZE_MAX / sizeof(double) - count) / output_stride) {
        return false;
    }

    for (size_t sample = 0; sample < sample_count; ++sample) {
        filter_sample(bank, samples[sample]);
        double *restrict row = output + sample * output_stride;
        FREQSENS_SIMD
        for (size_t channel = 0; channel < count; ++channel) {
            double x = bank->signal_i[channel];
            double y = bank->signal_q[channel];
            row[channel] = sqrt(x * x + y * y);
        }
    }
    return true;
}

bool freqsens_demodulator_accumulate_power(
    freqsens_demodulator *bank,
    const double *samples,
    size_t sample_count,
    double *restrict power)
{
    if (bank == NULL || (sample_count != 0 && (samples == NULL || power == NULL))) {
        return false;
    }
    for (size_t sample = 0; sample < sample_count; ++sample) {
        filter_sample(bank, samples[sample]);
        FREQSENS_SIMD
        for (size_t channel = 0; channel < bank->channel_count; ++channel) {
            double x = bank->signal_i[channel];
            double y = bank->signal_q[channel];
            power[channel] += x * x + y * y;
        }
    }
    return true;
}
