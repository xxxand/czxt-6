#ifndef FS_H
#define FS_H

#include "io.h"

#define MAX_BLOCKS 3                          /* data blocks per file */
#define DESC_BLOCKS 3                         /* blocks holding descriptors */
#define BITMAP_BLOCKS (((L / 8) + B - 1) / B) /* blocks holding the bitmap */
#define K (BITMAP_BLOCKS + DESC_BLOCKS)       /* reserved blocks */
#define DESC_SIZE ((int)sizeof(int) * (1 + MAX_BLOCKS))
#define DESC_PER_BLOCK (B / DESC_SIZE)
#define NUM_DESC (DESC_BLOCKS * DESC_PER_BLOCK)
#define MAX_FILE_SIZE (MAX_BLOCKS * B)

#define NAME_MAX_LEN 11 /* file name length, excluding the terminator */
#define OFT_SIZE 16     /* open file table entries */

enum {
    FS_OK = 0,
    ERR_EXISTS = -1,
    ERR_NOT_FOUND = -2,
    ERR_NO_DESC = -3,
    ERR_DIR_FULL = -4,
    ERR_DISK_FULL = -5,
    ERR_BUSY = -6,
    ERR_OFT_FULL = -7,
    ERR_BAD_INDEX = -8,
    ERR_BAD_NAME = -9,
    ERR_RANGE = -10,
    ERR_IO = -11,
    ERR_ALREADY_OPEN = -12
};

struct fs_dirinfo {
    char name[NAME_MAX_LEN + 1];
    int length;
};

void fs_format(void);
int fs_save(const char* path);
int fs_load(const char* path);

int fs_create(const char* name);
int fs_destroy(const char* name);
int fs_open(const char* name);
int fs_close(int index);
int fs_read(int index, char* mem_area, int count);
int fs_write(int index, const char* mem_area, int count);
int fs_lseek(int index, int pos);
int fs_directory(struct fs_dirinfo* out, int max);

const char* fs_strerror(int err);

#endif
