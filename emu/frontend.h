#ifndef FRONTEND_H
#define FRONTEND_H

#include <stdint.h>
#include <stdio.h>

enum {
    UI_PAUSE = 1u << 10, UI_SAVE = 1u << 11, UI_LOAD = 1u << 12,
    UI_RESTART = 1u << 13, UI_SCREENSHOT = 1u << 14,
    UI_SLOWER = 1u << 15, UI_FASTER = 1u << 16,
    UI_QUIETER = 1u << 17, UI_LOUDER = 1u << 18, UI_FULLSCREEN = 1u << 19
};
typedef struct { int volume, speed, fullscreen; } FrontendSettings;
extern FrontendSettings settings;
extern uint32_t ui_commands;
extern uint32_t keys, keys2;

void settings_init(void);
void settings_save(void);
int sdl_poll(void);
void sdl_present(uint16_t (*screen)[320]);
void sdl_update_settings(int paused);

#endif
