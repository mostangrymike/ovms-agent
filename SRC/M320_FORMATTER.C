/*
 * M320 formatter fixture.
 *
 * Appends a marker to the file named by the single argument. Returns failure
 * when the file already contains M320_FORMAT_FAIL so the caller can prove a
 * formatter failure leaves the written file in place.
 */
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    FILE *file;
    char text[1024];
    size_t used;
    int failed;

    if (argc < 2 || argv[1] == NULL) {
        return 3;
    }

    used = 0U;
    text[0] = '\0';
    file = fopen(argv[1], "r");
    if (file != NULL) {
        while (used + 1U < sizeof(text) &&
               fgets(text + used, (int)(sizeof(text) - used), file) != NULL) {
            used = strlen(text);
        }
        (void)fclose(file);
    }

    failed = strstr(text, "M320_FORMAT_FAIL") != NULL;

    file = fopen(argv[1], "a");
    if (file == NULL) {
        return 3;
    }

    (void)fputs("formatted by M320 fixture\n", file);
    if (fclose(file) != 0) {
        return 3;
    }

    return failed ? 2 : 1;
}
