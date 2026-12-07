#include "view.h"

#include <GLES2/gl2.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    float r, g, b;
} color;
typedef struct {
    float x, y, z;
    color tint;
} vertex;
typedef struct {
    float x, y, w, h;
} rectangle;
typedef struct {
    float yaw_cos, yaw_sin;
    float tilt_cos, tilt_sin;
    float scale_x, scale_y;
    float offset_x, offset_y;
} camera;

enum { overlay_capacity = 32768 };

struct waterfall_view {
    GLuint program;
    GLuint vertices;
    GLuint triangles;
    GLint world;
    GLint yaw;
    GLint tilt;
    GLint scale;
    GLint offset;
    GLsizei triangle_indices;
    size_t channels;
    vertex *surface;
    vertex overlay[overlay_capacity];
    size_t overlay_count;
};

static const char vertex_shader[] =
    "attribute vec3 position; attribute vec3 tint; varying vec3 color;\n"
    "uniform bool world; uniform vec2 yaw, tilt, scale, offset;\n"
    "void main() {\n"
    "  color = tint;\n"
    "  if (world) {\n"
    "    float x = yaw.x * position.x + yaw.y * position.z;\n"
    "    float z = -yaw.y * position.x + yaw.x * position.z;\n"
    "    float y = tilt.x * position.y - tilt.y * z;\n"
    "    float d = 5.2 - (tilt.y * position.y + tilt.x * z);\n"
    "    gl_Position = vec4(scale*vec2(x,y) + offset*d, 1.08*d-1.0, d);\n"
    "  } else gl_Position = vec4(position, 1.0);\n"
    "}\n";

static const char fragment_shader[] = "precision mediump float; varying vec3 color;\n"
                                      "void main() { gl_FragColor = vec4(color, 1.0); }\n";

static const color text_color = {0.91f, 0.95f, 1.0f};
static const color muted = {0.55f, 0.66f, 0.79f};
static const color border = {0.15f, 0.22f, 0.33f};
static const color accent = {0.44f, 0.94f, 0.86f};
static const color warning = {1.0f, 0.68f, 0.46f};
static const color backdrop = {0.027f, 0.046f, 0.082f};
static const color overlay_background = {0.043f, 0.065f, 0.105f};
static const float time_half_width = 1.9f;
static const float pitch_half_depth = 1.2f;

static const char glyph_names[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-./:%";
static const uint8_t glyphs[][7] = {
    {14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 30, 17, 17, 30}, {14, 17, 16, 16, 16, 17, 14},
    {30, 17, 17, 17, 17, 17, 30}, {31, 16, 16, 30, 16, 16, 31}, {31, 16, 16, 30, 16, 16, 16},
    {14, 17, 16, 23, 17, 17, 15}, {17, 17, 17, 31, 17, 17, 17}, {14, 4, 4, 4, 4, 4, 14},
    {7, 2, 2, 2, 18, 18, 12},     {17, 18, 20, 24, 20, 18, 17}, {16, 16, 16, 16, 16, 16, 31},
    {17, 27, 21, 21, 17, 17, 17}, {17, 25, 21, 19, 17, 17, 17}, {14, 17, 17, 17, 17, 17, 14},
    {30, 17, 17, 30, 16, 16, 16}, {14, 17, 17, 17, 21, 18, 13}, {30, 17, 17, 30, 20, 18, 17},
    {15, 16, 16, 14, 1, 1, 30},   {31, 4, 4, 4, 4, 4, 4},       {17, 17, 17, 17, 17, 17, 14},
    {17, 17, 17, 17, 17, 10, 4},  {17, 17, 17, 21, 21, 21, 10}, {17, 17, 10, 4, 10, 17, 17},
    {17, 17, 10, 4, 4, 4, 4},     {31, 1, 2, 4, 8, 16, 31},     {14, 17, 19, 21, 25, 17, 14},
    {4, 12, 4, 4, 4, 4, 14},      {14, 17, 1, 2, 4, 8, 31},     {30, 1, 1, 14, 1, 1, 30},
    {2, 6, 10, 18, 31, 2, 2},     {31, 16, 16, 30, 1, 1, 30},   {14, 16, 16, 30, 17, 17, 14},
    {31, 1, 2, 4, 8, 8, 8},       {14, 17, 17, 14, 17, 17, 14}, {14, 17, 17, 15, 1, 1, 14},
    {0, 0, 0, 31, 0, 0, 0},       {0, 0, 0, 0, 0, 12, 12},      {1, 1, 2, 4, 8, 16, 16},
    {0, 12, 12, 0, 12, 12, 0},    {17, 2, 4, 8, 17, 0, 0},
};

static GLuint compile_shader(GLenum kind, const char *source)
{
    GLuint shader = glCreateShader(kind);
    glShaderSource(shader, 1, &source, NULL);
    glCompileShader(shader);
    GLint success;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (!success) {
        char message[1024] = {0};
        glGetShaderInfoLog(shader, sizeof(message), NULL, message);
        fprintf(stderr, "Cannot compile the spectrogram shader: %s\n", message);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

static GLuint create_program(void)
{
    GLuint vert = compile_shader(GL_VERTEX_SHADER, vertex_shader);
    GLuint frag = compile_shader(GL_FRAGMENT_SHADER, fragment_shader);
    GLuint program = 0;
    if (vert != 0 && frag != 0) {
        program = glCreateProgram();
        glAttachShader(program, vert);
        glAttachShader(program, frag);
        glBindAttribLocation(program, 0, "position");
        glBindAttribLocation(program, 1, "tint");
        glLinkProgram(program);
        GLint success;
        glGetProgramiv(program, GL_LINK_STATUS, &success);
        if (!success) {
            char message[1024] = {0};
            glGetProgramInfoLog(program, sizeof(message), NULL, message);
            fprintf(stderr, "Cannot link the spectrogram shader: %s\n", message);
            glDeleteProgram(program);
            program = 0;
        }
    }
    glDeleteShader(vert);
    glDeleteShader(frag);
    return program;
}

waterfall_view *waterfall_create(size_t channels)
{
    if (channels < 2 || channels > UINT16_MAX / SPECTROGRAM_ROWS) {
        return NULL;
    }
    waterfall_view *view = calloc(1, sizeof(*view));
    if (view == NULL) {
        return NULL;
    }
    size_t count = (SPECTROGRAM_ROWS - 1) * (channels - 1) * 6;
    view->surface = malloc(SPECTROGRAM_ROWS * channels * sizeof(*view->surface));
    GLushort *indices = malloc(count * sizeof(*indices));
    view->program = create_program();
    if (view->surface == NULL || indices == NULL || view->program == 0) {
        free(indices);
        waterfall_destroy(view);
        return NULL;
    }
    view->channels = channels;
    view->triangle_indices = (GLsizei)count;
    view->world = glGetUniformLocation(view->program, "world");
    view->yaw = glGetUniformLocation(view->program, "yaw");
    view->tilt = glGetUniformLocation(view->program, "tilt");
    view->scale = glGetUniformLocation(view->program, "scale");
    view->offset = glGetUniformLocation(view->program, "offset");
    size_t index = 0;
    for (size_t row = 0; row + 1 < SPECTROGRAM_ROWS; ++row) {
        for (size_t channel = 0; channel + 1 < channels; ++channel) {
            size_t corner = row * channels + channel;
            indices[index++] = (GLushort)corner;
            indices[index++] = (GLushort)(corner + 1);
            indices[index++] = (GLushort)(corner + channels);
            indices[index++] = (GLushort)(corner + 1);
            indices[index++] = (GLushort)(corner + channels + 1);
            indices[index++] = (GLushort)(corner + channels);
        }
    }
    glGenBuffers(1, &view->vertices);
    glGenBuffers(1, &view->triangles);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, view->triangles);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(count * sizeof(*indices)), indices,
                 GL_STATIC_DRAW);
    free(indices);
    return view;
}

void waterfall_destroy(waterfall_view *view)
{
    if (view != NULL) {
        glDeleteBuffers(1, &view->vertices);
        glDeleteBuffers(1, &view->triangles);
        glDeleteProgram(view->program);
        free(view->surface);
        free(view);
    }
}

static color level_color(waterfall_palette palette, float level)
{
    // Sampled from the Matplotlib Inferno, Magma and Viridis color maps.
    static const uint8_t colors[][24][3] = {
        [WATERFALL_INFERNO] =
            {
                {0, 0, 3},      {5, 4, 24},     {18, 10, 50},    {34, 11, 76},    {53, 9, 96},
                {72, 11, 106},  {90, 17, 109},  {107, 23, 110},  {126, 30, 108},  {144, 36, 104},
                {161, 43, 97},  {178, 50, 89},  {194, 59, 79},   {209, 70, 67},   {222, 83, 55},
                {233, 98, 42},  {242, 117, 26}, {248, 136, 12},  {251, 157, 6},   {251, 177, 22},
                {249, 199, 47}, {244, 220, 79}, {241, 240, 121}, {252, 254, 164},
            },
        [WATERFALL_MAGMA] =
            {
                {0, 0, 3},       {5, 4, 23},      {16, 12, 47},    {30, 16, 73},    {47, 16, 98},
                {66, 15, 116},   {83, 19, 124},   {101, 26, 128},  {119, 33, 129},  {137, 40, 129},
                {154, 45, 127},  {172, 51, 123},  {190, 57, 118},  {208, 65, 111},  {224, 75, 102},
                {237, 89, 95},   {246, 110, 91},  {250, 130, 95},  {253, 151, 104}, {254, 172, 117},
                {254, 192, 133}, {253, 212, 151}, {252, 232, 170}, {251, 252, 191},
            },
        [WATERFALL_VIRIDIS] =
            {
                {68, 1, 84},    {71, 17, 99},   {72, 32, 113},  {70, 45, 124},  {67, 59, 131},
                {62, 72, 136},  {57, 84, 139},  {52, 95, 141},  {46, 107, 142}, {42, 118, 142},
                {38, 128, 142}, {34, 138, 141}, {31, 149, 139}, {30, 159, 136}, {35, 169, 130},
                {47, 179, 123}, {66, 190, 113}, {87, 198, 101}, {112, 206, 86}, {139, 213, 70},
                {167, 219, 51}, {197, 223, 33}, {225, 227, 24}, {253, 231, 36},
            },
    };
    float position = level * 23.0f;
    int index = (int)position;
    int next = index < 23 ? index + 1 : index;
    float fraction = position - (float)index;
    const uint8_t *a = colors[palette][index];
    const uint8_t *b = colors[palette][next];
    return (color){(a[0] + fraction * (b[0] - a[0])) / 255.0f,
                   (a[1] + fraction * (b[1] - a[1])) / 255.0f,
                   (a[2] + fraction * (b[2] - a[2])) / 255.0f};
}

static void upload(const vertex *vertices, size_t count)
{
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(count * sizeof(*vertices)), vertices,
                 GL_STREAM_DRAW);
}

static void draw_surface(waterfall_view *view, const spectrogram *model,
                         const waterfall_state *state)
{
    size_t channels = view->channels;
    for (size_t row = 0; row < SPECTROGRAM_ROWS; ++row) {
        float time = (float)row / (SPECTROGRAM_ROWS - 1);
        const float *levels = spectrogram_row(model, SPECTROGRAM_ROWS - 1 - row);
        float shade = 0.58f + 0.42f * time;
        for (size_t channel = 0; channel < channels; ++channel) {
            float pitch = (float)channel / (float)(channels - 1);
            float level = levels[channel];
            color tint = level_color(state->palette, level);
            view->surface[row * channels + channel] = (vertex){
                time_half_width * (2.0f * time - 1.0f),
                1.16f * level * level,
                pitch_half_depth * (1.0f - 2.0f * pitch),
                {tint.r * shade, tint.g * shade, tint.b * shade},
            };
        }
    }
    upload(view->surface, SPECTROGRAM_ROWS * channels);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, view->triangles);
    glDrawElements(GL_TRIANGLES, view->triangle_indices, GL_UNSIGNED_SHORT, NULL);

    vertex grid[40];
    size_t count = 0;
    color axis = {0.28f, 0.58f, 0.64f};
    for (int step = 0; step <= 7; ++step) {
        float z = pitch_half_depth * (1.0f - 2.0f * (float)(step * 12) / 87.0f);
        color tint = step == 0 ? axis : border;
        grid[count++] = (vertex){-time_half_width - 0.045f, 0.007f, z, tint};
        grid[count++] = (vertex){time_half_width, 0.007f, z, tint};
    }
    for (int step = 0; step <= 8; ++step) {
        float x = time_half_width * (2.0f * (float)step / 8.0f - 1.0f);
        color tint = step == 0 || step == 8 ? axis : border;
        grid[count++] = (vertex){x, 0.007f, -pitch_half_depth, tint};
        grid[count++] = (vertex){x, 0.007f, pitch_half_depth + 0.045f, tint};
    }
    upload(grid, count);
    glDrawArrays(GL_LINES, 0, (GLsizei)count);
}

typedef struct {
    const char *name;
    double value;
} option_choice;

typedef struct {
    const char *name;
    waterfall_control control;
    size_t count;
    option_choice choices[8];
} option_row;

static const option_row options[] = {
    {"AUDIO SOURCE", WATERFALL_SOURCE, 2, {{"DEMO", 0}, {"MIC", 1}}},
    {"TONES PER OCTAVE", WATERFALL_DENSITY, 3, {{"12", 1}, {"24", 2}, {"48", 4}}},
    {"FILTER RATIO",
     WATERFALL_RATIO,
     5,
     {{"AUTO", 0}, {"1%", 0.01}, {"2.5%", 0.025}, {"5%", 0.05}, {"10%", 0.10}}},
    {"FILTER ORDER",
     WATERFALL_ORDER,
     8,
     {{"1", 1}, {"2", 2}, {"3", 3}, {"4", 4}, {"5", 5}, {"6", 6}, {"7", 7}, {"8", 8}}},
    {"COLORMAP",
     WATERFALL_PALETTE,
     3,
     {{"INFERNO", WATERFALL_INFERNO}, {"MAGMA", WATERFALL_MAGMA}, {"VIRIDIS", WATERFALL_VIRIDIS}}},
};

static const rectangle gear_box = {34, 30, 38, 38};
static const rectangle option_panel = {34, 106, 250, 258};

static rectangle pause_box(int width) { return (rectangle){(float)width - 120, 32, 86, 34}; }

static rectangle choice_box(size_t row, size_t choice)
{
    float slot = 226.0f / (float)options[row].count;
    return (rectangle){46 + (float)choice * slot, 164 + (float)row * 43, slot - 4, 22};
}

static bool contains(rectangle box, int x, int y)
{
    return x >= box.x && x < box.x + box.w && y >= box.y && y < box.y + box.h;
}

waterfall_action waterfall_hit_test(const waterfall_state *state, int width, int height, int x,
                                    int y)
{
    if (contains(gear_box, x, y)) {
        return (waterfall_action){WATERFALL_OPTIONS, 0};
    }
    if (contains(pause_box(width), x, y)) {
        return (waterfall_action){WATERFALL_PAUSE, 0};
    }
    if (state->options_open && contains(option_panel, x, y)) {
        for (size_t row = 0; row < sizeof(options) / sizeof(*options); ++row) {
            for (size_t choice = 0; choice < options[row].count; ++choice) {
                if (contains(choice_box(row, choice), x, y)) {
                    return (waterfall_action){options[row].control,
                                              options[row].choices[choice].value};
                }
            }
        }
        return (waterfall_action){WATERFALL_NONE, 0};
    }
    if (x >= 0 && x < width && y >= 0 && y < height) {
        return (waterfall_action){WATERFALL_ORBIT, 0};
    }
    return (waterfall_action){WATERFALL_NONE, 0};
}

static void rect(waterfall_view *view, rectangle box, color tint, int width, int height)
{
    if (view->overlay_count + 6 > overlay_capacity) {
        return;
    }
    float x = 2.0f * box.x / (float)width - 1.0f;
    float y = 1.0f - 2.0f * box.y / (float)height;
    float right = x + 2.0f * box.w / (float)width;
    float bottom = y - 2.0f * box.h / (float)height;
    vertex a = {x, y, 0, tint};
    vertex b = {right, y, 0, tint};
    vertex c = {x, bottom, 0, tint};
    vertex d = {right, bottom, 0, tint};
    vertex *out = view->overlay + view->overlay_count;
    out[0] = a;
    out[1] = b;
    out[2] = c;
    out[3] = c;
    out[4] = b;
    out[5] = d;
    view->overlay_count += 6;
}

static void label(waterfall_view *view, const char *text, float x, float y, float size, color tint,
                  int width, int height)
{
    for (; *text != '\0'; ++text, x += 6.0f * size) {
        const char *glyph = strchr(glyph_names, *text);
        if (glyph == NULL) {
            continue;
        }
        const uint8_t *rows = glyphs[glyph - glyph_names];
        for (int row = 0; row < 7; ++row) {
            for (int column = 0; column < 5; ++column) {
                if (rows[row] & (16u >> column)) {
                    rectangle pixel = {x + (float)column * size, y + (float)row * size, size, size};
                    rect(view, pixel, tint, width, height);
                }
            }
        }
    }
}

static void button_frame(waterfall_view *view, rectangle box, bool active, int width, int height)
{
    rect(view, box, active ? accent : border, width, height);
    rect(view, (rectangle){box.x + 1, box.y + 1, box.w - 2, box.h - 2},
         active ? (color){0.08f, 0.23f, 0.25f} : (color){0.058f, 0.087f, 0.14f}, width, height);
}

static void button(waterfall_view *view, rectangle box, const char *name, bool active, float size,
                   int width, int height)
{
    button_frame(view, box, active, width, height);
    float start = box.x + (box.w - (float)strlen(name) * 6.0f * size + size) / 2.0f;
    label(view, name, start, box.y + (box.h - 7.0f * size) / 2.0f, size,
          active ? accent : text_color, width, height);
}

static void draw_gear(waterfall_view *view, const waterfall_state *state, int width, int height)
{
    button_frame(view, gear_box, state->options_open, width, height);
    color tint = state->options_open ? accent : text_color;
    for (int y = -10; y <= 10; ++y) {
        for (int x = -10; x <= 10; ++x) {
            int square = x * x + y * y;
            bool tooth = abs(x) <= 2 || abs(y) <= 2 || abs(abs(x) - abs(y)) <= 2;
            if (square >= 18 && (square <= 62 || (tooth && square <= 99))) {
                rect(view,
                     (rectangle){gear_box.x + 18 + (float)x, gear_box.y + 18 + (float)y, 1, 1},
                     tint, width, height);
            }
        }
    }
}

static double selected_option(const waterfall_state *state, waterfall_control control)
{
    switch (control) {
    case WATERFALL_SOURCE:
        return state->microphone;
    case WATERFALL_DENSITY:
        return (double)state->steps_per_semitone;
    case WATERFALL_RATIO:
        return state->cutoff_ratio;
    case WATERFALL_ORDER:
        return state->filter_order;
    case WATERFALL_PALETTE:
        return state->palette;
    default:
        return -1;
    }
}

static void draw_options(waterfall_view *view, const waterfall_state *state, int width, int height)
{
    rect(view, option_panel, overlay_background, width, height);
    rect(view, (rectangle){option_panel.x, option_panel.y, option_panel.w, 1}, border, width,
         height);
    label(view, "OPTIONS", 46, 119, 2, text_color, width, height);

    for (size_t row = 0; row < sizeof(options) / sizeof(*options); ++row) {
        double selected = selected_option(state, options[row].control);
        label(view, options[row].name, 46, 150 + (float)row * 43, 1.25f, muted, width, height);
        for (size_t choice = 0; choice < options[row].count; ++choice) {
            option_choice option = options[row].choices[choice];
            button(view, choice_box(row, choice), option.name, option.value == selected, 1.5f,
                   width, height);
        }
    }
}

typedef struct {
    float x, y;
} point;

static point project_floor(camera orientation, float x, float z, int width, int height)
{
    // Keep floor labels anchored to the same perspective projection as the mesh.
    float view_x = orientation.yaw_cos * x + orientation.yaw_sin * z;
    float view_z = -orientation.yaw_sin * x + orientation.yaw_cos * z;
    float view_y = -orientation.tilt_sin * view_z;
    float depth = 5.2f - orientation.tilt_cos * view_z;
    return (point){
        (1.0f + orientation.offset_x + orientation.scale_x * view_x / depth) * (float)width / 2.0f,
        (1.0f - orientation.offset_y - orientation.scale_y * view_y / depth) * (float)height / 2.0f,
    };
}

static bool axis_label_visible(point position, int width, int height)
{
    return position.x >= 32 && position.x <= (float)width - 20 && position.y >= 28 &&
           position.y <= (float)height - 42;
}

static void draw_axes(waterfall_view *view, const spectrogram *model, camera orientation, int width,
                      int height)
{
    static const char *const names[] = {"A0", "A2", "A4", "A6", "C8"};
    static const int semitones[] = {0, 24, 48, 72, 87};
    for (size_t index = 0; index < sizeof(semitones) / sizeof(*semitones); ++index) {
        float z = pitch_half_depth * (1.0f - 2.0f * (float)semitones[index] / 87.0f);
        point position = project_floor(orientation, -time_half_width, z, width, height);
        if (axis_label_visible(position, width, height)) {
            label(view, names[index], position.x - 29, position.y - 5, 1.5f, text_color, width,
                  height);
            if (index == sizeof(semitones) / sizeof(*semitones) - 1 && position.y > 112) {
                label(view, "TONE", position.x - 30, position.y - 23, 1.5f, muted, width, height);
            }
        }
    }
    double history = spectrogram_history_seconds(model);
    for (int tick = 0; tick <= 4; ++tick) {
        float time = (float)tick / 4.0f;
        float x = time_half_width * (2.0f * time - 1.0f);
        point position = project_floor(orientation, x, pitch_half_depth, width, height);
        if (axis_label_visible(position, width, height)) {
            char text[24];
            snprintf(text, sizeof(text), "%.1f", ((double)time - 1.0) * history);
            label(view, text, position.x - 4.5f * (float)strlen(text), position.y + 10, 1.5f,
                  text_color, width, height);
            if (tick == 2 && position.y + 38 < (float)height - 55) {
                label(view, "TIME / S", position.x - 35, position.y + 27, 1.5f, muted, width,
                      height);
            }
        }
    }
}

static void draw_overlay(waterfall_view *view, const spectrogram *model,
                         const waterfall_state *state, camera orientation, int width, int height)
{
    view->overlay_count = 0;
    float bottom = (float)height;
    draw_axes(view, model, orientation, width, height);

    // Keep controls legible where a peak passes behind the HUD.
    rect(view, (rectangle){24, 19, 262, 65}, overlay_background, width, height);
    rect(view, (rectangle){(float)width - 242, 22, 218, 54}, overlay_background, width, height);
    draw_gear(view, state, width, height);
    label(view, "FREQSENS", 86, 28, 4, text_color, width, height);
    label(view, "LIVE SPECTROGRAM", 87, 67, 1.5f, muted, width, height);
    label(view, state->microphone ? "LIVE MIC" : "DEMO SOURCE", (float)width - 229, 44, 1.5f,
          state->microphone ? accent : muted, width, height);
    button(view, pause_box(width), state->paused ? "RESUME" : "PAUSE", state->paused, 1.5f, width,
           height);
    if (state->microphone_unavailable) {
        rect(view, (rectangle){(float)width - 325, 74, 158, 19}, overlay_background, width, height);
        label(view, "MIC UNAVAILABLE", (float)width - 315, 77, 1.5f, warning, width, height);
    } else if (state->settings_unavailable) {
        rect(view, (rectangle){(float)width - 325, 74, 198, 19}, overlay_background, width, height);
        label(view, "SETTINGS UNAVAILABLE", (float)width - 315, 77, 1.5f, warning, width, height);
    }

    rect(view, (rectangle){24, bottom - 55, 346, 49}, overlay_background, width, height);
    char range[64];
    snprintf(range, sizeof(range), "A0-C8 / %.1f S HISTORY / %.2f S DELAY",
             spectrogram_history_seconds(model), spectrogram_delay_seconds(model));
    label(view, range, 35, bottom - 46, 1.5f, text_color, width, height);
    label(view, "DRAG TO ORBIT / R FOR TOP VIEW", 35, bottom - 24, 1.5f, muted, width, height);

    float bar = (float)width - 240;
    rect(view, (rectangle){bar - 10, bottom - 55, 213, 49}, overlay_background, width, height);
    label(view, "LEVEL / DBFS", bar, bottom - 50, 1.5f, text_color, width, height);
    for (int step = 0; step < 32; ++step) {
        rect(view, (rectangle){bar + 6.0f * (float)step, bottom - 33, 6, 6},
             level_color(state->palette, (float)step / 31.0f), width, height);
    }
    label(view, "-72", bar, bottom - 21, 1.5f, muted, width, height);
    label(view, "0", bar + 181, bottom - 21, 1.5f, muted, width, height);
    if (state->options_open) {
        draw_options(view, state, width, height);
    }

    upload(view->overlay, view->overlay_count);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)view->overlay_count);
}

void waterfall_draw(waterfall_view *view, const spectrogram *model, const waterfall_state *state,
                    int width, int height, int pixel_width, int pixel_height)
{
    if (width <= 0 || height <= 0 || pixel_width <= 0 || pixel_height <= 0) {
        return;
    }
    glViewport(0, 0, pixel_width, pixel_height);
    glClearColor(backdrop.r, backdrop.g, backdrop.b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUseProgram(view->program);
    glBindBuffer(GL_ARRAY_BUFFER, view->vertices);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(vertex), NULL);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(vertex),
                          (const void *)offsetof(vertex, tint));

    camera orientation = {
        .yaw_cos = cosf(state->yaw),
        .yaw_sin = sinf(state->yaw),
        .tilt_cos = cosf(state->tilt),
        .tilt_sin = sinf(state->tilt),
        .scale_x = state->zoom * 2.18f,
        .scale_y = state->zoom * 3.10f,
        .offset_x = 0.0f,
        .offset_y = 0.03f,
    };
    glUniform1i(view->world, 1);
    glUniform2f(view->yaw, orientation.yaw_cos, orientation.yaw_sin);
    glUniform2f(view->tilt, orientation.tilt_cos, orientation.tilt_sin);
    glUniform2f(view->scale, orientation.scale_x, orientation.scale_y);
    glUniform2f(view->offset, orientation.offset_x, orientation.offset_y);
    glEnable(GL_DEPTH_TEST);
    draw_surface(view, model, state);

    glDisable(GL_DEPTH_TEST);
    glUniform1i(view->world, 0);
    draw_overlay(view, model, state, orientation, width, height);
}
