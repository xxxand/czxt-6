#include <string.h>

#include "fs.h"

/* On-disk file descriptor. len == -1 marks a free descriptor. */
struct desc {
    int len;
    int blk[MAX_BLOCKS]; /* 0 = not allocated (block 0 is always reserved) */
};

/* On-disk directory entry. */
struct dirent {
    char name[NAME_MAX_LEN + 1];
    int desc;
};

struct oft_entry {
    int in_use;
    int desc;
    int pos;
    int cur_lb; /* logical block held in buf, -1 if none */
    int dirty;
    char buf[B];
};

static struct oft_entry oft[OFT_SIZE];

/* ---------- bitmap ---------- */

static int bit_get(int blk)
{
    char buf[B];
    int b = (blk / 8) / B;
    read_block(b, buf);
    return (buf[(blk / 8) % B] >> (blk % 8)) & 1;
}

static void bit_set(int blk, int v)
{
    char buf[B];
    int b = (blk / 8) / B;
    read_block(b, buf);
    if (v)
        buf[(blk / 8) % B] |= (char)(1 << (blk % 8));
    else
        buf[(blk / 8) % B] &= (char)~(1 << (blk % 8));
    write_block(b, buf);
}

static int alloc_block(void)
{
    char zero[B];
    memset(zero, 0, B);
    for (int i = K; i < L; i++) {
        if (!bit_get(i)) {
            bit_set(i, 1);
            write_block(i, zero);
            return i;
        }
    }
    return -1;
}

static void free_block(int blk)
{
    if (blk >= K && blk < L)
        bit_set(blk, 0);
}

/* ---------- descriptors ---------- */

static void get_desc(int idx, struct desc *d)
{
    char buf[B];
    int b = BITMAP_BLOCKS + idx / DESC_PER_BLOCK;
    read_block(b, buf);
    memcpy(d, buf + (idx % DESC_PER_BLOCK) * DESC_SIZE, sizeof(*d));
}

static void put_desc(int idx, const struct desc *d)
{
    char buf[B];
    int b = BITMAP_BLOCKS + idx / DESC_PER_BLOCK;
    read_block(b, buf);
    memcpy(buf + (idx % DESC_PER_BLOCK) * DESC_SIZE, d, sizeof(*d));
    write_block(b, buf);
}

static void release_tail(struct desc *d)
{
    int used = (d->len + B - 1) / B;
    for (int i = used; i < MAX_BLOCKS; i++) {
        if (d->blk[i] != 0) {
            free_block(d->blk[i]);
            d->blk[i] = 0;
        }
    }
}

/* ---------- unbuffered access, used for the directory file ---------- */

static int raw_read(const struct desc *d, int pos, char *dst, int n)
{
    char buf[B];
    int done = 0;
    while (n > 0 && pos < d->len) {
        int lb = pos / B, off = pos % B;
        int chunk = B - off;
        if (chunk > n)
            chunk = n;
        if (chunk > d->len - pos)
            chunk = d->len - pos;
        read_block(d->blk[lb], buf);
        memcpy(dst + done, buf + off, chunk);
        pos += chunk;
        done += chunk;
        n -= chunk;
    }
    return done;
}

static int raw_write(struct desc *d, int pos, const char *src, int n)
{
    char buf[B];
    int done = 0;
    while (n > 0) {
        int lb = pos / B, off = pos % B;
        int chunk = B - off;
        if (lb >= MAX_BLOCKS)
            break;
        if (chunk > n)
            chunk = n;
        if (d->blk[lb] == 0) {
            int nb = alloc_block();
            if (nb < 0)
                break;
            d->blk[lb] = nb;
        }
        read_block(d->blk[lb], buf);
        memcpy(buf + off, src + done, chunk);
        write_block(d->blk[lb], buf);
        pos += chunk;
        done += chunk;
        n -= chunk;
        if (pos > d->len)
            d->len = pos;
    }
    return done;
}

/* ---------- directory ---------- */

static int dir_count(const struct desc *dir)
{
    return dir->len / (int)sizeof(struct dirent);
}

static int dir_get(const struct desc *dir, int i, struct dirent *e)
{
    return raw_read(dir, i * (int)sizeof(*e), (char *)e, sizeof(*e));
}

/* Returns the entry position or -1. */
static int dir_find(const struct desc *dir, const char *name, struct dirent *out)
{
    struct dirent e;
    int n = dir_count(dir);
    for (int i = 0; i < n; i++) {
        dir_get(dir, i, &e);
        if (strncmp(e.name, name, NAME_MAX_LEN + 1) == 0) {
            if (out)
                *out = e;
            return i;
        }
    }
    return -1;
}

static int name_valid(const char *name)
{
    size_t n = name ? strlen(name) : 0;
    return n > 0 && n <= NAME_MAX_LEN;
}

static int is_open(int desc)
{
    for (int i = 0; i < OFT_SIZE; i++)
        if (oft[i].in_use && oft[i].desc == desc)
            return 1;
    return 0;
}

/* ---------- setup and persistence ---------- */

void fs_format(void)
{
    struct desc d;

    clear_disk();
    memset(oft, 0, sizeof(oft));

    for (int i = 0; i < K; i++)
        bit_set(i, 1);

    memset(&d, 0, sizeof(d));
    d.len = -1;
    for (int i = 1; i < NUM_DESC; i++)
        put_desc(i, &d);
    d.len = 0; /* descriptor 0: the directory */
    put_desc(0, &d);
}

int fs_save(const char *path)
{
    for (int i = 0; i < OFT_SIZE; i++)
        if (oft[i].in_use)
            fs_close(i);
    return save_disk(path) == 0 ? FS_OK : ERR_IO;
}

int fs_load(const char *path)
{
    if (load_disk(path) != 0)
        return ERR_IO;
    memset(oft, 0, sizeof(oft));
    return FS_OK;
}

/* ---------- create / destroy ---------- */

int fs_create(const char *name)
{
    struct desc dir, nd;
    struct dirent e;
    int free_idx = -1;

    if (!name_valid(name))
        return ERR_BAD_NAME;
    get_desc(0, &dir);
    if (dir_find(&dir, name, NULL) >= 0)
        return ERR_EXISTS;

    for (int i = 1; i < NUM_DESC; i++) {
        get_desc(i, &nd);
        if (nd.len == -1) {
            free_idx = i;
            break;
        }
    }
    if (free_idx < 0)
        return ERR_NO_DESC;
    if (dir.len + (int)sizeof(e) > MAX_FILE_SIZE)
        return ERR_DIR_FULL;

    memset(&e, 0, sizeof(e));
    strncpy(e.name, name, NAME_MAX_LEN);
    e.desc = free_idx;
    if (raw_write(&dir, dir.len, (char *)&e, sizeof(e)) < (int)sizeof(e))
        return ERR_DISK_FULL;

    memset(&nd, 0, sizeof(nd));
    put_desc(free_idx, &nd);
    put_desc(0, &dir);
    return FS_OK;
}

int fs_destroy(const char *name)
{
    struct desc dir, fd;
    struct dirent e, last;
    int pos;

    if (!name_valid(name))
        return ERR_BAD_NAME;
    get_desc(0, &dir);
    pos = dir_find(&dir, name, &e);
    if (pos < 0)
        return ERR_NOT_FOUND;
    if (is_open(e.desc))
        return ERR_BUSY;

    get_desc(e.desc, &fd);
    for (int i = 0; i < MAX_BLOCKS; i++)
        if (fd.blk[i] != 0)
            free_block(fd.blk[i]);
    memset(&fd, 0, sizeof(fd));
    fd.len = -1;
    put_desc(e.desc, &fd);

    /* keep the directory dense: move the last entry into the hole */
    int last_pos = dir_count(&dir) - 1;
    if (pos != last_pos) {
        dir_get(&dir, last_pos, &last);
        raw_write(&dir, pos * (int)sizeof(e), (char *)&last, sizeof(last));
    }
    dir.len -= (int)sizeof(e);
    release_tail(&dir);
    put_desc(0, &dir);
    return FS_OK;
}

/* ---------- open file table ---------- */

static int flush_buf(struct oft_entry *e, const struct desc *d)
{
    if (e->dirty && e->cur_lb >= 0) {
        if (write_block(d->blk[e->cur_lb], e->buf) != B)
            return ERR_IO;
    }
    e->dirty = 0;
    return FS_OK;
}

/* Makes logical block lb the buffered one, allocating it if needed. */
static int load_buf(struct oft_entry *e, struct desc *d, int lb, int allocate)
{
    int rc;
    if (e->cur_lb == lb)
        return FS_OK;
    rc = flush_buf(e, d);
    if (rc != FS_OK)
        return rc;
    if (d->blk[lb] != 0) {
        read_block(d->blk[lb], e->buf);
    } else {
        if (!allocate)
            return ERR_IO;
        int nb = alloc_block();
        if (nb < 0)
            return ERR_DISK_FULL;
        d->blk[lb] = nb;
        memset(e->buf, 0, B);
    }
    e->cur_lb = lb;
    return FS_OK;
}

static int valid_index(int index)
{
    return index >= 0 && index < OFT_SIZE && oft[index].in_use;
}

int fs_open(const char *name)
{
    struct desc dir, fd;
    struct dirent de;
    int slot = -1;

    if (!name_valid(name))
        return ERR_BAD_NAME;
    get_desc(0, &dir);
    if (dir_find(&dir, name, &de) < 0)
        return ERR_NOT_FOUND;
    if (is_open(de.desc))
        return ERR_ALREADY_OPEN;
    for (int i = 0; i < OFT_SIZE; i++) {
        if (!oft[i].in_use) {
            slot = i;
            break;
        }
    }
    if (slot < 0)
        return ERR_OFT_FULL;

    struct oft_entry *e = &oft[slot];
    memset(e, 0, sizeof(*e));
    e->in_use = 1;
    e->desc = de.desc;
    e->pos = 0;
    e->cur_lb = -1;
    get_desc(de.desc, &fd);
    if (fd.len > 0)
        load_buf(e, &fd, 0, 0);
    return slot;
}

int fs_close(int index)
{
    struct desc fd;
    int rc;

    if (!valid_index(index))
        return ERR_BAD_INDEX;
    get_desc(oft[index].desc, &fd);
    rc = flush_buf(&oft[index], &fd);
    oft[index].in_use = 0;
    return rc;
}

int fs_read(int index, char *mem_area, int count)
{
    struct oft_entry *e;
    struct desc fd;
    int done = 0;

    if (!valid_index(index))
        return ERR_BAD_INDEX;
    if (count < 0 || mem_area == NULL)
        return ERR_RANGE;
    e = &oft[index];
    get_desc(e->desc, &fd);

    while (count > 0 && e->pos < fd.len) {
        int lb = e->pos / B, off = e->pos % B;
        int chunk = B - off;
        int rc = load_buf(e, &fd, lb, 0);
        if (rc != FS_OK)
            return done > 0 ? done : rc;
        if (chunk > count)
            chunk = count;
        if (chunk > fd.len - e->pos)
            chunk = fd.len - e->pos;
        memcpy(mem_area + done, e->buf + off, chunk);
        e->pos += chunk;
        done += chunk;
        count -= chunk;
    }
    return done;
}

int fs_write(int index, const char *mem_area, int count)
{
    struct oft_entry *e;
    struct desc fd;
    int done = 0, err = FS_OK;

    if (!valid_index(index))
        return ERR_BAD_INDEX;
    if (count < 0 || mem_area == NULL)
        return ERR_RANGE;
    e = &oft[index];
    get_desc(e->desc, &fd);

    while (count > 0) {
        int lb = e->pos / B, off = e->pos % B;
        int chunk = B - off;
        if (lb >= MAX_BLOCKS) {
            err = ERR_RANGE;
            break;
        }
        err = load_buf(e, &fd, lb, 1);
        if (err != FS_OK)
            break;
        if (chunk > count)
            chunk = count;
        memcpy(e->buf + off, mem_area + done, chunk);
        e->dirty = 1;
        e->pos += chunk;
        done += chunk;
        count -= chunk;
        if (e->pos > fd.len)
            fd.len = e->pos;
    }
    put_desc(e->desc, &fd);
    return (done == 0 && err != FS_OK) ? err : done;
}

int fs_lseek(int index, int pos)
{
    struct desc fd;

    if (!valid_index(index))
        return ERR_BAD_INDEX;
    get_desc(oft[index].desc, &fd);
    if (pos < 0 || pos > fd.len)
        return ERR_RANGE;
    oft[index].pos = pos;
    return FS_OK;
}

int fs_directory(struct fs_dirinfo *out, int max)
{
    struct desc dir, fd;
    struct dirent e;
    int n;

    get_desc(0, &dir);
    n = dir_count(&dir);
    if (n > max)
        n = max;
    for (int i = 0; i < n; i++) {
        dir_get(&dir, i, &e);
        get_desc(e.desc, &fd);
        memcpy(out[i].name, e.name, NAME_MAX_LEN + 1);
        out[i].length = fd.len;
    }
    return n;
}

const char *fs_strerror(int err)
{
    switch (err) {
    case FS_OK:
        return "ok";
    case ERR_EXISTS:
        return "file already exists";
    case ERR_NOT_FOUND:
        return "file not found";
    case ERR_NO_DESC:
        return "no free file descriptor";
    case ERR_DIR_FULL:
        return "directory is full";
    case ERR_DISK_FULL:
        return "no free disk block";
    case ERR_BUSY:
        return "file is open";
    case ERR_OFT_FULL:
        return "open file table is full";
    case ERR_BAD_INDEX:
        return "invalid open file index";
    case ERR_BAD_NAME:
        return "invalid file name";
    case ERR_RANGE:
        return "argument out of range or file size limit reached";
    case ERR_IO:
        return "I/O error";
    case ERR_ALREADY_OPEN:
        return "file is already open";
    default:
        return "unknown error";
    }
}
