#include "client_utils.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>

int parse_size_t(const char* str, size_t* ret) {
    if (str == NULL || *str == '\0' || str[0] == '-') {
        return -2;
    }

    char* end = NULL;

    errno = 0;
    unsigned long long value = strtoull(str, &end, 10);
    if (errno != 0 || end == str || *end != '\0' || value > SIZE_MAX) {
        return -2;
    }
    *ret = (size_t) value;
    return 0;
}
