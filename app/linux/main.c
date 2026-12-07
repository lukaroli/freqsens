#include "spectrogram.h"
#include "view.h"

#include <SDL.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { sample_rate = 48000, audio_block = 1024 };

typedef struct {
    spectrogram *model;
    waterfall_view *graphics;
    waterfall_state view;
    SDL_AudioDeviceID microphone;
    uint64_t demo_sample;
    double demo_remainder;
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
};

static double pluck(double frequency, double age)
{
    static const double harmonics[] = {1.0, 0.46, 0.30, 0.20, 0.13, 0.08};
    double phase = 6.283185307179586 * frequency * age;
    double wave = 0.0;
    for (size_t harmonic = 0; harmonic < sizeof(harmonics) / sizeof(*harmonics); ++harmonic) {
        wave += harmonics[harmonic] * sin((double)(harmonic + 1) * phase);
    }
    return wave * fmin(1.0, age * 140.0) * exp(-4.3 * age);
}

static void generate_demo(application *app, size_t count)
{
    static const double melody[] = {
        220.0, 261.6256, 329.6276, 440.0, 392.0,    329.6276, 293.6648, 261.6256,
        196.0, 246.9417, 293.6648, 392.0, 349.2282, 293.6648, 246.9417, 220.0,
    };
    enum { beat_samples = 15360, phrase_notes = sizeof(melody) / sizeof(*melody) };
    float block[audio_block];
    while (count != 0) {
        size_t length = count < audio_block ? count : audio_block;
        for (size_t sample = 0; sample < length; ++sample, ++app->demo_sample) {
            uint64_t beat = app->demo_sample / beat_samples;
            size_t note = (size_t)(beat % phrase_notes);
            double age = (double)(app->demo_sample % beat_samples) / sample_rate;
            double bass_age = (double)(app->demo_sample % (4 * beat_samples)) / sample_rate;
            double previous =
                beat == 0 ? 0.0
                          : pluck(melody[(note + phrase_notes - 1) % phrase_notes], age + 0.32);
            block[sample] = (float)(0.44 * pluck(melody[note], age) + 0.32 * previous +
                                    0.25 * pluck(melody[note / 4 * 4] * 0.5, bass_age));
        }
        spectrogram_push(app->model, block, length);
        count -= length;
    }
}

static void start_demo(application *app)
{
    if (app->microphone != 0) {
        SDL_CloseAudioDevice(app->microphone);
        app->microphone = 0;
    }
    app->view.microphone = false;
    app->view.microphone_unavailable = false;
    app->demo_sample = 0;
    app->demo_remainder = 0.0;
    spectrogram_reset(app->model);
    generate_demo(app, (size_t)(sample_rate * (spectrogram_history_seconds(app->model) + 0.4)));
}

static void start_microphone(application *app)
{
    if (app->microphone != 0) {
        return;
    }
    if (SDL_WasInit(SDL_INIT_AUDIO) == 0 && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "Cannot initialize microphone audio: %s\n", SDL_GetError());
        app->view.microphone_unavailable = true;
        return;
    }

    SDL_AudioSpec desired = {
        .freq = sample_rate, .format = AUDIO_F32SYS, .channels = 1, .samples = 512};
    app->microphone = SDL_OpenAudioDevice(NULL, 1, &desired, NULL, 0);
    if (app->microphone == 0) {
        fprintf(stderr, "Cannot open the default microphone: %s\n", SDL_GetError());
        app->view.microphone_unavailable = true;
        return;
    }

    app->view.microphone = true;
    app->view.microphone_unavailable = false;
    spectrogram_reset(app->model);
    SDL_PauseAudioDevice(app->microphone, app->view.paused);
}

static void toggle_pause(application *app)
{
    app->view.paused = !app->view.paused;
    if (app->microphone != 0) {
        SDL_PauseAudioDevice(app->microphone, app->view.paused);
        SDL_ClearQueuedAudio(app->microphone);
    }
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
        app->view.settings_unavailable = true;
        return;
    }
    if (spectrogram_channels(model) != spectrogram_channels(app->model)) {
        waterfall_view *graphics = waterfall_create(spectrogram_channels(model));
        if (graphics == NULL) {
            spectrogram_destroy(model);
            app->view.settings_unavailable = true;
            return;
        }
        waterfall_destroy(app->graphics);
        app->graphics = graphics;
    }
    spectrogram_destroy(app->model);
    app->model = model;
    app->view = next;
    app->view.settings_unavailable = false;
}

static void apply_action(application *app, waterfall_action action)
{
    waterfall_state next = app->view;
    switch (action.control) {
    case WATERFALL_ORBIT:
        app->dragging = true;
        break;
    case WATERFALL_OPTIONS:
        app->view.options_open = !app->view.options_open;
        break;
    case WATERFALL_PAUSE:
        toggle_pause(app);
        break;
    case WATERFALL_SOURCE:
        if (action.value == 1) {
            start_microphone(app);
        } else if (app->view.microphone || app->view.microphone_unavailable) {
            start_demo(app);
        }
        break;
    case WATERFALL_DENSITY:
        next.steps_per_semitone = (size_t)action.value;
        apply_filter_settings(app, next);
        break;
    case WATERFALL_RATIO:
        next.cutoff_ratio = action.value;
        apply_filter_settings(app, next);
        break;
    case WATERFALL_ORDER:
        next.filter_order = (unsigned int)action.value;
        apply_filter_settings(app, next);
        break;
    case WATERFALL_PALETTE:
        app->view.palette = (waterfall_palette)action.value;
        break;
    case WATERFALL_NONE:
        break;
    }
}

static void update_audio(application *app, double elapsed)
{
    if (app->view.paused) {
        return;
    }
    if (app->microphone == 0) {
        double samples = fmin(elapsed, 0.12) * sample_rate + app->demo_remainder;
        size_t whole = (size_t)samples;
        app->demo_remainder = samples - (double)whole;
        generate_demo(app, whole);
        return;
    }

    // Bound the lag and queue size if the window was suspended or the CPU stalled.
    Uint32 available = SDL_GetQueuedAudioSize(app->microphone);
    if (available > sample_rate * sizeof(float) / 4) {
        SDL_ClearQueuedAudio(app->microphone);
        spectrogram_reset(app->model);
        return;
    }
    float samples[audio_block];
    while (available != 0) {
        Uint32 request = available < sizeof(samples) ? available : sizeof(samples);
        Uint32 received = SDL_DequeueAudio(app->microphone, samples, request);
        if (received == 0) {
            break;
        }
        spectrogram_push(app->model, samples, received / sizeof(*samples));
        available -= received;
    }
}

static void handle_events(application *app, SDL_Window *window)
{
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
        case SDL_QUIT:
            app->running = false;
            break;
        case SDL_KEYDOWN:
            if (event.key.repeat) {
                break;
            }
            switch (event.key.keysym.sym) {
            case SDLK_ESCAPE:
                app->running = false;
                break;
            case SDLK_m:
                start_microphone(app);
                break;
            case SDLK_d:
                start_demo(app);
                break;
            case SDLK_SPACE:
                toggle_pause(app);
                break;
            case SDLK_r:
                app->view.yaw = initial_view.yaw;
                app->view.tilt = initial_view.tilt;
                app->view.zoom = initial_view.zoom;
                break;
            case SDLK_o:
                app->view.options_open = !app->view.options_open;
                break;
            default:
                break;
            }
            break;
        case SDL_MOUSEBUTTONDOWN:
            if (event.button.button == SDL_BUTTON_LEFT) {
                int width, height;
                SDL_GetWindowSize(window, &width, &height);
                apply_action(app, waterfall_hit_test(&app->view, width, height, event.button.x,
                                                     event.button.y));
            }
            break;
        case SDL_MOUSEBUTTONUP:
            if (event.button.button == SDL_BUTTON_LEFT) {
                app->dragging = false;
            }
            break;
        case SDL_MOUSEMOTION:
            if (app->dragging && (event.motion.state & SDL_BUTTON_LMASK)) {
                app->view.yaw =
                    fmaxf(-0.88f, fminf(0.88f, app->view.yaw + 0.007f * event.motion.xrel));
                app->view.tilt =
                    fmaxf(0.24f, fminf(1.52f, app->view.tilt + 0.006f * event.motion.yrel));
            }
            break;
        case SDL_MOUSEWHEEL: {
            int width, height, x, y;
            SDL_GetWindowSize(window, &width, &height);
            SDL_GetMouseState(&x, &y);
            if (waterfall_hit_test(&app->view, width, height, x, y).control == WATERFALL_ORBIT) {
                app->view.zoom = fmaxf(0.65f, fminf(1.24f, app->view.zoom + 0.06f * event.wheel.y));
            }
            break;
        }
        case SDL_AUDIODEVICEREMOVED:
            if (event.adevice.iscapture && event.adevice.which == app->microphone) {
                start_demo(app);
                app->view.microphone_unavailable = true;
            }
            break;
        default:
            break;
        }
    }
}

int main(int argc, char **argv)
{
    bool use_microphone = false;
    if (argc > 1) {
        if (argc == 2 && strcmp(argv[1], "--mic") == 0) {
            use_microphone = true;
        } else {
            bool help = argc == 2 && strcmp(argv[1], "--help") == 0;
            fprintf(help ? stdout : stderr, "Usage: %s [--mic]\n", argv[0]);
            return help ? 0 : 2;
        }
    }
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "Cannot initialize video: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

    SDL_Window *window =
        SDL_CreateWindow("Freqsens", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1180, 760,
                         SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    SDL_GLContext context = window == NULL ? NULL : SDL_GL_CreateContext(window);
    if (context == NULL) {
        fprintf(stderr, "Cannot open an OpenGL ES 2.0 window: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    SDL_SetWindowMinimumSize(window, 680, 460);
    SDL_GL_SetSwapInterval(1);

    application app = {
        .model = spectrogram_create(sample_rate, initial_view.steps_per_semitone,
                                    initial_view.cutoff_ratio, initial_view.filter_order),
        .view = initial_view,
        .running = true,
    };
    if (app.model != NULL) {
        app.graphics = waterfall_create(spectrogram_channels(app.model));
    }
    int status = 0;
    if (app.graphics == NULL) {
        fprintf(stderr, "Cannot initialize the spectrogram.\n");
        status = 1;
    } else {
        start_demo(&app);
        if (use_microphone) {
            start_microphone(&app);
        }
        Uint64 previous = SDL_GetPerformanceCounter();
        double ticks_per_second = (double)SDL_GetPerformanceFrequency();
        while (app.running) {
            handle_events(&app, window);
            if (!app.running) {
                break;
            }
            Uint64 now = SDL_GetPerformanceCounter();
            update_audio(&app, (double)(now - previous) / ticks_per_second);
            previous = now;
            int width, height, pixel_width, pixel_height;
            SDL_GetWindowSize(window, &width, &height);
            SDL_GL_GetDrawableSize(window, &pixel_width, &pixel_height);
            waterfall_draw(app.graphics, app.model, &app.view, width, height, pixel_width,
                           pixel_height);
            SDL_GL_SwapWindow(window);
            double frame_ms =
                1000.0 * (double)(SDL_GetPerformanceCounter() - now) / ticks_per_second;
            if (frame_ms < 1000.0 / 60.0) {
                SDL_Delay((Uint32)(1000.0 / 60.0 - frame_ms));
            }
        }
    }

    if (app.microphone != 0) {
        SDL_CloseAudioDevice(app.microphone);
    }
    waterfall_destroy(app.graphics);
    spectrogram_destroy(app.model);
    SDL_GL_DeleteContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return status;
}
