#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fs.h"

#define MAX_IO 8192

static void help(void)
{
    puts("commands:\n"
         "  create <name>              create a file\n"
         "  destroy <name>             delete a file (must be closed)\n"
         "  open <name>                open a file, prints its index\n"
         "  close <index>              close an open file\n"
         "  read <index> <count>       read up to <count> bytes and print them\n"
         "  write <index> <count> <text>\n"
         "                             write <count> bytes taken from <text>,\n"
         "                             repeating <text> if it is shorter\n"
         "  lseek <index> <pos>        move the read/write pointer\n"
         "  directory                  list files and their lengths\n"
         "  format                     re-initialize the disk\n"
         "  save <path>                save the disk image to a host file\n"
         "  load <path>                restore the disk image from a host file\n"
         "  help                       show this text\n"
         "  quit                       exit");
}

static char *skip_ws(char *s)
{
    while (*s && isspace((unsigned char)*s))
        s++;
    return s;
}

/* Cuts the next whitespace-delimited token off *s; returns NULL if none. */
static char *next_token(char **s)
{
    char *start = skip_ws(*s);
    char *end = start;
    if (*start == '\0') {
        *s = start;
        return NULL;
    }
    while (*end && !isspace((unsigned char)*end))
        end++;
    if (*end)
        *end++ = '\0';
    *s = end;
    return start;
}

static int parse_int(const char *t, int *out)
{
    char *end;
    long v;
    if (t == NULL)
        return -1;
    v = strtol(t, &end, 10);
    if (*end != '\0' || v < 0 || v > MAX_IO)
        return -1;
    *out = (int)v;
    return 0;
}

static void report(int rc)
{
    if (rc < 0)
        printf("error: %s\n", fs_strerror(rc));
}

static void usage(const char *u)
{
    printf("usage: %s\n", u);
}

static void cmd_create(char *rest)
{
    char *name = next_token(&rest);
    int rc;
    if (!name)
        return usage("create <name>");
    rc = fs_create(name);
    if (rc == FS_OK)
        printf("created %s\n", name);
    else
        report(rc);
}

static void cmd_destroy(char *rest)
{
    char *name = next_token(&rest);
    int rc;
    if (!name)
        return usage("destroy <name>");
    rc = fs_destroy(name);
    if (rc == FS_OK)
        printf("destroyed %s\n", name);
    else
        report(rc);
}

static void cmd_open(char *rest)
{
    char *name = next_token(&rest);
    int rc;
    if (!name)
        return usage("open <name>");
    rc = fs_open(name);
    if (rc >= 0)
        printf("opened %s, index %d\n", name, rc);
    else
        report(rc);
}

static void cmd_close(char *rest)
{
    int idx, rc;
    if (parse_int(next_token(&rest), &idx) < 0)
        return usage("close <index>");
    rc = fs_close(idx);
    if (rc == FS_OK)
        printf("closed %d\n", idx);
    else
        report(rc);
}

static void cmd_read(char *rest)
{
    static char buf[MAX_IO + 1];
    int idx, count, n;
    if (parse_int(next_token(&rest), &idx) < 0 ||
        parse_int(next_token(&rest), &count) < 0)
        return usage("read <index> <count>");
    n = fs_read(idx, buf, count);
    if (n < 0)
        return report(n);
    printf("%d bytes read: ", n);
    fwrite(buf, 1, n, stdout);
    putchar('\n');
}

static void cmd_write(char *rest)
{
    static char buf[MAX_IO];
    int idx, count, n;
    size_t len;
    char *text;
    if (parse_int(next_token(&rest), &idx) < 0 ||
        parse_int(next_token(&rest), &count) < 0)
        return usage("write <index> <count> <text>");
    text = skip_ws(rest);
    len = strlen(text);
    if (len == 0)
        return usage("write <index> <count> <text>");
    for (int i = 0; i < count; i++)
        buf[i] = text[i % len];
    n = fs_write(idx, buf, count);
    if (n < 0)
        return report(n);
    printf("%d bytes written\n", n);
    if (n < count)
        printf("warning: only %d of %d bytes written (%s)\n", n, count,
               "file size limit or disk full");
}

static void cmd_lseek(char *rest)
{
    int idx, pos, rc;
    if (parse_int(next_token(&rest), &idx) < 0 ||
        parse_int(next_token(&rest), &pos) < 0)
        return usage("lseek <index> <pos>");
    rc = fs_lseek(idx, pos);
    if (rc == FS_OK)
        printf("position set to %d\n", pos);
    else
        report(rc);
}

static void cmd_directory(void)
{
    struct fs_dirinfo list[NUM_DESC];
    int n = fs_directory(list, NUM_DESC);
    for (int i = 0; i < n; i++)
        printf("%-*s %d\n", NAME_MAX_LEN, list[i].name, list[i].length);
    printf("%d file(s)\n", n);
}

static void cmd_path(char *rest, int is_save)
{
    char *path = next_token(&rest);
    int rc;
    if (!path)
        return usage(is_save ? "save <path>" : "load <path>");
    rc = is_save ? fs_save(path) : fs_load(path);
    if (rc == FS_OK)
        printf("%s %s\n", is_save ? "saved to" : "loaded from", path);
    else
        report(rc);
}

int main(void)
{
    char line[MAX_IO + 256];
    int tty = isatty(STDIN_FILENO);

    fs_format();
    for (;;) {
        char *rest, *cmd;
        if (tty) {
            fputs("fs> ", stdout);
            fflush(stdout);
        }
        if (!fgets(line, sizeof(line), stdin))
            break;
        line[strcspn(line, "\r\n")] = '\0';
        rest = line;
        cmd = next_token(&rest);
        if (!cmd || cmd[0] == '#')
            continue;
        if (!strcmp(cmd, "create"))
            cmd_create(rest);
        else if (!strcmp(cmd, "destroy"))
            cmd_destroy(rest);
        else if (!strcmp(cmd, "open"))
            cmd_open(rest);
        else if (!strcmp(cmd, "close"))
            cmd_close(rest);
        else if (!strcmp(cmd, "read"))
            cmd_read(rest);
        else if (!strcmp(cmd, "write"))
            cmd_write(rest);
        else if (!strcmp(cmd, "lseek"))
            cmd_lseek(rest);
        else if (!strcmp(cmd, "directory") || !strcmp(cmd, "dir"))
            cmd_directory();
        else if (!strcmp(cmd, "format")) {
            fs_format();
            puts("disk formatted");
        } else if (!strcmp(cmd, "save"))
            cmd_path(rest, 1);
        else if (!strcmp(cmd, "load"))
            cmd_path(rest, 0);
        else if (!strcmp(cmd, "help"))
            help();
        else if (!strcmp(cmd, "quit") || !strcmp(cmd, "exit"))
            break;
        else
            printf("unknown command: %s (type 'help')\n", cmd);
    }
    return 0;
}
