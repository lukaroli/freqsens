#ifndef FREQSENS_APP_VIEW_H
#define FREQSENS_APP_VIEW_H

#include "spectrogram.h"

#include <stdbool.h>

typedef struct waterfall_view waterfall_view;

typedef enum { WATERFALL_INFERNO, WATERFALL_MAGMA, WATERFALL_VIRIDIS } waterfall_palette;

typedef enum {
    WATERFALL_NONE,
    WATERFALL_ORBIT,
    WATERFALL_OPTIONS,
    WATERFALL_DENSITY,
    WATERFALL_RATIO,
    WATERFALL_AUTO_RATIO,
    WATERFALL_ORDER,
    WATERFALL_PALETTE,
    WATERFALL_COLOR_MIN,
    WATERFALL_COLOR_MAX,
} waterfall_control;

enum { WATERFALL_DEFAULT_COLOR_MIN_DB = -72, WATERFALL_MAX_COLOR_DB = 0 };

typedef struct {
    float yaw;
    float tilt;
    float zoom;
    size_t steps_per_semitone;
    double cutoff_ratio;
    unsigned int filter_order;
    waterfall_palette palette;
    int color_min_db;
    int color_max_db;
    bool options_open;
    bool ratio_dragging;
    double ratio_preview;
    waterfall_control color_dragging;
    int pointer_x;
    int pointer_y;
} waterfall_state;

typedef struct {
    waterfall_control control;
    double value;
} waterfall_action;

waterfall_view *waterfall_create(size_t channels, const char *font_path);
void waterfall_destroy(waterfall_view *view);
waterfall_action waterfall_hit_test(const waterfall_state *state, int width, int height, int x,
                                    int y);
double waterfall_ratio_at(int x);
void waterfall_drag_color_range(waterfall_state *state, int x);
void waterfall_draw(waterfall_view *view, const spectrogram *model, const waterfall_state *state,
                    int width, int height, int pixel_width, int pixel_height);

#endif
