#include "view.h"
#include "font.h"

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
    vertex base;
    float u, v;
} text_vertex;
typedef struct {
    float x, y, w, h;
} rectangle;

enum { overlay_capacity = 8192, text_capacity = 2048 };

struct waterfall_view {
    GLuint program;
    GLuint vertices;
    GLuint triangles;
    GLint world;
    GLint yaw;
    GLint tilt;
    GLint scale;
    GLint offset;
    GLint textured;
    GLsizei triangle_indices;
    size_t channels;
    vertex *surface;
    font_atlas font;
    vertex overlay[overlay_capacity];
    text_vertex text[text_capacity];
    size_t overlay_count;
    size_t text_count;
};

static const char vertex_shader[] =
    "attribute vec3 position; attribute vec3 tint; attribute vec2 uv;\n"
    "varying vec3 color; varying vec2 texcoord;\n"
    "uniform bool world; uniform vec2 yaw, tilt, scale, offset;\n"
    "void main() {\n"
    "  color = tint; texcoord = uv;\n"
    "  if (world) {\n"
    "    float x = yaw.x * position.x + yaw.y * position.z;\n"
    "    float z = -yaw.y * position.x + yaw.x * position.z;\n"
    "    float y = tilt.x * position.y - tilt.y * z;\n"
    "    float d = 5.2 - (tilt.y * position.y + tilt.x * z);\n"
    "    gl_Position = vec4(scale*vec2(x,y) + offset*d, 1.08*d-1.0, d);\n"
    "  } else gl_Position = vec4(position, 1.0);\n"
    "}\n";

static const char fragment_shader[] =
    "precision mediump float; varying vec3 color; varying vec2 texcoord;\n"
    "uniform bool textured; uniform sampler2D glyphs;\n"
    "void main() {\n"
    "  float alpha = textured ? texture2D(glyphs, texcoord).a : 1.0;\n"
    "  gl_FragColor = vec4(color, alpha);\n"
    "}\n";

static const color text_color = {0.93f, 0.96f, 1.0f};
static const color muted = {0.63f, 0.69f, 0.78f};
static const color border = {0.15f, 0.22f, 0.33f};
static const color accent = {0.44f, 0.94f, 0.86f};
static const color backdrop = {0.027f, 0.046f, 0.082f};
static const color overlay_background = {0.065f, 0.084f, 0.125f};
static const float time_half_width = 1.9f;
static const float pitch_half_depth = 1.2f;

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
        glBindAttribLocation(program, 2, "uv");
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

waterfall_view *waterfall_create(size_t channels, const char *font_path)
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
    if (!font_atlas_create(&view->font, font_path)) {
        fprintf(stderr, "Cannot load the bundled font: %s\n", font_path);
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
    view->textured = glGetUniformLocation(view->program, "textured");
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
        font_atlas_destroy(&view->font);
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
    float color_scale = 1.0f / (float)(state->color_max_db - state->color_min_db);
    float height_scale = 1.0f / (float)-WATERFALL_DEFAULT_COLOR_MIN_DB;
    for (size_t row = 0; row < SPECTROGRAM_ROWS; ++row) {
        float time = (float)row / (SPECTROGRAM_ROWS - 1);
        const float *levels_db = spectrogram_row_db(model, SPECTROGRAM_ROWS - 1 - row);
        float shade = 0.58f + 0.42f * time;
        for (size_t channel = 0; channel < channels; ++channel) {
            float pitch = (float)channel / (float)(channels - 1);
            float db = levels_db[channel];
            float height =
                fminf(1.0f, fmaxf(0.0f, (db - WATERFALL_DEFAULT_COLOR_MIN_DB) * height_scale));
            float intensity =
                fminf(1.0f, fmaxf(0.0f, (db - (float)state->color_min_db) * color_scale));
            color tint = level_color(state->palette, intensity);
            view->surface[row * channels + channel] = (vertex){
                time_half_width * (2.0f * time - 1.0f),
                1.16f * height * height,
                pitch_half_depth * (1.0f - 2.0f * pitch),
                {tint.r * shade, tint.g * shade, tint.b * shade},
            };
        }
    }
    upload(view->surface, SPECTROGRAM_ROWS * channels);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, view->triangles);
    glDrawElements(GL_TRIANGLES, view->triangle_indices, GL_UNSIGNED_SHORT, NULL);

    // Close the low-pitch edge down to the floor when those channels have height.
    vertex front[2 * SPECTROGRAM_ROWS];
    color floor_color = level_color(state->palette, 0.0f);
    for (size_t row = 0; row < SPECTROGRAM_ROWS; ++row) {
        vertex edge = view->surface[row * channels];
        front[2 * row] = edge;
        front[2 * row + 1] = (vertex){edge.x, 0.0f, edge.z, floor_color};
    }
    upload(front, 2 * SPECTROGRAM_ROWS);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 2 * SPECTROGRAM_ROWS);
}

typedef struct {
    const char *name;
    double value;
} option_choice;

typedef struct {
    const char *name;
    waterfall_control control;
    float y;
    size_t count;
    option_choice choices[8];
} option_row;

typedef struct {
    float x, y;
} point;

static const option_row options[] = {
    {"Tones per octave", WATERFALL_DENSITY, 161, 3, {{"12", 1}, {"24", 2}, {"48", 4}}},
    {"Filter order",
     WATERFALL_ORDER,
     295,
     8,
     {{"1", 1}, {"2", 2}, {"3", 3}, {"4", 4}, {"5", 5}, {"6", 6}, {"7", 7}, {"8", 8}}},
    {"Colormap",
     WATERFALL_PALETTE,
     359,
     3,
     {{"Inferno", WATERFALL_INFERNO}, {"Magma", WATERFALL_MAGMA}, {"Viridis", WATERFALL_VIRIDIS}}},
};

static const rectangle gear_box = {26, 24, 44, 44};
static const rectangle option_panel = {26, 81, 340, 372};
static const rectangle auto_box = {291, 196, 56, 27};
static const rectangle slider_hit_box = {44, 227, 304, 31};
static const rectangle slider_track = {52, 240, 288, 4};
static const rectangle color_range_hit_box = {44, 420, 304, 29};
static const rectangle color_range_track = {52, 430, 288, 4};
enum { color_range_min_span_db = 6 };
static const double ratio_min = 0.005;
static const double ratio_max = 0.10;

static rectangle choice_box(const option_row *row, size_t choice)
{
    float width = (304.0f - 6.0f * (float)(row->count - 1)) / (float)row->count;
    return (rectangle){44 + (float)choice * (width + 6.0f), row->y, width, 30};
}

static bool contains(rectangle box, int x, int y)
{
    return x >= box.x && x < box.x + box.w && y >= box.y && y < box.y + box.h;
}

double waterfall_ratio_at(int x)
{
    double fraction = fmin(1.0, fmax(0.0, ((double)x - slider_track.x) / slider_track.w));
    return round(2000.0 * (ratio_min + (ratio_max - ratio_min) * fraction)) / 2000.0;
}

static float color_handle_x(int db)
{
    float fraction =
        (float)(db - SPECTROGRAM_MIN_DB) / (float)(WATERFALL_MAX_COLOR_DB - SPECTROGRAM_MIN_DB);
    return color_range_track.x + fraction * color_range_track.w;
}

void waterfall_drag_color_range(waterfall_state *state, int x)
{
    float fraction =
        fminf(1.0f, fmaxf(0.0f, ((float)x - color_range_track.x) / color_range_track.w));
    int db = SPECTROGRAM_MIN_DB +
             (int)roundf(fraction * (float)(WATERFALL_MAX_COLOR_DB - SPECTROGRAM_MIN_DB));
    if (state->color_dragging == WATERFALL_COLOR_MIN) {
        int limit = state->color_max_db - color_range_min_span_db;
        state->color_min_db = db < limit ? db : limit;
    } else if (state->color_dragging == WATERFALL_COLOR_MAX) {
        int limit = state->color_min_db + color_range_min_span_db;
        state->color_max_db = db > limit ? db : limit;
    }
}

waterfall_action waterfall_hit_test(const waterfall_state *state, int width, int height, int x,
                                    int y)
{
    if (contains(gear_box, x, y)) {
        return (waterfall_action){WATERFALL_OPTIONS, 0};
    }
    if (state->options_open && contains(option_panel, x, y)) {
        if (contains(slider_hit_box, x, y)) {
            return (waterfall_action){WATERFALL_RATIO, waterfall_ratio_at(x)};
        }
        if (contains(color_range_hit_box, x, y)) {
            float middle =
                (color_handle_x(state->color_min_db) + color_handle_x(state->color_max_db)) / 2.0f;
            return (waterfall_action){x < middle ? WATERFALL_COLOR_MIN : WATERFALL_COLOR_MAX, 0};
        }
        if (contains(auto_box, x, y)) {
            return (waterfall_action){WATERFALL_AUTO_RATIO, 0};
        }
        for (size_t row = 0; row < sizeof(options) / sizeof(*options); ++row) {
            for (size_t choice = 0; choice < options[row].count; ++choice) {
                if (contains(choice_box(&options[row], choice), x, y)) {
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

static vertex ui_vertex(point p, color tint, int width, int height)
{
    return (vertex){2.0f * p.x / (float)width - 1.0f, 1.0f - 2.0f * p.y / (float)height, 0, tint};
}

static void triangle(waterfall_view *view, point a, point b, point c, color tint, int width,
                     int height)
{
    if (view->overlay_count + 3 <= overlay_capacity) {
        view->overlay[view->overlay_count++] = ui_vertex(a, tint, width, height);
        view->overlay[view->overlay_count++] = ui_vertex(b, tint, width, height);
        view->overlay[view->overlay_count++] = ui_vertex(c, tint, width, height);
    }
}

static void rounded(waterfall_view *view, rectangle box, float radius, color tint, int width,
                    int height)
{
    if (box.w <= 0.0f || box.h <= 0.0f) {
        return;
    }
    radius = fminf(radius, fminf(box.w, box.h) / 2.0f);
    const point centers[] = {
        {box.x + box.w - radius, box.y + radius},
        {box.x + box.w - radius, box.y + box.h - radius},
        {box.x + radius, box.y + box.h - radius},
        {box.x + radius, box.y + radius},
    };
    point middle = {box.x + box.w / 2, box.y + box.h / 2};
    point first = {centers[0].x, box.y};
    point previous = first;
    for (int corner = 0; corner < 4; ++corner) {
        for (int step = 0; step <= 6; ++step) {
            float angle = 1.57079633f * ((float)(corner - 1) + (float)step / 6);
            point edge = {centers[corner].x + radius * cosf(angle),
                          centers[corner].y + radius * sinf(angle)};
            triangle(view, middle, previous, edge, tint, width, height);
            previous = edge;
        }
    }
    triangle(view, middle, previous, first, tint, width, height);
}

static void label(waterfall_view *view, const char *text, float x, float baseline, float size,
                  color tint, int width, int height)
{
    for (; *text != '\0'; ++text) {
        const font_glyph *glyph = font_atlas_glyph(&view->font, (unsigned char)*text);
        if (glyph->width > 0 && glyph->height > 0 && view->text_count + 6 <= text_capacity) {
            float left = x + size * glyph->left;
            float top = baseline - size * glyph->top;
            float right = left + size * glyph->width;
            float bottom = top + size * glyph->height;
            text_vertex a = {ui_vertex((point){left, top}, tint, width, height), glyph->u0,
                             glyph->v0};
            text_vertex b = {ui_vertex((point){right, top}, tint, width, height), glyph->u1,
                             glyph->v0};
            text_vertex c = {ui_vertex((point){left, bottom}, tint, width, height), glyph->u0,
                             glyph->v1};
            text_vertex d = {ui_vertex((point){right, bottom}, tint, width, height), glyph->u1,
                             glyph->v1};
            text_vertex *out = view->text + view->text_count;
            out[0] = a;
            out[1] = b;
            out[2] = c;
            out[3] = c;
            out[4] = b;
            out[5] = d;
            view->text_count += 6;
        }
        x += size * glyph->advance;
    }
}

static void button_frame(waterfall_view *view, const waterfall_state *state, rectangle box,
                         float radius, bool active, int width, int height)
{
    bool hovered = contains(box, state->pointer_x, state->pointer_y);
    color edge = active ? (color){0.22f, 0.48f, 0.47f} : border;
    color fill = {0.083f, 0.109f, 0.16f};
    if (active) {
        fill = (color){0.11f, 0.24f, 0.25f};
    } else if (hovered) {
        fill = (color){0.14f, 0.19f, 0.26f};
    }
    rounded(view, box, radius, edge, width, height);
    rounded(view, (rectangle){box.x + 1, box.y + 1, box.w - 2, box.h - 2}, radius - 1, fill, width,
            height);
}

static void button(waterfall_view *view, const waterfall_state *state, rectangle box,
                   const char *name, bool active, int width, int height)
{
    const float size = 14.0f;
    button_frame(view, state, box, 8, active, width, height);
    float start = box.x + (box.w - font_atlas_width(&view->font, name, size)) / 2.0f;
    label(view, name, start, box.y + box.h / 2.0f + 5.0f, size, active ? accent : text_color, width,
          height);
}

static void draw_gear(waterfall_view *view, const waterfall_state *state, int width, int height)
{
    button_frame(view, state, gear_box, 13, state->options_open, width, height);
    point center = {gear_box.x + gear_box.w / 2, gear_box.y + gear_box.h / 2};
    color tint = state->options_open ? accent : text_color;
    for (int step = 0; step < 64; ++step) {
        float a = 6.28318531f * (float)step / 64;
        float b = 6.28318531f * (float)(step + 1) / 64;
        float radius_a = cosf(8 * a) > 0.2f ? 10.5f : 8.3f;
        float radius_b = cosf(8 * b) > 0.2f ? 10.5f : 8.3f;
        point outer_a = {center.x + radius_a * cosf(a), center.y + radius_a * sinf(a)};
        point outer_b = {center.x + radius_b * cosf(b), center.y + radius_b * sinf(b)};
        point inner_a = {center.x + 4.0f * cosf(a), center.y + 4.0f * sinf(a)};
        point inner_b = {center.x + 4.0f * cosf(b), center.y + 4.0f * sinf(b)};
        triangle(view, outer_a, outer_b, inner_a, tint, width, height);
        triangle(view, inner_a, outer_b, inner_b, tint, width, height);
    }
}

static double selected_option(const waterfall_state *state, waterfall_control control)
{
    switch (control) {
    case WATERFALL_DENSITY:
        return (double)state->steps_per_semitone;
    case WATERFALL_ORDER:
        return state->filter_order;
    case WATERFALL_PALETTE:
        return state->palette;
    default:
        return -1;
    }
}

static void draw_slider_thumb(waterfall_view *view, rectangle track, float x, bool dragging,
                              int width, int height)
{
    float radius = dragging ? 9.0f : 7.0f;
    rounded(view, (rectangle){x - radius, track.y + track.h / 2 - radius, 2 * radius, 2 * radius},
            radius, accent, width, height);
}

static void draw_ratio(waterfall_view *view, const spectrogram *model, const waterfall_state *state,
                       int width, int height)
{
    double ratio = state->ratio_dragging ? state->ratio_preview : spectrogram_cutoff_ratio(model);
    float fraction = (float)((ratio - ratio_min) / (ratio_max - ratio_min));
    float position = slider_track.x + slider_track.w * fminf(1, fmaxf(0, fraction));
    char value[24];
    snprintf(value, sizeof(value), "%.2f%%", ratio * 100.0);
    label(view, "Filter ratio", 44, 215, 14, muted, width, height);
    label(view, value, 281 - font_atlas_width(&view->font, value, 14), 215, 14, text_color, width,
          height);
    button(view, state, auto_box, "Auto", state->cutoff_ratio == 0 && !state->ratio_dragging, width,
           height);

    rounded(view, slider_track, 2, border, width, height);
    rounded(view, (rectangle){slider_track.x, slider_track.y, position - slider_track.x, 4}, 2,
            accent, width, height);
    draw_slider_thumb(view, slider_track, position, state->ratio_dragging, width, height);
    label(view, "0.5%", 46, 267, 12, muted, width, height);
    label(view, "10%", 346 - font_atlas_width(&view->font, "10%", 12), 267, 12, muted, width,
          height);
}

static void draw_color_range(waterfall_view *view, const waterfall_state *state, int width,
                             int height)
{
    char value[32];
    snprintf(value, sizeof(value), "%d to %d dBFS", state->color_min_db, state->color_max_db);
    label(view, "Color range", 44, 413, 14, muted, width, height);
    label(view, value, 348 - font_atlas_width(&view->font, value, 14), 413, 14, text_color, width,
          height);

    rectangle track = color_range_track;
    float left = color_handle_x(state->color_min_db);
    float right = color_handle_x(state->color_max_db);
    rounded(view, track, 2, border, width, height);
    rounded(view, (rectangle){left, track.y, right - left, track.h}, 2, accent, width, height);
    draw_slider_thumb(view, track, left, state->color_dragging == WATERFALL_COLOR_MIN, width,
                      height);
    draw_slider_thumb(view, track, right, state->color_dragging == WATERFALL_COLOR_MAX, width,
                      height);
}

static void draw_options(waterfall_view *view, const spectrogram *model,
                         const waterfall_state *state, int width, int height)
{
    rounded(
        view,
        (rectangle){option_panel.x - 3, option_panel.y + 4, option_panel.w + 6, option_panel.h + 3},
        18, (color){0.016f, 0.022f, 0.036f}, width, height);
    rounded(view, option_panel, 16, border, width, height);
    rounded(
        view,
        (rectangle){option_panel.x + 1, option_panel.y + 1, option_panel.w - 2, option_panel.h - 2},
        15, overlay_background, width, height);
    label(view, "Settings", 44, 116, 22, text_color, width, height);
    rounded(view, (rectangle){44, 127, 304, 1}, 0, border, width, height);

    for (size_t index = 0; index < sizeof(options) / sizeof(*options); ++index) {
        const option_row *row = &options[index];
        double selected = selected_option(state, row->control);
        label(view, row->name, 44, row->y - 9, 14, muted, width, height);
        for (size_t choice = 0; choice < row->count; ++choice) {
            option_choice option = row->choices[choice];
            button(view, state, choice_box(row, choice), option.name, option.value == selected,
                   width, height);
        }
    }
    draw_ratio(view, model, state, width, height);
    draw_color_range(view, state, width, height);
}

static void draw_overlay(waterfall_view *view, const spectrogram *model,
                         const waterfall_state *state, int width, int height)
{
    view->overlay_count = 0;
    view->text_count = 0;
    draw_gear(view, state, width, height);
    if (state->options_open) {
        draw_options(view, model, state, width, height);
    }

    upload(view->overlay, view->overlay_count);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)view->overlay_count);
    if (view->text_count == 0) {
        return;
    }

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, view->font.texture);
    glUniform1i(view->textured, 1);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(text_vertex), NULL);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(text_vertex),
                          (const void *)offsetof(vertex, tint));
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(text_vertex),
                          (const void *)offsetof(text_vertex, u));
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(view->text_count * sizeof(*view->text)), view->text,
                 GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)view->text_count);
    glDisableVertexAttribArray(2);
    glDisable(GL_BLEND);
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

    glUniform1i(view->textured, 0);
    glUniform1i(view->world, 1);
    float yaw_cos = cosf(state->yaw);
    float yaw_sin = sinf(state->yaw);
    float tilt_cos = cosf(state->tilt);
    float tilt_sin = sinf(state->tilt);
    float near_z = time_half_width * fabsf(yaw_sin) + pitch_half_depth * fabsf(yaw_cos);
    // Use the nearest floor corner as the bottom anchor, including when orbiting.
    float near_floor = near_z * tilt_sin / (5.2f - near_z * tilt_cos);
    float far_floor = near_z * tilt_sin / (5.2f + near_z * tilt_cos);
    float scale_y = state->zoom * fminf(3.85f, 1.66f / (near_floor + far_floor));
    glUniform2f(view->yaw, yaw_cos, yaw_sin);
    glUniform2f(view->tilt, tilt_cos, tilt_sin);
    glUniform2f(view->scale, state->zoom * 2.18f, scale_y);
    glUniform2f(view->offset, 0.0f, scale_y * near_floor - 1.0f);
    glEnable(GL_DEPTH_TEST);
    draw_surface(view, model, state);

    glDisable(GL_DEPTH_TEST);
    glUniform1i(view->world, 0);
    draw_overlay(view, model, state, width, height);
}
