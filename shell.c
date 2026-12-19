#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common.h"
#include "fs.h"

#define LINE_BUF_SIZE 1024

/* Remove trailing CR and LF characters from a line */
static void strip_newline(char *line) {
    int len;

    len = (int)strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
        line[len - 1] = '\0';
        len--;
    }
}

/* Convert inode type integer to a readable string */
static const char *type_to_str(int type) {
    if (type == FILE_TYPE) {
        return "FILE";
    }
    if (type == DIRECTORY) {
        return "DIRECTORY";
    }
    return "FREE";
}

/* List entries in the current directory using fs_open and fs_read */
void shell_ls(void) {
    int fd;
    dir_entry_t entry;
    int bytes;

    fd = fs_open(".", FS_O_RDONLY);
    if (fd < 0) {
        printf("ls failed\n");
        return;
    }

    while ((bytes = fs_read(fd, (char *)&entry, (int)sizeof(dir_entry_t))) == (int)sizeof(dir_entry_t)) {
        if (entry.inode_no != INVALID_INODE) {
            printf("%s (inode %d)\n", entry.name, entry.inode_no);
        }
    }

    fs_close(fd);
}

/* Print the contents of a file */
static void shell_cat(char *filename) {
    int fd;
    char buf[BLOCK_SIZE];
    int bytes;
    int total = 0;
    int last_char = '\n';

    fd = fs_open(filename, FS_O_RDONLY);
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

/* Create a file filled with size bytes of repeating printable ASCII data */
static void shell_create(char *filename, int size) {
    int fd;
    char buf[BLOCK_SIZE];
    int written = 0;
    int chunk;
    int i;
    int res;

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
        chunk = size - written;
        if (chunk > BLOCK_SIZE) {
            chunk = BLOCK_SIZE;
        }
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

/* Read up to size bytes from fd and display them cleanly */
static void shell_read(int fd, int size) {
    char buf[BLOCK_SIZE];
    int remaining = size;
    int total = 0;
    int chunk;
    int bytes;
    int i;

    if (size < 0) {
        printf("read failed: invalid size\n");
        return;
    }

    while (remaining > 0) {
        chunk = remaining;
        if (chunk > BLOCK_SIZE) {
            chunk = BLOCK_SIZE;
        }
        bytes = fs_read(fd, buf, chunk);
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

/* Parse and execute a single shell command line; return 0 to quit */
static int run_command(char *line) {
    char cmd[64];
    char arg1[128];
    char arg2[128];
    int int1;
    int int2;
    int res;
    int consumed;
    fileStat st;

    cmd[0] = '\0';
    if (sscanf(line, "%63s", cmd) != 1) {
        return 1;
    }

    if (strcmp(cmd, "quit") == 0) {
        return 0;
    } else if (strcmp(cmd, "mkfs") == 0) {
        res = fs_mkfs();
        if (res == 0) {
            printf("mkfs succeeded\n");
        } else {
            printf("mkfs failed\n");
        }
    } else if (strcmp(cmd, "open") == 0) {
        if (sscanf(line, "%63s %127s %d", cmd, arg1, &int1) != 3) {
            printf("Usage: open <name> <1|2|3>\n");
        } else {
            res = fs_open(arg1, int1);
            if (res >= 0) {
                printf("Opened %s as fd %d\n", arg1, res);
            } else {
                printf("open failed\n");
            }
        }
    } else if (strcmp(cmd, "close") == 0) {
        if (sscanf(line, "%63s %d", cmd, &int1) != 2) {
            printf("Usage: close <fd>\n");
        } else {
            res = fs_close(int1);
            if (res == 0) {
                printf("Closed fd %d\n", int1);
            } else {
                printf("close failed\n");
            }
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
        } else {
            char *text = line + consumed;
            res = fs_write(int1, text, (int)strlen(text));
            if (res >= 0) {
                printf("Wrote %d bytes\n", res);
            } else {
                printf("write failed\n");
            }
        }
    } else if (strcmp(cmd, "lseek") == 0) {
        if (sscanf(line, "%63s %d %d", cmd, &int1, &int2) != 3) {
            printf("Usage: lseek <fd> <off>\n");
        } else {
            res = fs_lseek(int1, int2);
            if (res >= 0) {
                printf("Offset set to %d\n", res);
            } else {
                printf("lseek failed\n");
            }
        }
    } else if (strcmp(cmd, "mkdir") == 0) {
        if (sscanf(line, "%63s %127s", cmd, arg1) != 2) {
            printf("Usage: mkdir <dir>\n");
        } else {
            res = fs_mkdir(arg1);
            if (res == 0) {
                printf("Created directory %s\n", arg1);
            } else {
                printf("mkdir failed\n");
            }
        }
    } else if (strcmp(cmd, "rmdir") == 0) {
        if (sscanf(line, "%63s %127s", cmd, arg1) != 2) {
            printf("Usage: rmdir <dir>\n");
        } else {
            res = fs_rmdir(arg1);
            if (res == 0) {
                printf("Removed directory %s\n", arg1);
            } else {
                printf("rmdir failed\n");
            }
        }
    } else if (strcmp(cmd, "cd") == 0) {
        if (sscanf(line, "%63s %127s", cmd, arg1) != 2) {
            printf("Usage: cd <dir>\n");
        } else {
            res = fs_cd(arg1);
            if (res == 0) {
                printf("Changed directory to %s\n", arg1);
            } else {
                printf("cd failed\n");
            }
        }
    } else if (strcmp(cmd, "link") == 0) {
        if (sscanf(line, "%63s %127s %127s", cmd, arg1, arg2) != 3) {
            printf("Usage: link <src> <dst>\n");
        } else {
            res = fs_link(arg1, arg2);
            if (res == 0) {
                printf("Linked %s -> %s\n", arg2, arg1);
            } else {
                printf("link failed\n");
            }
        }
    } else if (strcmp(cmd, "unlink") == 0) {
        if (sscanf(line, "%63s %127s", cmd, arg1) != 2) {
            printf("Usage: unlink <name>\n");
        } else {
            res = fs_unlink(arg1);
            if (res == 0) {
                printf("Unlinked %s\n", arg1);
            } else {
                printf("unlink failed\n");
            }
        }
    } else if (strcmp(cmd, "stat") == 0) {
        if (sscanf(line, "%63s %127s", cmd, arg1) != 2) {
            printf("Usage: stat <name>\n");
        } else {
            res = fs_stat(arg1, &st);
            if (res == 0) {
                printf("inodeNo=%d type=%s links=%d size=%d numBlocks=%d\n",
                       st.inodeNo, type_to_str(st.type), st.links, st.size, st.numBlocks);
            } else {
                printf("stat failed\n");
            }
        }
    } else if (strcmp(cmd, "ls") == 0) {
        shell_ls();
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

/* Entry point: initialize the file system and run the command loop */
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
