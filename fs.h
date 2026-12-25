#ifndef FS_H
#define FS_H

#include "common.h"

/* Core file system constants (kept intact for future file I/O expansion) */
#define FS_MAGIC       0x554E4958   /* ASCII "UNIX" signature in block 0 */
#define DIRECT_BLOCKS  12           /* Direct data block pointers per inode */
#define MAX_OPEN_FILES 64           /* Reserved for future open file table */
#define INVALID_BLOCK  -1           /* Marks an unallocated block pointer */
#define INVALID_INODE  -1           /* Marks an empty directory entry slot */
#define NUM_INODES     256          /* Total inodes available on the disk */
#define MAX_FILE_SIZE  (DIRECT_BLOCKS * BLOCK_SIZE)

/* Disk layout summary stored in block 0 */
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

/* 64-byte inode using direct blocks only (8 inodes fit in one 512-byte block) */
typedef struct inode {
    short type;
    char links;
    char pad;
    int size;
    int num_blocks;
    int direct[DIRECT_BLOCKS];
    int pad2;
} inode_t;

/* Open file handle kept in memory (retained for future file I/O expansion) */
typedef struct fd_entry {
    int in_use;
    int inode_no;
    int offset;
    int flags;
} fd_entry_t;

/* Directory and lifecycle operations */
void fs_init(void);
int fs_mkfs(void);
int fs_mkdir(char *dirname);
int fs_rmdir(char *dirname);
int fs_cd(char *dirname);
int fs_ls(void);

#endif
