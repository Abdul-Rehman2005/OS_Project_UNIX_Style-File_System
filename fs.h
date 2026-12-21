#ifndef FS_H
#define FS_H

#include "common.h"

#define FS_MAGIC        0x554E4958
#define DIRECT_BLOCKS   10
#define MAX_OPEN_FILES  64
#define INVALID_BLOCK   -1
#define INVALID_INODE   -1
#define NUM_INODES      256

#define PTRS_PER_BLOCK  ((int)(BLOCK_SIZE / sizeof(int)))
#define MAX_FILE_BLOCKS (DIRECT_BLOCKS + PTRS_PER_BLOCK)
#define MAX_FILE_SIZE   ((int)(MAX_FILE_BLOCKS * BLOCK_SIZE))

typedef struct superblock {
    int magic;
    int fs_size;
    int inode_bitmap_start;
    int data_bitmap_start;
    int inode_table_start;
    int data_blocks_start;
    int num_inodes;
    int num_data_blocks;
    int root_inode;
} superblock_t;

typedef struct inode {
    short type;
    char links;
    char pad1;
    int size;
    int num_blocks;
    int direct[DIRECT_BLOCKS];
    int indirect;
    int pad2[2];
} inode_t;

typedef struct fd_entry {
    int in_use;
    int inode_no;
    int offset;
    int flags;
} fd_entry_t;

void fs_init(void);
int fs_mkfs(void);
int fs_open(char *filename, int flags);
int fs_close(int fd);
int fs_read(int fd, char *buf, int count);
int fs_write(int fd, char *buf, int count);
int fs_lseek(int fd, int offset);
int fs_mkdir(char *dirname);
int fs_rmdir(char *dirname);
int fs_cd(char *dirname);
int fs_link(char *oldpath, char *newpath);
int fs_unlink(char *filename);
int fs_stat(char *filename, fileStat *buf);

#endif
