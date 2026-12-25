#include "stackprobe.h"
int64_t vf_commit(const uint8_t *secret, uint64_t secret_len, const uint8_t *random, uint64_t random_len, uint8_t *nonces, uint64_t nonces_len, uint8_t *commitment, uint64_t commitment_len);
static uint8_t secret[32], rnd[64], nonces[64], commitment[64];
static probe_result r_hiding, r_binding; static int64_t rc;
static void *thr(void *arg) {
    volatile uint64_t mark = 0;
    rc = vf_commit(secret, 32, rnd, 64, nonces, 64, commitment, 64);
    PROBE_SCAN(r_hiding, &mark, nonces, 32);
    PROBE_SCAN(r_binding, &mark, (nonces + 32), 32);
    return 0;
}
int main(void) {
    for (int i = 0; i < 32; i++) secret[i] = (uint8_t)(i * 7 + 1);
    secret[31] &= 0x0f;
    for (int i = 0; i < 64; i++) rnd[i] = (uint8_t)(i * 13 + 5);
    if (run_on_probe_stack(thr, 0)) return 2;
    printf("vf_commit rc=%lld stack touched=%zu bytes, non-zero bytes left=%zu\n", (long long)rc, r_hiding.touched, r_hiding.nonzero_touched);
    printf("hiding nonce copies on dead stack: %zu (first %zu bytes below probe frame)\n", r_hiding.hits, r_hiding.first_off);
    printf("binding nonce copies on dead stack: %zu (first %zu bytes below probe frame)\n", r_binding.hits, r_binding.first_off);
    return (r_hiding.hits || r_binding.hits) ? 1 : 0;
}
