#include <stddef.h>
#include <stdint.h>
/* Tells the host where a slice lives: Blood passes (ptr, len), C writes the address out. */
void tw_note(const uint8_t *p, size_t n, uint64_t *out, size_t out_n) { (void)n; if (out_n) out[0] = (uint64_t)(uintptr_t)p; }
