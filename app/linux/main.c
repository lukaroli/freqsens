#include "spectrogram.h"
#include "view.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { sample_rate = 48000, audio_block = 1024 };

typedef struct {
    spectrogram *model;
    waterfall_view *graphics;
    waterfall_state view;
    SDL_AudioStream *microphone;
    char *font_path;
    bool dragging;
    bool running;
} application;

static const waterfall_state initial_view = {
    .yaw = 0.0f,
    .tilt = 1.18f,
    .zoom = 1.0f,
    .steps_per_semitone = 1,
    .filter_order = 2,
    .palette = WATERFALL_INFERNO,
    .color_min_db = WATERFALL_DEFAULT_COLOR_MIN_DB,
    .color_max_db = WATERFALL_MAX_COLOR_DB,
    .pointer_x = -1,
    .pointer_y = -1,
};

static char *bundled_font_path(void)
{
    static const char asset[] = "assets/Manrope.ttf";
    const char *base = SDL_GetBasePath();
    if (base == NULL) {
        return NULL;
    }
    size_t length = strlen(base) + sizeof(asset);
    char *path = malloc(length);
    if (path != NULL) {
        snprintf(path, length, "%s%s", base, asset);
    }
    return path;
}

static SDL_AudioStream *start_microphone(void)
{
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        fprintf(stderr, "Cannot initialize microphone audio: %s\n", SDL_GetError());
        return NULL;
    }

    const SDL_AudioSpec desired = {.freq = sample_rate, .format = SDL_AUDIO_F32, .channels = 1};
    SDL_AudioStream *microphone =
        SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_RECORDING, &desired, NULL, NULL);
    if (microphone == NULL) {
        fprintf(stderr, "Cannot open the default microphone: %s\n", SDL_GetError());
        return NULL;
    }
    if (!SDL_ResumeAudioStreamDevice(microphone)) {
        fprintf(stderr, "Cannot start microphone capture: %s\n", SDL_GetError());
        SDL_DestroyAudioStream(microphone);
        return NULL;
    }
    return microphone;
}

static void apply_filter_settings(application *app, waterfall_state next)
{
    if (next.steps_per_semitone == app->view.steps_per_semitone &&
        next.cutoff_ratio == app->view.cutoff_ratio &&
        next.filter_order == app->view.filter_order) {
        return;
    }
    spectrogram *model = spectrogram_create(sample_rate, next.steps_per_semitone, next.cutoff_ratio,
                                            next.filter_order);
    if (model == NULL) {
        fprintf(stderr, "Cannot apply the requested filter settings.\n");
        return;
    }
    if (spectrogram_channels(model) != spectrogram_channels(app->model)) {
        waterfall_view *graphics = waterfall_create(spectrogram_channels(model), app->font_path);
        if (graphics == NULL) {
            spectrogram_destroy(model);
            fprintf(stderr, "Cannot render the requested filter settings.\n");
            return;
        }
        waterfall_destroy(app->graphics);
        app->graphics = graphics;
    }
    spectrogram_destroy(app->model);
    app->model = model;
    app->view = next;
}

static void apply_action(application *app, waterfall_action action)
{
    waterfall_state next = app->view;
    switch (action.control) {
    case WATERFALL_ORBIT:
        app->dragging = true;
        break;
    case WATERFALL_OPTIONS:
        app->view.ratio_dragging = false;
        app->view.color_dragging = WATERFALL_NONE;
        app->view.options_open = !app->view.options_open;
        break;
    case WATERFALL_DENSITY:
        next.steps_per_semitone = (size_t)action.value;
        apply_filter_settings(app, next);
        break;
    case WATERFALL_RATIO:
        app->view.ratio_dragging = true;
        app->view.ratio_preview = action.value;
        break;
    case WATERFALL_AUTO_RATIO:
        next.cutoff_ratio = 0.0;
        apply_filter_settings(app, next);
        break;
    case WATERFALL_ORDER:
        next.filter_order = (unsigned int)action.value;
        apply_filter_settings(app, next);
        break;
    case WATERFALL_PALETTE:
        app->view.palette = (waterfall_palette)action.value;
        break;
    case WATERFALL_COLOR_MIN:
    case WATERFALL_COLOR_MAX:
        app->view.color_dragging = action.control;
        waterfall_drag_color_range(&app->view, app->view.pointer_x);
        break;
    case WATERFALL_NONE:
        break;
    }
}

static bool update_audio(application *app)
{
    // Bound the lag and queue size if the window was suspended or the CPU stalled.
    int available = SDL_GetAudioStreamAvailable(app->microphone);
    if (available < 0) {
        return false;
    }
    if (available > sample_rate * (int)sizeof(float) / 4) {
        if (!SDL_ClearAudioStream(app->microphone)) {
            return false;
        }
        spectrogram_reset(app->model);
        return true;
    }
    float samples[audio_block];
    while (available > 0) {
        int request = available < (int)sizeof(samples) ? available : (int)sizeof(samples);
        int received = SDL_GetAudioStreamData(app->microphone, samples, request);
        if (received < 0) {
            return false;
        }
        if (received == 0) {
            break;
        }
        spectrogram_push(app->model, samples, received / sizeof(*samples));
        available -= received;
    }
    return true;
}

static void handle_events(application *app, SDL_Window *window)
{
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
        case SDL_EVENT_QUIT:
            app->running = false;
            break;
        case SDL_EVENT_KEY_DOWN:
            if (event.key.repeat) {
                break;
            }
            switch (event.key.key) {
            case SDLK_ESCAPE:
                app->running = false;
                break;
            case SDLK_R:
                app->view.yaw = initial_view.yaw;
                app->view.tilt = initial_view.tilt;
                app->view.zoom = initial_view.zoom;
                break;
            case SDLK_O:
                apply_action(app, (waterfall_action){WATERFALL_OPTIONS, 0});
                break;
            default:
                break;
            }
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (event.button.button == SDL_BUTTON_LEFT) {
                int width, height;
                SDL_GetWindowSize(window, &width, &height);
                app->view.pointer_x = event.button.x;
                app->view.pointer_y = event.button.y;
                apply_action(app, waterfall_hit_test(&app->view, width, height, event.button.x,
                                                     event.button.y));
            }
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (event.button.button == SDL_BUTTON_LEFT) {
                app->dragging = false;
                app->view.pointer_x = event.button.x;
                app->view.pointer_y = event.button.y;
                if (app->view.ratio_dragging) {
                    app->view.ratio_dragging = false;
                    waterfall_state next = app->view;
                    next.cutoff_ratio = waterfall_ratio_at(event.button.x);
                    apply_filter_settings(app, next);
                }
                waterfall_drag_color_range(&app->view, event.button.x);
                app->view.color_dragging = WATERFALL_NONE;
            }
            break;
        case SDL_EVENT_MOUSE_MOTION:
            app->view.pointer_x = event.motion.x;
            app->view.pointer_y = event.motion.y;
            if (app->view.ratio_dragging && (event.motion.state & SDL_BUTTON_LMASK)) {
                app->view.ratio_preview = waterfall_ratio_at(event.motion.x);
            } else if (app->view.color_dragging != WATERFALL_NONE &&
                       (event.motion.state & SDL_BUTTON_LMASK)) {
                waterfall_drag_color_range(&app->view, event.motion.x);
            } else if (app->dragging && (event.motion.state & SDL_BUTTON_LMASK)) {
                app->view.yaw =
                    fmaxf(-0.88f, fminf(0.88f, app->view.yaw + 0.007f * event.motion.xrel));
                app->view.tilt =
                    fmaxf(0.24f, fminf(1.52f, app->view.tilt + 0.006f * event.motion.yrel));
            }
            break;
        case SDL_EVENT_MOUSE_WHEEL: {
            int width, height;
            SDL_GetWindowSize(window, &width, &height);
            if (waterfall_hit_test(&app->view, width, height, event.wheel.mouse_x,
                                   event.wheel.mouse_y)
                    .control == WATERFALL_ORBIT) {
                app->view.zoom = fmaxf(0.65f, fminf(1.24f, app->view.zoom + 0.06f * event.wheel.y));
            }
            break;
        }
        case SDL_EVENT_WINDOW_MOUSE_LEAVE:
            app->view.pointer_x = -1;
            app->view.pointer_y = -1;
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            app->dragging = false;
            app->view.ratio_dragging = false;
            app->view.color_dragging = WATERFALL_NONE;
            break;
        case SDL_EVENT_AUDIO_DEVICE_REMOVED:
            if (event.adevice.recording && app->microphone != NULL &&
                event.adevice.which == SDL_GetAudioStreamDevice(app->microphone)) {
                fprintf(stderr, "Microphone disconnected.\n");
                SDL_DestroyAudioStream(app->microphone);
                app->microphone = NULL;
                app->running = false;
            }
            break;
        default:
            break;
        }
    }
}

static SDL_GLContext create_window(SDL_Window **window)
{
    const int sample_counts[] = {4, 2, 0};
    for (size_t i = 0; i < sizeof(sample_counts) / sizeof(*sample_counts); ++i) {
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, sample_counts[i] != 0);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, sample_counts[i]);
        *window = SDL_CreateWindow("Freqsens", 1180, 760,
                                   SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE |
                                       SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
        if (*window == NULL) {
            continue;
        }

        SDL_GLContext context = SDL_GL_CreateContext(*window);
        if (context != NULL) {
            SDL_SetWindowPosition(*window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
            SDL_ShowWindow(*window);
            return context;
        }
        SDL_DestroyWindow(*window);
        *window = NULL;
    }
    return NULL;
}

int main(int argc, char **argv)
{
    if (argc > 1 && !(argc == 2 && strcmp(argv[1], "--mic") == 0)) {
        bool help = argc == 2 && strcmp(argv[1], "--help") == 0;
        fprintf(help ? stdout : stderr,
                "Usage: %s [--mic]\nCaptures the default microphone on startup.\n", argv[0]);
        return help ? 0 : 2;
    }
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "Cannot initialize video: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

    SDL_Window *window = NULL;
    SDL_GLContext context = create_window(&window);
    if (context == NULL) {
        fprintf(stderr, "Cannot open an OpenGL ES 2.0 window: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetWindowMinimumSize(window, 680, 460);
    SDL_GL_SetSwapInterval(1);

    application app = {
        .model = spectrogram_create(sample_rate, initial_view.steps_per_semitone,
                                    initial_view.cutoff_ratio, initial_view.filter_order),
        .view = initial_view,
        .font_path = bundled_font_path(),
        .running = true,
    };
    if (app.model != NULL && app.font_path != NULL) {
        app.graphics = waterfall_create(spectrogram_channels(app.model), app.font_path);
    }
    int status = 0;
    if (app.graphics == NULL) {
        fprintf(stderr, "Cannot initialize the spectrogram.\n");
        status = 1;
    } else {
        app.microphone = start_microphone();
        double ticks_per_second = (double)SDL_GetPerformanceFrequency();
        while (app.running && app.microphone != NULL) {
            handle_events(&app, window);
            if (!app.running) {
                break;
            }
            Uint64 now = SDL_GetPerformanceCounter();
            if (!update_audio(&app)) {
                fprintf(stderr, "Cannot read microphone audio: %s\n", SDL_GetError());
                status = 1;
                break;
            }
            int width, height, pixel_width, pixel_height;
            SDL_GetWindowSize(window, &width, &height);
            SDL_GetWindowSizeInPixels(window, &pixel_width, &pixel_height);
            waterfall_draw(app.graphics, app.model, &app.view, width, height, pixel_width,
                           pixel_height);
            SDL_GL_SwapWindow(window);
            double frame_ms =
                1000.0 * (double)(SDL_GetPerformanceCounter() - now) / ticks_per_second;
            if (frame_ms < 1000.0 / 60.0) {
                SDL_Delay((Uint32)(1000.0 / 60.0 - frame_ms));
            }
        }
        if (app.microphone == NULL) {
            status = 1;
        }
    }

    if (app.microphone != NULL) {
        SDL_DestroyAudioStream(app.microphone);
    }
    waterfall_destroy(app.graphics);
    free(app.font_path);
    spectrogram_destroy(app.model);
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return status;
}
