#include <stdio.h>
#include <string.h>
#include "block.h"

static FILE *disk_fp = NULL;

void block_init(void) {
    char zero_block[BLOCK_SIZE];
    int i;

    if (disk_fp != NULL) {
        fclose(disk_fp);
        disk_fp = NULL;
    }

    disk_fp = fopen(DISK_IMAGE_NAME, "r+b");
    if (disk_fp != NULL) {
        return;
    }

    disk_fp = fopen(DISK_IMAGE_NAME, "w+b");
    if (disk_fp == NULL) {
        fprintf(stderr, "Error: cannot create %s\n", DISK_IMAGE_NAME);
        return;
    }

    memset(zero_block, 0, BLOCK_SIZE);
    for (i = 0; i < FS_SIZE; i++) {
        fwrite(zero_block, 1, BLOCK_SIZE, disk_fp);
    }
    fflush(disk_fp);
}

int block_read(int block_num, char *buf) {
    if (disk_fp == NULL || buf == NULL || block_num < 0 || block_num >= FS_SIZE) {
        return -1;
    }
    if (fseek(disk_fp, (long)block_num * BLOCK_SIZE, SEEK_SET) != 0) {
        return -1;
    }
    if (fread(buf, 1, BLOCK_SIZE, disk_fp) != BLOCK_SIZE) {
        return -1;
    }
    return 0;
}

int block_write(int block_num, char *buf) {
    if (disk_fp == NULL || buf == NULL || block_num < 0 || block_num >= FS_SIZE) {
        return -1;
    }
    if (fseek(disk_fp, (long)block_num * BLOCK_SIZE, SEEK_SET) != 0) {
        return -1;
    }
    if (fwrite(buf, 1, BLOCK_SIZE, disk_fp) != BLOCK_SIZE) {
        return -1;
    }
    fflush(disk_fp);
    return 0;
}
