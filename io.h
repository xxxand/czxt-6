#ifndef IO_H
#define IO_H

#define B 512  /* block size in bytes */
#define L 1024 /* number of logical blocks */

int read_block(int i, char* p);
int write_block(int i, char* p);

int save_disk(const char* path);
int load_disk(const char* path);
void clear_disk(void);

#endif
