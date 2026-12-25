#include <stdio.h>
#include <string.h>
#include "block.h"
#include "fs.h"

#define BITS_PER_BLOCK (BLOCK_SIZE * 8)
#define ENTRY_SIZE     ((int)sizeof(dir_entry_t))

/* In-memory mount state (populated by fs_init or fs_mkfs) */
static superblock_t sb;
static int current_dir_inode = INVALID_INODE;
static int fs_mounted = 0;

/* Check that a directory name is non-empty and fits inside MAX_FILE_NAME */
static int valid_name(const char *name) {
    if (name == NULL || name[0] == '\0') {
        return 0;
    }
    if ((int)strlen(name) >= MAX_FILE_NAME) {
        return 0;
    }
    return 1;
}

/* Return 1 if name is one of the two special navigation entries "." or ".." */
static int is_dot_name(const char *name) {
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
        return 1;
    }
    return 0;
}

/* Write 512 zero bytes into the given physical disk block */
static int zero_block(int disk_blk) {
    char buf[BLOCK_SIZE];
    memset(buf, 0, BLOCK_SIZE);
    return block_write(disk_blk, buf);
}

/* Reset an inode struct to empty values with all direct pointers set to -1 */
static void reset_inode(inode_t *ino, short type) {
    int i;
    memset(ino, 0, sizeof(inode_t));
    ino->type = type;
    for (i = 0; i < DIRECT_BLOCKS; i++) {
        ino->direct[i] = INVALID_BLOCK;
    }
}

/* Find the first free bit (0) in a bitmap, mark it used (1), and save to disk */
static int bitmap_alloc(int start_blk, int max_items) {
    char buf[BLOCK_SIZE];
    int loaded_blk = -1;
    int i;

    for (i = 0; i < max_items; i++) {
        int blk = start_blk + (i / BITS_PER_BLOCK);
        int byte_idx = (i % BITS_PER_BLOCK) / 8;
        int bit_idx = i % 8;

        /* Only read from disk when moving to a different bitmap block */
        if (blk != loaded_blk) {
            if (block_read(blk, buf) != 0) {
                return -1;
            }
            loaded_blk = blk;
        }

        if (((unsigned char)buf[byte_idx] & (1 << bit_idx)) == 0) {
            buf[byte_idx] = (char)((unsigned char)buf[byte_idx] | (1 << bit_idx));
            if (block_write(blk, buf) != 0) {
                return -1;
            }
            return i;
        }
    }
    return -1;
}

/* Clear a bitmap bit back to free (0) and save to disk */
static void bitmap_free(int start_blk, int idx) {
    char buf[BLOCK_SIZE];
    int blk;
    int byte_idx;
    int bit_idx;

    if (idx < 0) {
        return;
    }

    blk = start_blk + (idx / BITS_PER_BLOCK);
    byte_idx = (idx % BITS_PER_BLOCK) / 8;
    bit_idx = idx % 8;

    if (block_read(blk, buf) != 0) {
        return;
    }
    buf[byte_idx] = (char)((unsigned char)buf[byte_idx] & ~(1 << bit_idx));
    block_write(blk, buf);
}

/* Allocate one data block from the bitmap, zero it, and return its disk block number */
static int alloc_block(void) {
    int idx = bitmap_alloc(sb.data_bitmap_start, sb.num_data_blocks);
    int disk_blk;

    if (idx < 0) {
        return INVALID_BLOCK;
    }
    disk_blk = sb.data_blocks_start + idx;

    if (zero_block(disk_blk) != 0) {
        bitmap_free(sb.data_bitmap_start, idx);
        return INVALID_BLOCK;
    }
    return disk_blk;
}

/* Return a physical data block back to the data bitmap */
static void free_block(int disk_blk) {
    if (disk_blk >= sb.data_blocks_start && disk_blk < sb.fs_size) {
        bitmap_free(sb.data_bitmap_start, disk_blk - sb.data_blocks_start);
    }
}

/* Read or write one 64-byte inode while keeping neighboring inodes untouched */
static int rw_inode_entry(int inum, inode_t *ino, int is_write) {
    char buf[BLOCK_SIZE];
    int inodes_per_blk = BLOCK_SIZE / (int)sizeof(inode_t);
    int blk = sb.inode_table_start + (inum / inodes_per_blk);
    int off = (inum % inodes_per_blk) * (int)sizeof(inode_t);

    if (inum < 0 || inum >= sb.num_inodes) {
        return -1;
    }
    if (block_read(blk, buf) != 0) {
        return -1;
    }

    if (!is_write) {
        memcpy(ino, buf + off, sizeof(inode_t));
        return 0;
    }

    /* Modify only this inode's 64-byte slice, preserving the other 7 inodes */
    memcpy(buf + off, ino, sizeof(inode_t));
    return block_write(blk, buf);
}

/* Free all direct blocks owned by an inode and mark its inode slot as FREE_INODE */
static void free_inode(int inum, inode_t *ino) {
    inode_t empty;
    int i;

    for (i = 0; i < DIRECT_BLOCKS; i++) {
        if (ino->direct[i] != INVALID_BLOCK) {
            free_block(ino->direct[i]);
        }
    }
    reset_inode(&empty, FREE_INODE);
    rw_inode_entry(inum, &empty, 1);
    bitmap_free(sb.inode_bitmap_start, inum);
}

/* Read or write count bytes inside an inode using its direct block pointers */
static int rw_data(inode_t *ino, int off, char *buf, int count, int is_write) {
    char tmp[BLOCK_SIZE];
    int done = 0;

    while (done < count) {
        int logical_blk = (off + done) / BLOCK_SIZE;
        int blk_off = (off + done) % BLOCK_SIZE;
        int chunk = BLOCK_SIZE - blk_off;
        int disk_blk;

        if (logical_blk >= DIRECT_BLOCKS) {
            return -1;
        }
        if (chunk > count - done) {
            chunk = count - done;
        }

        disk_blk = ino->direct[logical_blk];
        if (disk_blk == INVALID_BLOCK) {
            if (!is_write) {
                memset(buf + done, 0, (size_t)chunk);
                done += chunk;
                continue;
            }
            disk_blk = alloc_block();
            if (disk_blk == INVALID_BLOCK) {
                return -1;
            }
            ino->direct[logical_blk] = disk_blk;
            ino->num_blocks++;
        }

        if (is_write) {
            /* Read the block first on partial writes so existing bytes stay intact */
            if (chunk < BLOCK_SIZE && block_read(disk_blk, tmp) != 0) {
                return -1;
            }
            memcpy(tmp + blk_off, buf + done, (size_t)chunk);
            if (block_write(disk_blk, tmp) != 0) {
                return -1;
            }
        } else {
            if (block_read(disk_blk, tmp) != 0) {
                return -1;
            }
            memcpy(buf + done, tmp + blk_off, (size_t)chunk);
        }
        done += chunk;
    }
    return done;
}

/* Initialize a newly allocated directory block with "." and ".." entries */
static int init_dir_block(int disk_blk, int self_inum, int parent_inum) {
    char buf[BLOCK_SIZE];
    dir_entry_t entries[2];

    memset(buf, 0, BLOCK_SIZE);
    memset(entries, 0, sizeof(entries));

    strcpy(entries[0].name, ".");
    entries[0].inode_no = self_inum;

    strcpy(entries[1].name, "..");
    entries[1].inode_no = parent_inum;

    memcpy(buf, entries, sizeof(entries));
    return block_write(disk_blk, buf);
}

/* Search directory dir_inum for name; return its inode number or INVALID_INODE */
static int dir_lookup(int dir_inum, const char *name) {
    inode_t dir;
    dir_entry_t entry;
    int off;

    if (!valid_name(name)) {
        return INVALID_INODE;
    }
    if (rw_inode_entry(dir_inum, &dir, 0) != 0 || dir.type != DIRECTORY) {
        return INVALID_INODE;
    }

    for (off = 0; off + ENTRY_SIZE <= dir.size; off += ENTRY_SIZE) {
        if (rw_data(&dir, off, (char *)&entry, ENTRY_SIZE, 0) != ENTRY_SIZE) {
            return INVALID_INODE;
        }
        if (entry.inode_no != INVALID_INODE && strcmp(entry.name, name) == 0) {
            return entry.inode_no;
        }
    }
    return INVALID_INODE;
}

/* Add a (name, target_inum) entry to directory dir_inum, reusing deleted slots first */
static int dir_add(int dir_inum, const char *name, int target_inum) {
    inode_t dir;
    dir_entry_t existing;
    dir_entry_t new_entry;
    int off;

    if (!valid_name(name)) {
        return -1;
    }
    if (rw_inode_entry(dir_inum, &dir, 0) != 0 || dir.type != DIRECTORY) {
        return -1;
    }

    memset(&new_entry, 0, sizeof(new_entry));
    strncpy(new_entry.name, name, MAX_FILE_NAME - 1);
    new_entry.inode_no = target_inum;

    /* First scan for a previously deleted slot (inode_no == -1) to reuse */
    for (off = 0; off + ENTRY_SIZE <= dir.size; off += ENTRY_SIZE) {
        if (rw_data(&dir, off, (char *)&existing, ENTRY_SIZE, 0) != ENTRY_SIZE) {
            return -1;
        }
        if (existing.inode_no == INVALID_INODE) {
            if (rw_data(&dir, off, (char *)&new_entry, ENTRY_SIZE, 1) == ENTRY_SIZE) {
                return 0;
            }
            return -1;
        }
    }

    /* No free slot found: append a new entry at the end of the directory */
    if (dir.size + ENTRY_SIZE > MAX_FILE_SIZE) {
        return -1;
    }
    if (rw_data(&dir, dir.size, (char *)&new_entry, ENTRY_SIZE, 1) != ENTRY_SIZE) {
        rw_inode_entry(dir_inum, &dir, 1);
        return -1;
    }
    dir.size += ENTRY_SIZE;
    return rw_inode_entry(dir_inum, &dir, 1);
}

/* Remove name from directory dir_inum by marking its slot free (inode_no = -1) */
static int dir_remove(int dir_inum, const char *name) {
    inode_t dir;
    dir_entry_t entry;
    int off;

    if (rw_inode_entry(dir_inum, &dir, 0) != 0 || dir.type != DIRECTORY) {
        return -1;
    }

    for (off = 0; off + ENTRY_SIZE <= dir.size; off += ENTRY_SIZE) {
        if (rw_data(&dir, off, (char *)&entry, ENTRY_SIZE, 0) != ENTRY_SIZE) {
            return -1;
        }
        if (entry.inode_no != INVALID_INODE && strcmp(entry.name, name) == 0) {
            memset(&entry, 0, sizeof(entry));
            entry.inode_no = INVALID_INODE;
            if (rw_data(&dir, off, (char *)&entry, ENTRY_SIZE, 1) == ENTRY_SIZE) {
                return 0;
            }
            return -1;
        }
    }
    return -1;
}

/* Check whether a directory contains only "." and ".." */
static int is_dir_empty(int dir_inum) {
    inode_t dir;
    dir_entry_t entry;
    int off;

    if (rw_inode_entry(dir_inum, &dir, 0) != 0 || dir.type != DIRECTORY) {
        return 0;
    }

    for (off = 0; off + ENTRY_SIZE <= dir.size; off += ENTRY_SIZE) {
        if (rw_data(&dir, off, (char *)&entry, ENTRY_SIZE, 0) != ENTRY_SIZE) {
            return 0;
        }
        if (entry.inode_no != INVALID_INODE && !is_dot_name(entry.name)) {
            return 0;
        }
    }
    return 1;
}

/* Open disk.img and auto-mount if block 0 holds a valid superblock */
void fs_init(void) {
    char buf[BLOCK_SIZE];

    block_init();
    fs_mounted = 0;
    current_dir_inode = INVALID_INODE;

    if (block_read(0, buf) != 0) {
        return;
    }
    memcpy(&sb, buf, sizeof(sb));

    if (sb.magic == FS_MAGIC && sb.fs_size == FS_SIZE) {
        fs_mounted = 1;
        current_dir_inode = sb.root_inode;
    } else {
        printf("Note: disk.img is not formatted yet. Run 'mkfs' first.\n");
    }
}

/* Format disk.img with a fresh superblock, bitmaps, inode table, and root directory */
int fs_mkfs(void) {
    char sb_buf[BLOCK_SIZE];
    inode_t root_ino;
    inode_t empty_ino;
    int inode_table_blocks;
    int root_blk;
    int i;

    /* Compute the fixed disk layout regions */
    inode_table_blocks = (NUM_INODES * (int)sizeof(inode_t) + BLOCK_SIZE - 1) / BLOCK_SIZE;

    sb.magic = FS_MAGIC;
    sb.fs_size = FS_SIZE;
    sb.inode_bitmap_start = 1;
    sb.data_bitmap_start = 2;
    sb.inode_table_start = 3;
    sb.data_blocks_start = 3 + inode_table_blocks;
    sb.num_inodes = NUM_INODES;
    sb.num_data_blocks = FS_SIZE - sb.data_blocks_start;
    sb.root_inode = 0;

    /* Write the zero-padded superblock into block 0 */
    memset(sb_buf, 0, BLOCK_SIZE);
    memcpy(sb_buf, &sb, sizeof(sb));
    if (block_write(0, sb_buf) != 0) {
        return -1;
    }

    /* Zero both bitmaps (inode bitmap in block 1, data bitmap in block 2) */
    for (i = 1; i < sb.inode_table_start; i++) {
        if (zero_block(i) != 0) {
            return -1;
        }
    }

    /* Mark every inode in the inode table as FREE_INODE */
    reset_inode(&empty_ino, FREE_INODE);
    for (i = 0; i < sb.num_inodes; i++) {
        if (rw_inode_entry(i, &empty_ino, 1) != 0) {
            return -1;
        }
    }

    /* Allocate root inode (expected to be 0) and its first data block */
    if (bitmap_alloc(sb.inode_bitmap_start, sb.num_inodes) != 0) {
        return -1;
    }
    root_blk = alloc_block();
    if (root_blk == INVALID_BLOCK) {
        return -1;
    }

    /* Fill root's block with "." and ".." both pointing to inode 0 */
    if (init_dir_block(root_blk, 0, 0) != 0) {
        return -1;
    }

    /* Save root inode metadata */
    reset_inode(&root_ino, DIRECTORY);
    root_ino.links = 2;
    root_ino.size = 2 * ENTRY_SIZE;
    root_ino.num_blocks = 1;
    root_ino.direct[0] = root_blk;
    if (rw_inode_entry(0, &root_ino, 1) != 0) {
        return -1;
    }

    current_dir_inode = 0;
    fs_mounted = 1;
    return 0;
}

/* Create a new empty subdirectory inside the current directory */
int fs_mkdir(char *dirname) {
    inode_t parent;
    inode_t child;
    int child_inum;
    int child_blk;

    if (!fs_mounted || !valid_name(dirname) || is_dot_name(dirname)) {
        return -1;
    }
    if (dir_lookup(current_dir_inode, dirname) != INVALID_INODE) {
        return -1;
    }
    if (rw_inode_entry(current_dir_inode, &parent, 0) != 0 || parent.type != DIRECTORY) {
        return -1;
    }
    if (parent.links >= 127) {
        return -1;
    }

    /* Allocate an inode and one data block for the new directory */
    child_inum = bitmap_alloc(sb.inode_bitmap_start, sb.num_inodes);
    if (child_inum < 0) {
        return -1;
    }
    child_blk = alloc_block();
    if (child_blk == INVALID_BLOCK) {
        bitmap_free(sb.inode_bitmap_start, child_inum);
        return -1;
    }

    /* Initialize the new directory's "." and ".." entries */
    if (init_dir_block(child_blk, child_inum, current_dir_inode) != 0) {
        free_block(child_blk);
        bitmap_free(sb.inode_bitmap_start, child_inum);
        return -1;
    }

    /* Write the new directory's inode */
    reset_inode(&child, DIRECTORY);
    child.links = 2;
    child.size = 2 * ENTRY_SIZE;
    child.num_blocks = 1;
    child.direct[0] = child_blk;

    if (rw_inode_entry(child_inum, &child, 1) != 0) {
        free_block(child_blk);
        bitmap_free(sb.inode_bitmap_start, child_inum);
        return -1;
    }

    /* Add the new directory's name to the parent directory */
    if (dir_add(current_dir_inode, dirname, child_inum) != 0) {
        free_inode(child_inum, &child);
        return -1;
    }

    /* Re-read parent in case dir_add changed its size/num_blocks, then bump links */
    if (rw_inode_entry(current_dir_inode, &parent, 0) != 0) {
        dir_remove(current_dir_inode, dirname);
        free_inode(child_inum, &child);
        return -1;
    }
    parent.links++;
    return rw_inode_entry(current_dir_inode, &parent, 1);
}

/* Remove an empty subdirectory, freeing its data block, inode, and parent entry */
int fs_rmdir(char *dirname) {
    inode_t parent;
    inode_t target;
    int target_inum;

    if (!fs_mounted || !valid_name(dirname) || is_dot_name(dirname)) {
        return -1;
    }

    target_inum = dir_lookup(current_dir_inode, dirname);
    if (target_inum == INVALID_INODE || target_inum == sb.root_inode) {
        return -1;
    }
    if (rw_inode_entry(target_inum, &target, 0) != 0 || target.type != DIRECTORY) {
        return -1;
    }

    /* Only empty directories (containing just "." and "..") can be removed */
    if (!is_dir_empty(target_inum)) {
        return -1;
    }

    /* Remove the entry from the parent directory first */
    if (dir_remove(current_dir_inode, dirname) != 0) {
        return -1;
    }

    /* Decrement parent link count because child's ".." no longer points to it */
    if (rw_inode_entry(current_dir_inode, &parent, 0) == 0 && parent.links > 0) {
        parent.links--;
        rw_inode_entry(current_dir_inode, &parent, 1);
    }

    /* Return the removed directory's data block(s) and inode slot to the bitmaps */
    free_inode(target_inum, &target);
    return 0;
}

/* Change the current working directory to dirname (supports "." and "..") */
int fs_cd(char *dirname) {
    inode_t target;
    int target_inum;

    if (!fs_mounted || !valid_name(dirname)) {
        return -1;
    }

    target_inum = dir_lookup(current_dir_inode, dirname);
    if (target_inum == INVALID_INODE) {
        return -1;
    }
    if (rw_inode_entry(target_inum, &target, 0) != 0 || target.type != DIRECTORY) {
        return -1;
    }

    current_dir_inode = target_inum;
    return 0;
}

/* Directly read current_dir_inode and print every active entry with its inode number */
int fs_ls(void) {
    inode_t dir;
    dir_entry_t entry;
    int off;

    if (!fs_mounted) {
        return -1;
    }
    if (rw_inode_entry(current_dir_inode, &dir, 0) != 0 || dir.type != DIRECTORY) {
        return -1;
    }

    for (off = 0; off + ENTRY_SIZE <= dir.size; off += ENTRY_SIZE) {
        if (rw_data(&dir, off, (char *)&entry, ENTRY_SIZE, 0) != ENTRY_SIZE) {
            return -1;
        }
        if (entry.inode_no != INVALID_INODE) {
            printf("%s (inode %d)\n", entry.name, entry.inode_no);
        }
    }
    return 0;
}
