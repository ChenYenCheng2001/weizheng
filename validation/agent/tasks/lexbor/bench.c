/* Normalize generated Unicode text and print a hash of the result. ./bench [size] [variant] */
#include <stdio.h>
#include <stdlib.h>
#include <lexbor/unicode/unicode.h>

static unsigned long hash, count;

static lxb_status_t sink(const lxb_codepoint_t *cps, size_t len, void *ctx) {
    size_t k;
    (void)ctx;
    for (k = 0; k < len; k++) hash = (hash * 33 + cps[k]) & 0xffffffffUL;
    count += (unsigned long)len;
    return LXB_STATUS_OK;
}

int main(int argc, char **argv) {
    static const lxb_codepoint_t marks[] = {0x0334, 0x05B0, 0x0E48, 0x0F72, 0x0327, 0x031B, 0x0316, 0x0317, 0x0301, 0x0300, 0x0315, 0x035D, 0x0345};
    static const lxb_codepoint_t text[] = {'a', 0x00E9, 0x1E69, 0xAC00, 0xFB01, 0x212B, 'z', 0x0344, 0x2126, 0x11, 0xD55C, 0x1100, 0x1161, 0x11A8};
    static const lxb_unicode_form_t forms[] = {LXB_UNICODE_NFC, LXB_UNICODE_NFD, LXB_UNICODE_NFKC, LXB_UNICODE_NFKD};
    int n = argc > 1 ? atoi(argv[1]) : 50000, i, f;
    const char *variants = argc > 2 ? argv[2] : "a";
    for (; *variants; variants++) {
        size_t len = 0;
        unsigned long state = 1;
        lxb_codepoint_t *cps = malloc(((size_t)n * 2 + 8) * sizeof(*cps));
        cps[len++] = 'x';
        for (i = 0; i < n; i++) {
            state = (state * 1103515245UL + 12345UL) & 0x7fffffffUL;
            if (*variants == 'a') { cps[len++] = 0x0301; cps[len++] = 0x0316; }
            else if (*variants == 'b') cps[len++] = text[(state >> 8) % (sizeof(text) / sizeof(*text))];
            else if (*variants == 'c') { cps[len++] = marks[(state >> 8) % (sizeof(marks) / sizeof(*marks))]; if (i % 40 == 39) cps[len++] = 'y'; }
            else { cps[len++] = marks[(state >> 8) % (sizeof(marks) / sizeof(*marks))]; if ((state >> 20) % 6 == 0) cps[len++] = text[(state >> 12) % (sizeof(text) / sizeof(*text))]; }
        }
        for (f = 0; f < (*variants == 'a' ? 1 : 4); f++) {
            lxb_unicode_normalizer_t *uc = lxb_unicode_normalizer_create();
            lxb_status_t st = lxb_unicode_normalizer_init(uc, forms[f]);
            hash = 5381;
            count = 0;
            if (st == LXB_STATUS_OK) st = lxb_unicode_normalize_cp(uc, cps, len, sink, NULL, true);
            printf("%c%d status %d, %lu code points, hash %08lx\n", *variants, f, (int)st, count, hash);
            lxb_unicode_normalizer_destroy(uc, true);
        }
        free(cps);
    }
    return 0;
}
