#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef uint64_t (*scoped_fn)(uint8_t *, size_t, uint64_t);
typedef uint64_t (*nested_fn)(uint8_t *, size_t, uint8_t *, size_t, uint8_t *, size_t, uint64_t);
typedef uint64_t (*secret_fn)(uint64_t *, size_t, uint64_t);
typedef uint64_t (*linked_fn)(void);
typedef int32_t (*code_fn)(void);
static scoped_fn scoped; static nested_fn nested; static secret_fn secret; static linked_fn linked; static code_fn code;
static int all(const volatile uint8_t *p, size_t n, uint8_t v) { for (size_t i = 0; i < n; i++) if (p[i] != v) return 0; return 1; }
int main(int argc, char **argv) {
  void *h = argc < 2 ? 0 : dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  if (!h) { fprintf(stderr, "dlopen: %s\n", dlerror()); return 2; }
  scoped = (scoped_fn)dlsym(h, "tw_scoped"); nested = (nested_fn)dlsym(h, "tw_nested");
  secret = (secret_fn)dlsym(h, "tw_secret"); linked = (linked_fn)dlsym(h, "tw_linked");
  code = (code_fn)dlsym(h, "blood_last_trap_code");
  if (!scoped || !nested || !secret || !linked || !code) return 3;
  uint8_t a[32], b[32], c[32];
  memset(a, 1, 32);
  if (scoped(a, 32, 2) != 3 || code() != 0) return 10;
  printf("scoped ok: a all A5=%d linked=%llu\n", all(a, 32, 0xA5), (unsigned long long)linked());
  memset(a, 1, 32);
  uint64_t r = scoped(a, 32, 9);
  printf("scoped trap: r=%llu code=%d a zero=%d a A5=%d linked=%llu\n", (unsigned long long)r, code(), all(a, 32, 0), all(a, 32, 0xA5), (unsigned long long)linked());
  r = nested(a, 32, b, 32, c, 32, 9);
  printf("nested trap: r=%llu code=%d outer zero=%d inner zero=%d done 11=%d linked=%llu\n", (unsigned long long)r, code(), all(a, 32, 0), all(b, 32, 0), all(c, 32, 0x11), (unsigned long long)linked());
  uint64_t at[1] = {0};
  r = secret(at, 1, 1);
  printf("secret ok: r=%llu code=%d linked=%llu\n", (unsigned long long)r, code(), (unsigned long long)linked());
  at[0] = 0;
  r = secret(at, 1, 9);
  int c2 = code();
  const volatile uint8_t *slot = (const volatile uint8_t *)(uintptr_t)at[0];
  printf("secret trap: r=%llu code=%d slot=%p zero=%d 5A=%d linked=%llu\n", (unsigned long long)r, c2, (void *)slot, all(slot, 32, 0), all(slot, 32, 0x5A), (unsigned long long)linked());
  return 0;
}
