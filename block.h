#ifndef BLOCK_H
#define BLOCK_H

#include "common.h"

/* Name of the disk image file */
#define DISK_IMAGE_NAME "disk.img"

/* Open or create the simulated disk image */
void block_init(void);

/* Read exactly BLOCK_SIZE bytes from block_num into buf */
int block_read(int block_num, char *buf);

/* Write exactly BLOCK_SIZE bytes from buf to block_num and flush */
int block_write(int block_num, char *buf);

#endif /* BLOCK_H */
