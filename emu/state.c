/* Format zapisu stanu dla lokalnej kompilacji, weryfikowany przed przywróceniem. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "state.h"

#define STATE_VERSION 1u
typedef struct { uint64_t version, image, length, checksum; } Header;

uint64_t state_hash(const void *data, size_t size, uint64_t hash)
{
    const unsigned char *p = data;
    for (size_t i = 0; i < size; i++) hash = (hash ^ p[i]) * UINT64_C(1099511628211);
    return hash;
}

static uint64_t length_of(const StateRegion *regions, size_t count)
{
    uint64_t length = 0;
    for (size_t i = 0; i < count; i++) length += regions[i].size;
    return length;
}

int state_save(const char *file, uint64_t image, const StateRegion *regions, size_t count)
{
    char tmp[4096];
    int length = snprintf(tmp, sizeof tmp, "%s.XXXXXX", file);
    if (length < 0 || (size_t)length >= sizeof tmp) return 0;
    int fd = mkstemp(tmp);
    if (fd < 0) return 0;
    FILE *f = fdopen(fd, "wb");
    if (!f) { close(fd); unlink(tmp); return 0; }
    Header header = { STATE_VERSION, image, length_of(regions, count), UINT64_C(14695981039346656037) };
    for (size_t i = 0; i < count; i++)
        header.checksum = state_hash(regions[i].data, regions[i].size, header.checksum);
    int ok = fwrite(&header, sizeof header, 1, f) == 1;
    for (size_t i = 0; ok && i < count; i++)
        ok = fwrite(regions[i].data, 1, regions[i].size, f) == regions[i].size;
    if (fclose(f)) ok = 0;
    if (ok && rename(tmp, file) == 0) return 1;
    unlink(tmp);
    return 0;
}

int state_load(const char *file, uint64_t image, const StateRegion *regions, size_t count)
{
    FILE *f = fopen(file, "rb");
    if (!f) return 0;
    Header header;
    uint64_t length = length_of(regions, count);
    int ok = fread(&header, sizeof header, 1, f) == 1 &&
             header.version == STATE_VERSION && header.image == image && header.length == length;
    unsigned char *data = ok ? malloc(length) : NULL;
    if (!data) ok = 0;
    if (ok) {
        ok = fread(data, 1, length, f) == length && fgetc(f) == EOF && !ferror(f) &&
             state_hash(data, length, UINT64_C(14695981039346656037)) == header.checksum;
    }
    fclose(f);
    if (ok) {
        size_t offset = 0;
        for (size_t i = 0; i < count; i++) {
            memcpy(regions[i].data, data + offset, regions[i].size);
            offset += regions[i].size;
        }
    }
    free(data);
    return ok;
}
