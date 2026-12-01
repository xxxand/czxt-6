#include <stdio.h>
#include <string.h>

#include "io.h"

static char ldisk[L][B];

int read_block(int i, char *p)
{
    if (i < 0 || i >= L || p == NULL)
        return -1;
    memcpy(p, ldisk[i], B);
    return B;
}

int write_block(int i, char *p)
{
    if (i < 0 || i >= L || p == NULL)
        return -1;
    memcpy(ldisk[i], p, B);
    return B;
}

void clear_disk(void)
{
    memset(ldisk, 0, sizeof(ldisk));
}

int save_disk(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL)
        return -1;
    size_t n = fwrite(ldisk, 1, sizeof(ldisk), f);
    int rc = fclose(f);
    return (n == sizeof(ldisk) && rc == 0) ? 0 : -1;
}

int load_disk(const char *path)
{
    static char tmp[L][B];
    FILE *f = fopen(path, "rb");
    if (f == NULL)
        return -1;
    size_t n = fread(tmp, 1, sizeof(tmp), f);
    int extra = fgetc(f);
    fclose(f);
    if (n != sizeof(tmp) || extra != EOF)
        return -1;
    memcpy(ldisk, tmp, sizeof(ldisk));
    return 0;
}
