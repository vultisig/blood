#pragma once

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "../../ui_host_abi.h"

// The activity owns the pixels, not the swapchain. Only its event thread accesses
// this table. Bound both the number of IDs and the renderer's packed copy, which is
// one for all frame slots: three photos of 2048 by 2048 and what stands around them.
#define ANDROID_IMAGE_SLOTS UI_MAX_IMAGES
#define ANDROID_IMAGE_BYTES (64u * 1024u * 1024u)

typedef struct AndroidImage {
    uint8_t *rgba;
    uint32_t width, height;
} AndroidImage;

typedef struct AndroidImages {
    AndroidImage slots[ANDROID_IMAGE_SLOTS];
    uint32_t bytes;
    uint64_t generation;
} AndroidImages;

static inline uint32_t android_image_bytes(AndroidImage image) {
    return image.width * image.height * 4u;
}

// A picture may be a person's secret: nothing of it stays behind.
static inline void android_image_forget(AndroidImage *slot) {
    if (slot->rgba) {
        memset(slot->rgba, 0, android_image_bytes(*slot));
        __asm__ __volatile__("" : : "r"(slot->rgba) : "memory");
        free(slot->rgba);
    }
    *slot = (AndroidImage){0};
}

static inline uint32_t android_image_put(AndroidImages *images, uint64_t id,
    const uint8_t *rgba, uint64_t len, uint64_t w, uint64_t h) {
    if (!rgba || !w || !h || w > 16384 || h > 16384 || len != w * h * 4 || id > ANDROID_IMAGE_SLOTS) return 0;
    if (!id) {
        for (id = 1; id <= ANDROID_IMAGE_SLOTS; id++) {
            if (!images->slots[id - 1].rgba) break;
        }
        if (id > ANDROID_IMAGE_SLOTS) return 0;
    } else if (!images->slots[id - 1].rgba) return 0;
    AndroidImage *slot = &images->slots[id - 1];
    uint32_t other = images->bytes - android_image_bytes(*slot);
    if (len > ANDROID_IMAGE_BYTES - other) return 0;
    uint8_t *copy = malloc(len);
    if (!copy) return 0;
    memcpy(copy, rgba, len);
    android_image_forget(slot);
    *slot = (AndroidImage){ copy, (uint32_t)w, (uint32_t)h };
    images->bytes = other + (uint32_t)len;
    images->generation++;
    return (uint32_t)id;
}

static inline uint64_t android_image_release(AndroidImages *images, uint64_t id) {
    if (!id || id > ANDROID_IMAGE_SLOTS) return 0;
    AndroidImage *slot = &images->slots[id - 1];
    if (!slot->rgba) return 0;
    images->bytes -= android_image_bytes(*slot);
    android_image_forget(slot);
    images->generation++;
    return 1;
}
