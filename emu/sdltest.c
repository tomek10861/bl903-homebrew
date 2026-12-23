/* Sprawdzenie okna, mapowania kontrolerów SDL i klawiszy interfejsu. */
#include <assert.h>
#include <SDL.h>
#include "frontend.h"

uint64_t input_cycles;

int main(void)
{
    static uint16_t screen[240][320];
    /* Atrapa ekranu nie daje fokusu w starszym SDL (np. 2.26), a bez niego SDL pomija pady. */
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    sdl_present(screen);
    SDL_Window *window = NULL;
    SDL_Event shown;
    while (!window && SDL_PollEvent(&shown))
        if (shown.type == SDL_WINDOWEVENT) window = SDL_GetWindowFromID(shown.window.windowID);
    assert(window);
    SDL_Renderer *renderer = SDL_GetRenderer(window);
    assert(renderer && SDL_RenderGetIntegerScale(renderer));
    int w, h;
    SDL_RenderGetLogicalSize(renderer, &w, &h);
    assert(w == 320 && h == 240);

    int first = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, SDL_CONTROLLER_BUTTON_MAX, 0);
    int second = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, SDL_CONTROLLER_BUTTON_MAX, 0);
    assert(first >= 0 && second >= 0);
    assert(sdl_poll() == 0);
    SDL_Joystick *one = SDL_JoystickOpen(first), *two = SDL_JoystickOpen(second);
    assert(one && two);
    assert(SDL_JoystickSetVirtualButton(one, SDL_CONTROLLER_BUTTON_A, 1) == 0);
    assert(SDL_JoystickSetVirtualButton(two, SDL_CONTROLLER_BUTTON_B, 1) == 0);
    SDL_JoystickUpdate();
    assert(sdl_poll() == 0 && keys == 16 && keys2 == 32);
    assert(SDL_JoystickDetachVirtual(second) == 0);
    assert(sdl_poll() == 0 && keys2 == 0);
    SDL_JoystickClose(two);
    SDL_JoystickClose(one);

    SDL_Event event = { .type = SDL_KEYDOWN };
    event.key.keysym.sym = SDLK_p;
    assert(SDL_PushEvent(&event) == 1);
    assert(sdl_poll() == 0 && ui_commands == UI_PAUSE);
    ui_commands = 0;
    event.key.keysym.sym = SDLK_F11;
    assert(SDL_PushEvent(&event) == 1);
    assert(sdl_poll() == 0 && ui_commands == UI_FULLSCREEN);
    settings.fullscreen = 1;
    sdl_update_settings(0);
    assert(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN);
    return 0;
}
