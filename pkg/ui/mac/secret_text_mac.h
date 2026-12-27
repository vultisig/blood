// Strings of words on the screen, and Core Text lines of them (macOS only): the strings made here are wiped when
// they are freed. What Core Text allocates for itself while it shapes is out of reach.
#pragma once
#include <CoreFoundation/CoreFoundation.h>
#include <malloc/malloc.h>
#include <stdlib.h>
#include <string.h>

static void *mac_wiped_alloc(CFIndex size, CFOptionFlags hint, void *info) {
    (void)hint; (void)info;
    return size > 0 ? malloc((size_t)size) : NULL;
}

static void mac_wiped_free(void *p, void *info) {
    (void)info;
    if (!p) return;
    memset(p, 0, malloc_size(p));
    __asm__ __volatile__("" : : "r"(p) : "memory");
    free(p);
}

static void *mac_wiped_realloc(void *p, CFIndex size, CFOptionFlags hint, void *info) {
    if (!p || size <= 0) return NULL;
    void *q = mac_wiped_alloc(size, hint, info);
    if (!q) return NULL;
    size_t had = malloc_size(p);
    memcpy(q, p, had < (size_t)size ? had : (size_t)size);
    mac_wiped_free(p, info);
    return q;
}

static inline void *mac_wiped_grow(void *p, size_t size) {
    return p ? mac_wiped_realloc(p, (CFIndex)size, 0u, NULL) : malloc(size);
}

// Never released: objects point at it. NULL, the default allocator, only when out of memory.
static CFAllocatorRef mac_wiped_allocator(void) {
    static CFAllocatorRef one;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        CFAllocatorContext c = { .allocate = mac_wiped_alloc, .reallocate = mac_wiped_realloc, .deallocate = mac_wiped_free };
        one = CFAllocatorCreate(NULL, &c);
    });
    return one;
}

// Both objects from the one allocator: with another, the attributed string would copy the text.
static inline CFStringRef mac_secret_string(const uint8_t *text, uint64_t len) {
    return CFStringCreateWithBytes(mac_wiped_allocator(), text, (CFIndex)len, kCFStringEncodingUTF8, false);
}

static inline CFAttributedStringRef mac_secret_attributed(CFStringRef str, CFDictionaryRef attrs) {
    return CFAttributedStringCreate(mac_wiped_allocator(), str, attrs);
}
