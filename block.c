#include <stdio.h>
#include <string.h>
#include "block.h"

static FILE *disk_fp = NULL;

/* Open existing disk.img, or create a zero-filled one of FS_SIZE blocks */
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

    /* File does not exist yet: create it and fill with zeros */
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

/* Read one block from disk.img into buf; returns 0 on success, -1 on error */
int block_read(int block_num, char *buf) {
    long offset;

    if (disk_fp == NULL || buf == NULL) {
        return -1;
    }
    if (block_num < 0 || block_num >= FS_SIZE) {
        return -1;
    }

    offset = (long)block_num * BLOCK_SIZE;
    if (fseek(disk_fp, offset, SEEK_SET) != 0) {
        return -1;
    }
    if (fread(buf, 1, BLOCK_SIZE, disk_fp) != BLOCK_SIZE) {
        return -1;
    }
    return 0;
}

/* Write one block from buf to disk.img and flush; returns 0 on success, -1 on error */
int block_write(int block_num, char *buf) {
    long offset;

    if (disk_fp == NULL || buf == NULL) {
        return -1;
    }
    if (block_num < 0 || block_num >= FS_SIZE) {
        return -1;
    }

    offset = (long)block_num * BLOCK_SIZE;
    if (fseek(disk_fp, offset, SEEK_SET) != 0) {
        return -1;
    }
    if (fwrite(buf, 1, BLOCK_SIZE, disk_fp) != BLOCK_SIZE) {
        return -1;
    }
    fflush(disk_fp);
    return 0;
}
