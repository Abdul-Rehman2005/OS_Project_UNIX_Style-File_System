#include <stdio.h>
#include <string.h>
#include "common.h"
#include "fs.h"

#define LINE_BUF_SIZE 1024

static void strip_newline(char *line) {
    int len = (int)strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
        line[--len] = '\0';
    }
}

static void shell_cat(char *filename) {
    char buf[BLOCK_SIZE];
    int fd = fs_open(filename, FS_O_RDONLY);
    int bytes, total = 0, last_char = '\n';

    if (fd < 0) {
        printf("cat failed: cannot open %s\n", filename);
        return;
    }
    while ((bytes = fs_read(fd, buf, BLOCK_SIZE)) > 0) {
        fwrite(buf, 1, (size_t)bytes, stdout);
        total += bytes;
        last_char = (unsigned char)buf[bytes - 1];
    }
    if (total > 0 && last_char != '\n') {
        putchar('\n');
    }
    fs_close(fd);
}

static void shell_create(char *filename, int size) {
    char buf[BLOCK_SIZE];
    int fd, written = 0;

    if (size < 0) {
        printf("create failed: invalid size\n");
        return;
    }
    fd = fs_open(filename, FS_O_RDWR);
    if (fd < 0) {
        printf("create failed: cannot open %s\n", filename);
        return;
    }
    while (written < size) {
        int chunk = (size - written > BLOCK_SIZE) ? BLOCK_SIZE : (size - written);
        int i, res;
        for (i = 0; i < chunk; i++) {
            buf[i] = (char)('A' + ((written + i) % 26));
        }
        res = fs_write(fd, buf, chunk);
        if (res != chunk) {
            printf("create failed after %d bytes\n", written);
            fs_close(fd);
            return;
        }
        written += res;
    }
    fs_close(fd);
    printf("Created %s (%d bytes)\n", filename, written);
}

static void shell_read(int fd, int size) {
    char buf[BLOCK_SIZE];
    int remaining = size, total = 0;

    if (size < 0) {
        printf("read failed: invalid size\n");
        return;
    }
    while (remaining > 0) {
        int chunk = (remaining > BLOCK_SIZE) ? BLOCK_SIZE : remaining;
        int bytes = fs_read(fd, buf, chunk);
        int i;

        if (bytes < 0) {
            printf("read failed\n");
            return;
        }
        if (bytes == 0) {
            break;
        }
        if (total == 0) {
            printf("Data: ");
        }
        for (i = 0; i < bytes; i++) {
            unsigned char ch = (unsigned char)buf[i];
            if (ch == '\0') {
                putchar('.');
            } else if ((ch >= 32 && ch <= 126) || ch == '\n' || ch == '\t') {
                putchar((int)ch);
            } else {
                putchar('?');
            }
        }
        total += bytes;
        remaining -= bytes;
        if (bytes < chunk) {
            break;
        }
    }
    if (total > 0) {
        putchar('\n');
    }
    printf("Read %d bytes\n", total);
}

static int run_command(char *line) {
    char cmd[64], arg1[128];
    int int1, int2, res, consumed;

    if (sscanf(line, "%63s", cmd) != 1) {
        return 1;
    }
    if (strcmp(cmd, "quit") == 0) {
        return 0;
    } else if (strcmp(cmd, "mkfs") == 0) {
        printf(fs_mkfs() == 0 ? "mkfs succeeded\n" : "mkfs failed\n");
    } else if (strcmp(cmd, "open") == 0) {
        if (sscanf(line, "%63s %127s %d", cmd, arg1, &int1) != 3) {
            printf("Usage: open <name> <1|2|3>\n");
        } else if ((res = fs_open(arg1, int1)) >= 0) {
            printf("Opened %s as fd %d\n", arg1, res);
        } else {
            printf("open failed\n");
        }
    } else if (strcmp(cmd, "close") == 0) {
        if (sscanf(line, "%63s %d", cmd, &int1) != 2) {
            printf("Usage: close <fd>\n");
        } else {
            printf(fs_close(int1) == 0 ? "Closed fd %d\n" : "close failed\n", int1);
        }
    } else if (strcmp(cmd, "read") == 0) {
        if (sscanf(line, "%63s %d %d", cmd, &int1, &int2) != 3) {
            printf("Usage: read <fd> <size>\n");
        } else {
            shell_read(int1, int2);
        }
    } else if (strcmp(cmd, "write") == 0) {
        consumed = 0;
        if (sscanf(line, "%63s %d %n", cmd, &int1, &consumed) < 2 || consumed == 0) {
            printf("Usage: write <fd> <str>\n");
        } else if ((res = fs_write(int1, line + consumed, (int)strlen(line + consumed))) >= 0) {
            printf("Wrote %d bytes\n", res);
        } else {
            printf("write failed\n");
        }
    } else if (strcmp(cmd, "mkdir") == 0) {
        if (sscanf(line, "%63s %127s", cmd, arg1) != 2) {
            printf("Usage: mkdir <dir>\n");
        } else {
            printf(fs_mkdir(arg1) == 0 ? "Created directory %s\n" : "mkdir failed\n", arg1);
        }
    } else if (strcmp(cmd, "rmdir") == 0) {
        if (sscanf(line, "%63s %127s", cmd, arg1) != 2) {
            printf("Usage: rmdir <dir>\n");
        } else {
            printf(fs_rmdir(arg1) == 0 ? "Removed directory %s\n" : "rmdir failed\n", arg1);
        }
    } else if (strcmp(cmd, "cd") == 0) {
        if (sscanf(line, "%63s %127s", cmd, arg1) != 2) {
            printf("Usage: cd <dir>\n");
        } else {
            printf(fs_cd(arg1) == 0 ? "Changed directory to %s\n" : "cd failed\n", arg1);
        }
    } else if (strcmp(cmd, "cat") == 0) {
        if (sscanf(line, "%63s %127s", cmd, arg1) != 2) {
            printf("Usage: cat <file>\n");
        } else {
            shell_cat(arg1);
        }
    } else if (strcmp(cmd, "create") == 0) {
        if (sscanf(line, "%63s %127s %d", cmd, arg1, &int1) != 3) {
            printf("Usage: create <file> <size>\n");
        } else {
            shell_create(arg1, int1);
        }
    } else {
        printf("Unknown command: %s\n", cmd);
    }
    return 1;
}

int main(void) {
    char line[LINE_BUF_SIZE];

    fs_init();
    printf("UNIX-style FS shell ready (type 'quit' to exit).\n");
    while (1) {
        printf("fs> ");
        fflush(stdout);
        if (fgets(line, sizeof(line), stdin) == NULL) {
            break;
        }
        strip_newline(line);
        if (!run_command(line)) {
            break;
        }
    }
    return 0;
}
