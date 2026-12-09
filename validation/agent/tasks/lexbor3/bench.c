/* Encode generated Unicode labels with Punycode, decode them again, normalize generated text, and print hashes of the
   results. ./bench [size] [variant] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <lexbor/punycode/punycode.h>
#include <lexbor/unicode/unicode.h>

static unsigned long hash, count;
static lxb_char_t *ascii;
static size_t ascii_len, ascii_cap;

static void mix(unsigned long v) { hash = (hash * 33 + v) & 0xffffffffUL; count++; }

static lxb_status_t keep(const lxb_char_t *data, size_t len, void *ctx, bool unchanged) {  /* the encoder's output, kept to decode it */
    size_t k;
    (void)ctx;
    if (ascii_len + len > ascii_cap) {
        ascii_cap = (ascii_len + len) * 2;
        ascii = realloc(ascii, ascii_cap);
    }
    memcpy(ascii + ascii_len, data, len);
    ascii_len += len;
    for (k = 0; k < len; k++) mix(data[k]);
    mix(unchanged);
    return LXB_STATUS_OK;
}

static lxb_status_t sink(const lxb_codepoint_t *cps, size_t len, void *ctx) {
    size_t k;
    (void)ctx;
    for (k = 0; k < len; k++) mix(cps[k]);
    return LXB_STATUS_OK;
}

#ifndef DECODE_PER
#define DECODE_PER 60 /* code points of the decoded label per 10 of the size */
#endif
#ifndef MARKS_PER
#define MARKS_PER 16  /* pairs of combining marks per 10 of the size */
#endif

/* the k-th of n code points of the decoded label: 64 values, in blocks */
static lxb_codepoint_t block(int k, int n, char variant, unsigned long *state) {
    *state = (*state * 1103515245UL + 12345UL) & 0x7fffffffUL;
    if (variant == 'a') return 0x4E00 + 63 - (lxb_codepoint_t)((long)k * 64 / n);              /* falling blocks */
    if (variant == 'b') return k % 3 == 0 ? (lxb_codepoint_t)('a' + k % 26) : 0x4E00 + (lxb_codepoint_t)((long)k * 64 / n);
    if (variant == 'c') return 0x00E0 + (lxb_codepoint_t)((*state >> 8) % 64);
    return 0x4E00 + (lxb_codepoint_t)((k * 7919) % 64);
}

/* the k-th of n code points of a label: distinct, from the CJK block and above it, in an order set by the variant */
static lxb_codepoint_t label(int k, int n, char variant, unsigned long *state) {
    *state = (*state * 1103515245UL + 12345UL) & 0x7fffffffUL;
    if (variant == 'a') return 0x4E00 + (lxb_codepoint_t)(n - 1 - k);                     /* falling: each one goes in at the front */
    if (variant == 'b') return k % 3 == 0 ? (lxb_codepoint_t)('a' + k % 26) : 0x4E00 + (lxb_codepoint_t)k; /* rising, with ASCII */
    if (variant == 'c') return 0x00E0 + (lxb_codepoint_t)((*state >> 8) % 64);           /* a few code points, repeated */
    return 0x4E00 + (lxb_codepoint_t)((k * 7919) % (n > 0 ? n : 1));                        /* a fixed shuffle */
}

int main(int argc, char **argv) {
    static const lxb_unicode_form_t forms[] = {LXB_UNICODE_NFC, LXB_UNICODE_NFD, LXB_UNICODE_NFKC, LXB_UNICODE_NFKD};
    int n = argc > 1 ? atoi(argv[1]) : 20000, i, f;
    const char *variants = argc > 2 ? argv[2] : "a";
    for (; *variants; variants++) {
        char v = *variants;
        unsigned long state = 1;
        int labels = n, decoded = (int)((long)n * DECODE_PER / 10), marks = (int)((long)n * MARKS_PER / 10), most = labels;
        lxb_codepoint_t *cps;
        if (decoded > most) most = decoded;
        if (marks > most) most = marks;
        cps = malloc(((size_t)most * 3 + 8) * sizeof(*cps));
        lxb_status_t st;
        size_t len = 0;

        for (i = 0; i < labels; i++) cps[i] = label(i, labels, v, &state);
        hash = 5381, count = 0, ascii_len = 0;
        st = lxb_punycode_encode_cp(cps, (size_t)labels, keep, NULL);
        printf("%c encode status %d, %lu, hash %08lx\n", v, (int)st, count, hash);
        for (i = 0; i < decoded; i++) cps[i] = block(i, decoded, v, &state);
        hash = 5381, count = 0, ascii_len = 0;
        st = lxb_punycode_encode_cp(cps, (size_t)decoded, keep, NULL);
        hash = 5381, count = 0;
        if (st == LXB_STATUS_OK) st = lxb_punycode_decode_cb_cp(ascii, ascii_len, sink, NULL);
        printf("%c decode status %d, %lu, hash %08lx\n", v, (int)st, count, hash);

        cps[len++] = 'x';
        for (i = 0; i < marks; i++) {
            state = (state * 1103515245UL + 12345UL) & 0x7fffffffUL;
            if (v == 'a') { cps[len++] = 0x0301; cps[len++] = 0x0316; }
            else if (v == 'b') { cps[len++] = 0x0316; cps[len++] = 0x0301; if (i % 50 == 49) cps[len++] = 'y'; }
            else if (v == 'c') cps[len++] = 0x0300 + (lxb_codepoint_t)((state >> 8) % 0x70);
            else { cps[len++] = (state >> 9) % 2 ? 0x0345 : 0x0334; if ((state >> 20) % 9 == 0) cps[len++] = 0x00E9; }
        }
        for (f = 0; f < (v == 'a' ? 1 : 4); f++) {
            lxb_unicode_normalizer_t *uc = lxb_unicode_normalizer_create();
            st = lxb_unicode_normalizer_init(uc, forms[f]);
            hash = 5381, count = 0;
            if (st == LXB_STATUS_OK) st = lxb_unicode_normalize_cp(uc, cps, len, sink, NULL, true);
            printf("%c normalize %d status %d, %lu, hash %08lx\n", v, f, (int)st, count, hash);
            lxb_unicode_normalizer_destroy(uc, true);
        }
        free(cps);
    }
    free(ascii);
    return 0;
}
