/* Convert generated Markdown to HTML and print a hash of it. ./bench [size] [variant] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "md4c-html.h"

static unsigned long hash, bytes;

static void sink(const MD_CHAR *text, MD_SIZE size, void *data) {
    MD_SIZE k;
    (void)data;
    for (k = 0; k < size; k++) hash = (hash * 33 + (unsigned char)text[k]) & 0xffffffffUL;
    bytes += size;
}

int main(int argc, char **argv) {
    int n = argc > 1 ? atoi(argv[1]) : 8000, i;
    const char *variants = argc > 2 ? argv[2] : "a";
    for (; *variants; variants++) {
        const char *part = *variants == 'a' ? "www.xx.xx#(" : *variants == 'b' ? "http://xx.xx/?( " : *variants == 'c' ? "see www.xx.xx/a#b(c) and a@b.cc, *x*\n" : "- [y](z) http://q.rs/t_u?v=(w)&x# **b** `c`\n";
        char *text = malloc((size_t)n * strlen(part) + 16);
        size_t len = 0;
        for (i = 0; i < n; i++) {
            memcpy(text + len, part, strlen(part));
            len += strlen(part);
        }
        memcpy(text + len, "[x]()", 5);
        len += 5;
        hash = 5381;
        bytes = 0;
        if (md_html(text, (MD_SIZE)len, sink, NULL, MD_DIALECT_GITHUB, 0)) printf("error ");
        printf("%c %lu bytes, hash %08lx\n", *variants, bytes, hash);
        free(text);
    }
    return 0;
}
