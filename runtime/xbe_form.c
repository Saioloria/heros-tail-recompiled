#include "xbe_form.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "sha256.h"

enum { BASE = 0x104, CERTIFICATE = 0x118, HEADERS = 0x180, NAME = 0x0C, NAME_LENGTH = 40, MEDIA = 0x9C };

/* The places tools are known to change: the game's name in the certificate, the same on both discs,
 * which kinds of disc it allows, and the branch behind this call. */
static const char name[NAME_LENGTH] = "Spyro A Hero's Tail";
static const uint8_t media[] = { 0x02, 0x02, 0, 0 };
static const uint8_t before_branch[] = { 0xE8, 0xCA, 0xFD, 0xFF, 0xFF, 0x85, 0xC0 };
enum { BRANCH = sizeof before_branch, UNTOUCHED = 0x7D, IN_COPIES = 0xEB };

static uint32_t word(const uint8_t *at)
{
    return (uint32_t)at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

void xbe_known_hash(const void *xbe, size_t size, char out[65])
{
    uint8_t *data = size < HEADERS || memcmp(xbe, "XBEH", 4) ? NULL : malloc(size), *at = data;

    if (!data) {
        sha256_hex(xbe, size, out);
        return;
    }
    memcpy(data, xbe, size);
    const size_t certificate = word(data + CERTIFICATE) - word(data + BASE);
    if (certificate + MEDIA <= size - sizeof media) {
        for (size_t i = 0; i < NAME_LENGTH; i++) {
            data[certificate + NAME + 2 * i] = (uint8_t)name[i];
            data[certificate + NAME + 2 * i + 1] = 0;
        }
        memcpy(data + certificate + MEDIA, media, sizeof media);
    }
    while ((at = memchr(at, before_branch[0], (size_t)(data + size - at))) != NULL
           && (size_t)(data + size - at) > BRANCH) {
        if (at[BRANCH] == UNTOUCHED && !memcmp(at, before_branch, BRANCH))
            at[BRANCH] = IN_COPIES;
        at++;
    }
    sha256_hex(data, size, out);
    free(data);
}
