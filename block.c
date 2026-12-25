#include <stdio.h>
#include <string.h>
#include "block.h"

static FILE *disk_fp = NULL;

//starts the virtual disk block_init and then use block_read and 
// block_write to fetch block and write content to them

void block_init(void) {
    char zero_block[BLOCK_SIZE];
    int i;

    if (disk_fp != NULL) {
        fclose(disk_fp);
        disk_fp = NULL;
    }
// see if it can open for read and write 
    disk_fp = fopen(DISK_IMAGE_NAME, "r+b");
    if (disk_fp != NULL) {
        return;
    }
//  attempts to create new disk.img
    disk_fp = fopen(DISK_IMAGE_NAME, "w+b");
    if (disk_fp == NULL) {
        fprintf(stderr, "Error: cannot create %s\n", DISK_IMAGE_NAME);
        return;
    }
// if previous if success then set up the blocks by setting them zero for 1024 blocks
//  and zero_block is started
    memset(zero_block, 0, BLOCK_SIZE);
    for (i = 0; i < FS_SIZE; i++) {
        //start setting upblocks the 
        fwrite(zero_block, 1, BLOCK_SIZE, disk_fp);
    }
    //ffdisk fp after writing all the blocks to make sure all the data is written to the disklush 
    fflush(disk_fp);
}
//copies block num and its content into ram by using buf
int block_read(int block_num, char *buf) {
    if (disk_fp == NULL || buf == NULL || block_num < 0 || block_num >= FS_SIZE) {
        return -1;
    }
    //locates the desired block in disk.img file
    if (fseek(disk_fp, (long)block_num * BLOCK_SIZE, SEEK_SET) != 0) {
        return -1;
    }
    //once found it attempt to read on succes it skips other wise return -1
    if (fread(buf, 1, BLOCK_SIZE, disk_fp) != BLOCK_SIZE) {
        return -1;
    }
    return 0;
}
// same like block_read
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
