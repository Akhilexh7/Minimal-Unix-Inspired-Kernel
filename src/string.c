#include "string.h"

void *memset(void *dest, int value, size_t count)
{
    uint8_t *ptr = (uint8_t *)dest;
    uint8_t byte = (uint8_t)value;

    while (count--)
        *ptr++ = byte;

    return dest;
}

void *memcpy(void *dest, const void *src, size_t count)
{
    uint8_t *d = (uint8_t *)dest;
    const uint8_t *s = (const uint8_t *)src;

    while (count--)
        *d++ = *s++;

    return dest;
}

/* Handles overlapping memory regions safely by copying backwards if dest > src */
void *memmove(void *dest, const void *src, size_t count)
{
    uint8_t *d = (uint8_t *)dest;
    const uint8_t *s = (const uint8_t *)src;

    if (d == s || count == 0)
        return dest;

    if (d < s) {
        while (count--)
            *d++ = *s++;
    } else {
        d += count;
        s += count;
        while (count--)
            *--d = *--s;
    }

    return dest;
}

int memcmp(const void *lhs, const void *rhs, size_t count)
{
    const uint8_t *a = (const uint8_t *)lhs;
    const uint8_t *b = (const uint8_t *)rhs;

    while (count--) {
        if (*a != *b)
            return (int)*a - (int)*b;
        a++;
        b++;
    }

    return 0;
}

size_t strlen(const char *str)
{
    size_t len = 0;
    while (str[len])
        len++;
    return len;
}

int strcmp(const char *lhs, const char *rhs)
{
    while (*lhs && (*lhs == *rhs)) {
        lhs++;
        rhs++;
    }
    return (int)(uint8_t)*lhs - (int)(uint8_t)*rhs;
}

int strncmp(const char *lhs, const char *rhs, size_t count)
{
    while (count && *lhs && (*lhs == *rhs)) {
        lhs++;
        rhs++;
        count--;
    }
    if (count == 0)
        return 0;
    return (int)(uint8_t)*lhs - (int)(uint8_t)*rhs;
}

char *strcpy(char *dest, const char *src)
{
    char *result = dest;
    while ((*dest++ = *src++))
        ;
    return result;
}

char *strncpy(char *dest, const char *src, size_t count)
{
    char *result = dest;
    while (count && *src) {
        *dest++ = *src++;
        count--;
    }
    while (count--) {
        *dest++ = '\0';
    }
    return result;
}
