#ifndef BLOCK_H
#define BLOCK_H

#include "common.h"

#define DISK_IMAGE_NAME "disk.img"

void block_init(void);
int block_read(int block_num, char *buf);
int block_write(int block_num, char *buf);

#endif
