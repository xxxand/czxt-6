#ifndef IO_H
#define IO_H

#define B 512  /* 块大小（字节） */
#define L 1024 /* 逻辑块数量 */

int read_block(int i, char* p);
int write_block(int i, char* p);

int save_disk(const char* path);
int load_disk(const char* path);
void clear_disk(void);

#endif
