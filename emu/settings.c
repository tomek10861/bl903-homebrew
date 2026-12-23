/* Ustawienia interfejsu hosta, zapisywane atomowo poza obrazem flash. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "frontend.h"

FrontendSettings settings = { 100, 100, 0 };
static const char *path;

void settings_init(void)
{
    path = getenv("U7_SETTINGS");
    FILE *f = path ? fopen(path, "r") : NULL;
    if (f) {
        char line[128];
        while (fgets(line, sizeof line, f)) {
            int value;
            if (sscanf(line, "volume=%d", &value) == 1 && value >= 0 && value <= 100) settings.volume = value;
            if (sscanf(line, "speed=%d", &value) == 1 && value >= 25 && value <= 400) settings.speed = value;
            if (sscanf(line, "fullscreen=%d", &value) == 1 && (value == 0 || value == 1)) settings.fullscreen = value;
        }
        fclose(f);
    }
    const char *volume = getenv("U7_VOLUME");
    if (volume) {
        char *end;
        long value = strtol(volume, &end, 10);
        if (volume != end && !*end && value >= 0 && value <= 100) settings.volume = value;
    }
}

void settings_save(void)
{
    if (!path) return;
    char tmp[4096];
    int length = snprintf(tmp, sizeof tmp, "%s.XXXXXX", path);
    if (length < 0 || (size_t)length >= sizeof tmp) return;
    int fd = mkstemp(tmp);
    if (fd < 0) { perror(path); return; }
    FILE *f = fdopen(fd, "w");
    if (!f) { close(fd); unlink(tmp); perror(path); return; }
    int ok = fprintf(f, "volume=%d\nspeed=%d\nfullscreen=%d\n",
                     settings.volume, settings.speed, settings.fullscreen) >= 0;
    if (fclose(f)) ok = 0;
    if (!ok || rename(tmp, path)) { perror(path); unlink(tmp); }
}
