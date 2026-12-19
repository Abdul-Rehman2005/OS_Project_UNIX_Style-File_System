#ifndef COMMON_H
#define COMMON_H

/* Disk and file system constants */
#define BLOCK_SIZE    512
#define FS_SIZE       1024
#define MAX_FILE_NAME 32

/* Inode types */
#define FREE_INODE    0
#define FILE_TYPE     1
#define DIRECTORY     2

/* File open flags */
#define FS_O_RDONLY   1
#define FS_O_WRONLY   2
#define FS_O_RDWR     3

/* File status returned by fs_stat() */
typedef struct fileStat {
    int inodeNo;
    int type;
    int links;
    int size;
    int numBlocks;
} fileStat;

/* Directory entry stored inside directory data blocks */
typedef struct dir_entry {
    char name[MAX_FILE_NAME];
    int inode_no;   /* -1 means free slot */
} dir_entry_t;

#endif /* COMMON_H */
