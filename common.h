#ifndef COMMON_H
#define COMMON_H

#define BLOCK_SIZE    512
#define FS_SIZE       1024
#define MAX_FILE_NAME 32

#define FREE_INODE    0
#define FILE_TYPE     1
#define DIRECTORY     2

#define FS_O_RDONLY   1
#define FS_O_WRONLY   2
#define FS_O_RDWR     3

typedef struct fileStat {
    int inodeNo;
    int type;
    int links;
    int size;
    int numBlocks;
} fileStat;

typedef struct dir_entry {
    char name[MAX_FILE_NAME];
    int inode_no;
} dir_entry_t;

#endif
