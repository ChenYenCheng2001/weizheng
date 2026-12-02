/* Build arrays item by item, print them and print a hash of the text. ./bench [size] [variant] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"

int main(int argc, char **argv) {
    int n = argc > 1 ? atoi(argv[1]) : 30000, i;
    const char *variants = argc > 2 ? argv[2] : "a";
    for (; *variants; variants++) {
        cJSON *a = cJSON_CreateArray();
        for (i = 0; i < n; i++) {
            if (*variants == 'a') cJSON_AddItemToArray(a, cJSON_CreateNumber(i));
            else if (*variants == 'b') cJSON_AddItemToArray(a, cJSON_CreateString("text"));
            else if (*variants == 'c') {
                cJSON *o = cJSON_CreateObject();
                cJSON_AddNumberToObject(o, "i", i);
                cJSON_AddStringToObject(o, "s", "x");
                cJSON_AddItemToArray(a, o);
                if (i % 7 == 3) cJSON_DeleteItemFromArray(a, i / 2);
            } else {
                cJSON_AddItemToArray(a, cJSON_CreateNumber(i));
                if (i % 5 == 0) cJSON_InsertItemInArray(a, i / 2, cJSON_CreateString("in"));
                if (i % 3 == 0) cJSON_DetachItemFromArray(a, 0);
            }
        }
        char *s = cJSON_PrintUnformatted(a);
        unsigned long h = 5381;
        size_t k;
        for (k = 0; s && s[k]; k++) h = h * 33 + (unsigned char)s[k];
        printf("%c %d items, %lu bytes, hash %08lx\n", *variants, cJSON_GetArraySize(a), (unsigned long)(s ? strlen(s) : 0), h & 0xffffffffUL);
        free(s);
        cJSON_Delete(a);
    }
    return 0;
}
