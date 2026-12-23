/* Wyjście LCD i wejście graczy przez SDL2. */
#include <SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "frontend.h"

static SDL_Window *win;
static SDL_Renderer *ren;
static SDL_Texture *tex;
static SDL_GameController *pads[2];
static int initialized;
uint32_t keys, keys2, ui_commands;

static void attach_pad(int index)
{
    if (!SDL_IsGameController(index)) return;
    SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(index);
    for (size_t i = 0; i < 2; i++)
        if (pads[i] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pads[i])) == id) return;
    for (size_t i = 0; i < 2; i++) {
        if (!pads[i]) {
            pads[i] = SDL_GameControllerOpen(index);
            return;
        }
    }
}

static void detach_pad(SDL_JoystickID id)
{
    for (size_t i = 0; i < 2; i++) {
        if (pads[i] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pads[i])) == id) {
            SDL_GameControllerClose(pads[i]);
            pads[i] = NULL;
            return;
        }
    }
}

static void init(void)
{
    if (initialized) return;
    initialized = 1;
    if (getenv("U7_NOSDL") || getenv("U7_NOVIDEO")) return;
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) < 0) {
        fprintf(stderr, "SDL wideo: %s\n", SDL_GetError());
        return;
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
    win = SDL_CreateWindow("U7 BL-903", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 960, 720,
                           SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!win) {
        fprintf(stderr, "SDL okno: %s\n", SDL_GetError());
        return;
    }
    SDL_SetWindowMinimumSize(win, 320, 240);
    ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED);
    if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    if (ren) {
        SDL_RenderSetLogicalSize(ren, 320, 240);
        SDL_RenderSetIntegerScale(ren, SDL_TRUE);
        tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, 320, 240);
    }
    if (!tex) fprintf(stderr, "SDL renderer: %s\n", SDL_GetError());
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) == 0) {
        for (int i = 0; i < SDL_NumJoysticks(); i++) attach_pad(i);
    }
    sdl_update_settings(0);
}

void sdl_update_settings(int paused)
{
    if (!win) return;
    unsigned mode = settings.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0;
    if ((SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN_DESKTOP) != mode &&
        SDL_SetWindowFullscreen(win, mode) < 0) {
        fprintf(stderr, "SDL pełny ekran: %s\n", SDL_GetError());
        settings.fullscreen = !settings.fullscreen;
    }
    char title[128];
    snprintf(title, sizeof title, "U7 BL-903  ·  %d%%  ·  dźwięk %d%%%s",
             settings.speed, settings.volume, paused ? "  ·  pauza" : "");
    SDL_SetWindowTitle(win, title);
}

void sdl_present(uint16_t (*screen)[320])
{
    init();
    if (!tex) return;
    SDL_UpdateTexture(tex, NULL, screen, 640);
    SDL_RenderClear(ren);
    SDL_RenderCopy(ren, tex, NULL, NULL);
    SDL_RenderPresent(ren);
}

static uint32_t command(SDL_Keycode k)
{
    switch (k) {
    case SDLK_p: return UI_PAUSE;
    case SDLK_F5: return UI_SAVE;
    case SDLK_F8: return UI_LOAD;
    case SDLK_F9: return UI_RESTART;
    case SDLK_F12: return UI_SCREENSHOT;
    case SDLK_LEFTBRACKET: return UI_SLOWER;
    case SDLK_RIGHTBRACKET: return UI_FASTER;
    case SDLK_MINUS: return UI_QUIETER;
    case SDLK_EQUALS: return UI_LOUDER;
    case SDLK_F11: return UI_FULLSCREEN;
    default: return 0;
    }
}

static uint32_t keyboard(void)
{
    if (SDL_GetKeyboardFocus() != win) return 0;
    const Uint8 *pressed = SDL_GetKeyboardState(NULL);
    return pressed[SDL_SCANCODE_UP] | pressed[SDL_SCANCODE_DOWN] << 1 |
           pressed[SDL_SCANCODE_LEFT] << 2 | pressed[SDL_SCANCODE_RIGHT] << 3 |
           pressed[SDL_SCANCODE_Z] << 4 | pressed[SDL_SCANCODE_X] << 5 |
           pressed[SDL_SCANCODE_RETURN] << 6 |
           (pressed[SDL_SCANCODE_RSHIFT] | pressed[SDL_SCANCODE_SPACE]) << 7 |
           pressed[SDL_SCANCODE_F1] << 8 | pressed[SDL_SCANCODE_F2] << 9;
}

static uint32_t controller(SDL_GameController *pad)
{
    if (!pad) return 0;
    Sint16 x = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
    Sint16 y = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
    return (y < -16000 || SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_UP)) |
           (y > 16000 || SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN)) << 1 |
           (x < -16000 || SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT)) << 2 |
           (x > 16000 || SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) << 3 |
           SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_A) << 4 |
           SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_B) << 5 |
           SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_START) << 6 |
           SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK) << 7 |
           SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_GUIDE) << 8 |
           SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_LEFTSHOULDER) << 9;
}

/* Skrypt testowy: po jednym przedziale [początek, koniec) w ms i masce na wiersz. */
static uint32_t scripted_keys(const char *path, uint64_t ms)
{
    static struct { unsigned start, end, mask; } events[256];
    static size_t count, next;
    static int loaded;
    if (!loaded) {
        loaded = 1;
        FILE *file = fopen(path, "r");
        if (!file) { perror(path); exit(1); }
        char line[128];
        while (fgets(line, sizeof line, file)) {
            unsigned start, end, mask;
            char extra;
            if (sscanf(line, "%u %u %u %c", &start, &end, &mask, &extra) != 3 ||
                start >= end || mask > (UI_FULLSCREEN * 2 - 1) || count == sizeof events / sizeof events[0] ||
                (count && start < events[count - 1].end)) {
                fprintf(stderr, "Niepoprawny przedział wejścia: %s", line);
                exit(1);
            }
            events[count].start = start;
            events[count].end = end;
            events[count++].mask = mask;
        }
        int error = ferror(file);
        fclose(file);
        if (error) { perror(path); exit(1); }
    }
    while (next < count && ms >= events[next].end) next++;
    return next < count && ms >= events[next].start ? events[next].mask : 0;
}


int sdl_poll(void)
{
    init();
    if (!win) {
        extern uint64_t input_cycles;
        static uint32_t prior_commands;
        const char *input = getenv("U7_INPUT"), *pulse = getenv("U7_KEYS");
        uint32_t mask = input ? scripted_keys(input, input_cycles / 240000) :
            pulse && ((input_cycles / 60000000) & 1) ? strtoul(pulse, NULL, 0) : 0;
        keys = mask & (UI_PAUSE - 1);
        uint32_t commands = mask & ~(UI_PAUSE - 1);
        ui_commands |= commands & ~prior_commands;
        prior_commands = commands;
        return 0;
    }
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) return 1;
        if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            if (e.key.keysym.sym == SDLK_ESCAPE) return 1;
            ui_commands |= command(e.key.keysym.sym);
        }
        if (e.type == SDL_CONTROLLERDEVICEADDED) attach_pad(e.cdevice.which);
        if (e.type == SDL_CONTROLLERDEVICEREMOVED) detach_pad(e.cdevice.which);
    }
    keys = keyboard() | controller(pads[0]);
    keys2 = controller(pads[1]);
    return 0;
}

uint32_t adkey_read(uint32_t address) { (void)address; return 0xfff; }
