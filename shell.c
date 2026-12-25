#include <stdio.h>
#include <string.h>
#include "fs.h"

#define LINE_BUF_SIZE 256

/* Remove trailing CR/LF characters from a line read by fgets() */
static void strip_newline(char *line) {
    int len = (int)strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
        line[len - 1] = '\0';
        len--;
    }
}

/* Parse and execute one shell command; return 0 when the user types quit */
static int run_command(char *line) {
    char cmd[64];
    char dirname[128];

    if (sscanf(line, "%63s", cmd) != 1) {
        return 1;
    }

    if (strcmp(cmd, "quit") == 0) {
        return 0;
    } else if (strcmp(cmd, "mkfs") == 0) {
        if (fs_mkfs() == 0) {
            printf("mkfs succeeded\n");
        } else {
            printf("mkfs failed\n");
        }
    } else if (strcmp(cmd, "ls") == 0) {
        if (fs_ls() != 0) {
            printf("ls failed\n");
        }
    } else if (strcmp(cmd, "mkdir") == 0) {
        if (sscanf(line, "%63s %127s", cmd, dirname) != 2) {
            printf("Usage: mkdir <dir>\n");
        } else if (fs_mkdir(dirname) == 0) {
            printf("Created directory %s\n", dirname);
        } else {
            printf("mkdir failed\n");
        }
    } else if (strcmp(cmd, "rmdir") == 0) {
        if (sscanf(line, "%63s %127s", cmd, dirname) != 2) {
            printf("Usage: rmdir <dir>\n");
        } else if (fs_rmdir(dirname) == 0) {
            printf("Removed directory %s\n", dirname);
        } else {
            printf("rmdir failed\n");
        }
    } else if (strcmp(cmd, "cd") == 0) {
        if (sscanf(line, "%63s %127s", cmd, dirname) != 2) {
            printf("Usage: cd <dir>\n");
        } else if (fs_cd(dirname) == 0) {
            printf("Changed directory to %s\n", dirname);
        } else {
            printf("cd failed\n");
        }
    } else {
        printf("Unknown command: %s\n", cmd);
        printf("Available commands: mkfs, ls, mkdir <dir>, rmdir <dir>, cd <dir>, quit\n");
    }

    return 1;
}

/* Entry point: mount existing disk.img (if formatted) and run the command loop */
int main(void) {
    char line[LINE_BUF_SIZE];

    fs_init();
    printf("Directory FS shell ready (commands: mkfs, ls, mkdir, rmdir, cd, quit).\n");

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
