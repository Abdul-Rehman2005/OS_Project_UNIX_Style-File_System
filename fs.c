#include <stdio.h>
#include <string.h>
#include "block.h"
#include "fs.h"

#define BITS_PER_BLOCK (BLOCK_SIZE * 8)

static superblock_t sb;
static fd_entry_t fd_table[MAX_OPEN_FILES];
static int current_dir_inode = INVALID_INODE;
static int fs_mounted = 0;

static void clear_fd_table(void) {
    int i;

    for (i = 0; i < MAX_OPEN_FILES; i++) {
        fd_table[i].in_use = 0;
        fd_table[i].inode_no = INVALID_INODE;
        fd_table[i].offset = 0;
        fd_table[i].flags = 0;
    }
}

static int is_valid_name(const char *name) {
    if (name == NULL || name[0] == '\0') {
        return 0;
    }
    return (int)strlen(name) < MAX_FILE_NAME;
}

static int is_dot_name(const char *name) {
    return strcmp(name, ".") == 0 || strcmp(name, "..") == 0;
}

static int is_valid_fd(int fd) {
    return fd >= 0 && fd < MAX_OPEN_FILES && fd_table[fd].in_use;
}

static void init_empty_inode(inode_t *inode, short type) {
    int i;

    inode->type = type;
    inode->links = 0;
    inode->pad1 = 0;
    inode->size = 0;
    inode->num_blocks = 0;
    for (i = 0; i < DIRECT_BLOCKS; i++) {
        inode->direct[i] = INVALID_BLOCK;
    }
    inode->indirect = INVALID_BLOCK;
    inode->pad2[0] = 0;
    inode->pad2[1] = 0;
}

static int save_superblock(void) {
    char buf[BLOCK_SIZE];

    memset(buf, 0, BLOCK_SIZE);
    memcpy(buf, &sb, sizeof(superblock_t));
    return block_write(0, buf);
}

static int zero_block(int disk_block) {
    char buf[BLOCK_SIZE];

    memset(buf, 0, BLOCK_SIZE);
    return block_write(disk_block, buf);
}

static int bitmap_alloc(int start_blk, int max_items) {
    char buf[BLOCK_SIZE];
    int loaded_blk = -1;
    int item;

    for (item = 0; item < max_items; item++) {
        int blk = start_blk + (item / BITS_PER_BLOCK);
        int bit_in_blk = item % BITS_PER_BLOCK;
        int byte_idx = bit_in_blk / 8;
        int bit_idx = bit_in_blk % 8;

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
            return item;
        }
    }
    return -1;
}

static void bitmap_free(int start_blk, int index) {
    char buf[BLOCK_SIZE];
    int blk;
    int bit_in_blk;
    int byte_idx;
    int bit_idx;

    if (index < 0) {
        return;
    }

    blk = start_blk + (index / BITS_PER_BLOCK);
    bit_in_blk = index % BITS_PER_BLOCK;
    byte_idx = bit_in_blk / 8;
    bit_idx = bit_in_blk % 8;

    if (block_read(blk, buf) != 0) {
        return;
    }
    buf[byte_idx] = (char)((unsigned char)buf[byte_idx] & ~(1 << bit_idx));
    block_write(blk, buf);
}

static int bitmap_count_free(int start_blk, int max_items) {
    char buf[BLOCK_SIZE];
    int loaded_blk = -1;
    int free_count = 0;
    int item;

    for (item = 0; item < max_items; item++) {
        int blk = start_blk + (item / BITS_PER_BLOCK);
        int bit_in_blk = item % BITS_PER_BLOCK;
        int byte_idx = bit_in_blk / 8;
        int bit_idx = bit_in_blk % 8;

        if (blk != loaded_blk) {
            if (block_read(blk, buf) != 0) {
                return 0;
            }
            loaded_blk = blk;
        }

        if (((unsigned char)buf[byte_idx] & (1 << bit_idx)) == 0) {
            free_count++;
        }
    }
    return free_count;
}

static int alloc_data_block(void) {
    int idx = bitmap_alloc(sb.data_bitmap_start, sb.num_data_blocks);

    if (idx < 0) {
        return INVALID_BLOCK;
    }
    return sb.data_blocks_start + idx;
}

static void free_data_block(int disk_block) {
    if (disk_block < sb.data_blocks_start || disk_block >= sb.fs_size) {
        return;
    }
    bitmap_free(sb.data_bitmap_start, disk_block - sb.data_blocks_start);
}

static int alloc_zeroed_data_block(void) {
    int new_blk = alloc_data_block();

    if (new_blk == INVALID_BLOCK) {
        return INVALID_BLOCK;
    }
    if (zero_block(new_blk) != 0) {
        free_data_block(new_blk);
        return INVALID_BLOCK;
    }
    return new_blk;
}

static int read_inode(int inum, inode_t *inode) {
    char buf[BLOCK_SIZE];
    int per_block = BLOCK_SIZE / (int)sizeof(inode_t);
    int blk;
    int offset;

    if (inode == NULL || inum < 0 || inum >= sb.num_inodes) {
        return -1;
    }

    blk = sb.inode_table_start + (inum / per_block);
    offset = (inum % per_block) * (int)sizeof(inode_t);

    if (block_read(blk, buf) != 0) {
        return -1;
    }
    memcpy(inode, buf + offset, sizeof(inode_t));
    return 0;
}

static int write_inode(int inum, inode_t *inode) {
    char buf[BLOCK_SIZE];
    int per_block = BLOCK_SIZE / (int)sizeof(inode_t);
    int blk;
    int offset;

    if (inode == NULL || inum < 0 || inum >= sb.num_inodes) {
        return -1;
    }

    blk = sb.inode_table_start + (inum / per_block);
    offset = (inum % per_block) * (int)sizeof(inode_t);

    if (block_read(blk, buf) != 0) {
        return -1;
    }
    memcpy(buf + offset, inode, sizeof(inode_t));
    return block_write(blk, buf);
}

static void release_inode_slot(int inum) {
    inode_t empty;

    init_empty_inode(&empty, FREE_INODE);
    write_inode(inum, &empty);
    bitmap_free(sb.inode_bitmap_start, inum);
}

static int get_or_alloc_block(inode_t *inode, int logical_idx, int allocate) {
    int ind_ptrs[PTRS_PER_BLOCK];
    int ind_idx;
    int new_blk;
    int i;

    if (inode == NULL || logical_idx < 0 || logical_idx >= MAX_FILE_BLOCKS) {
        return INVALID_BLOCK;
    }

    if (logical_idx < DIRECT_BLOCKS) {
        if (inode->direct[logical_idx] != INVALID_BLOCK) {
            return inode->direct[logical_idx];
        }
        if (!allocate) {
            return INVALID_BLOCK;
        }
        new_blk = alloc_zeroed_data_block();
        if (new_blk == INVALID_BLOCK) {
            return INVALID_BLOCK;
        }
        inode->direct[logical_idx] = new_blk;
        inode->num_blocks++;
        return new_blk;
    }

    ind_idx = logical_idx - DIRECT_BLOCKS;
    if (inode->indirect == INVALID_BLOCK) {
        if (!allocate) {
            return INVALID_BLOCK;
        }
        new_blk = alloc_data_block();
        if (new_blk == INVALID_BLOCK) {
            return INVALID_BLOCK;
        }
        for (i = 0; i < PTRS_PER_BLOCK; i++) {
            ind_ptrs[i] = INVALID_BLOCK;
        }
        if (block_write(new_blk, (char *)ind_ptrs) != 0) {
            free_data_block(new_blk);
            return INVALID_BLOCK;
        }
        inode->indirect = new_blk;
        inode->num_blocks++;
    }

    if (block_read(inode->indirect, (char *)ind_ptrs) != 0) {
        return INVALID_BLOCK;
    }
    if (ind_ptrs[ind_idx] != INVALID_BLOCK) {
        return ind_ptrs[ind_idx];
    }
    if (!allocate) {
        return INVALID_BLOCK;
    }

    new_blk = alloc_zeroed_data_block();
    if (new_blk == INVALID_BLOCK) {
        return INVALID_BLOCK;
    }
    ind_ptrs[ind_idx] = new_blk;
    if (block_write(inode->indirect, (char *)ind_ptrs) != 0) {
        free_data_block(new_blk);
        return INVALID_BLOCK;
    }
    inode->num_blocks++;
    return new_blk;
}

static void free_all_inode_blocks(inode_t *inode) {
    int ind_ptrs[PTRS_PER_BLOCK];
    int i;

    if (inode == NULL) {
        return;
    }

    for (i = 0; i < DIRECT_BLOCKS; i++) {
        if (inode->direct[i] != INVALID_BLOCK) {
            free_data_block(inode->direct[i]);
            inode->direct[i] = INVALID_BLOCK;
        }
    }

    if (inode->indirect != INVALID_BLOCK) {
        if (block_read(inode->indirect, (char *)ind_ptrs) == 0) {
            for (i = 0; i < PTRS_PER_BLOCK; i++) {
                if (ind_ptrs[i] != INVALID_BLOCK) {
                    free_data_block(ind_ptrs[i]);
                }
            }
        }
        free_data_block(inode->indirect);
        inode->indirect = INVALID_BLOCK;
    }

    inode->num_blocks = 0;
    inode->size = 0;
}

static int is_inode_open(int inum) {
    int i;

    for (i = 0; i < MAX_OPEN_FILES; i++) {
        if (fd_table[i].in_use && fd_table[i].inode_no == inum) {
            return 1;
        }
    }
    return 0;
}

static void free_inode_if_unused(int inum) {
    inode_t inode;

    if (read_inode(inum, &inode) != 0) {
        return;
    }
    if (inode.type != FREE_INODE && inode.links == 0 && !is_inode_open(inum)) {
        free_all_inode_blocks(&inode);
        release_inode_slot(inum);
    }
}

static int write_bytes_to_inode(inode_t *inode, int offset, const char *src, int count) {
    char blk_buf[BLOCK_SIZE];
    int done = 0;

    while (done < count) {
        int logical_blk = (offset + done) / BLOCK_SIZE;
        int blk_off = (offset + done) % BLOCK_SIZE;
        int chunk = BLOCK_SIZE - blk_off;
        int disk_blk;

        if (chunk > count - done) {
            chunk = count - done;
        }

        disk_blk = get_or_alloc_block(inode, logical_blk, 1);
        if (disk_blk == INVALID_BLOCK) {
            return -1;
        }
        if (chunk < BLOCK_SIZE && block_read(disk_blk, blk_buf) != 0) {
            return -1;
        }
        if (src == NULL) {
            memset(blk_buf + blk_off, 0, (size_t)chunk);
        } else {
            memcpy(blk_buf + blk_off, src + done, (size_t)chunk);
        }
        if (block_write(disk_blk, blk_buf) != 0) {
            return -1;
        }
        done += chunk;
    }
    return 0;
}

static int read_bytes_from_inode(inode_t *inode, int offset, char *dst, int count) {
    char blk_buf[BLOCK_SIZE];
    int done = 0;

    while (done < count) {
        int logical_blk = (offset + done) / BLOCK_SIZE;
        int blk_off = (offset + done) % BLOCK_SIZE;
        int chunk = BLOCK_SIZE - blk_off;
        int disk_blk;

        if (chunk > count - done) {
            chunk = count - done;
        }

        disk_blk = get_or_alloc_block(inode, logical_blk, 0);
        if (disk_blk == INVALID_BLOCK) {
            memset(dst + done, 0, (size_t)chunk);
        } else {
            if (block_read(disk_blk, blk_buf) != 0) {
                return -1;
            }
            memcpy(dst + done, blk_buf + blk_off, (size_t)chunk);
        }
        done += chunk;
    }
    return done;
}

static int init_dir_block(int disk_blk, int self_inum, int parent_inum) {
    char blk_buf[BLOCK_SIZE];
    dir_entry_t entries[2];

    memset(blk_buf, 0, BLOCK_SIZE);
    memset(entries, 0, sizeof(entries));
    strcpy(entries[0].name, ".");
    entries[0].inode_no = self_inum;
    strcpy(entries[1].name, "..");
    entries[1].inode_no = parent_inum;
    memcpy(blk_buf, entries, sizeof(entries));
    return block_write(disk_blk, blk_buf);
}

static int dir_lookup(int dir_inum, const char *name) {
    inode_t dir;
    dir_entry_t entry;
    int entry_size = (int)sizeof(dir_entry_t);
    int off;

    if (!is_valid_name(name)) {
        return INVALID_INODE;
    }
    if (read_inode(dir_inum, &dir) != 0 || dir.type != DIRECTORY) {
        return INVALID_INODE;
    }

    for (off = 0; off + entry_size <= dir.size; off += entry_size) {
        if (read_bytes_from_inode(&dir, off, (char *)&entry, entry_size) != entry_size) {
            return INVALID_INODE;
        }
        if (entry.inode_no != INVALID_INODE && strcmp(entry.name, name) == 0) {
            return entry.inode_no;
        }
    }
    return INVALID_INODE;
}

static int dir_add_entry(int dir_inum, const char *name, int target_inum) {
    inode_t dir;
    dir_entry_t existing;
    dir_entry_t new_entry;
    int entry_size = (int)sizeof(dir_entry_t);
    int off;

    if (!is_valid_name(name)) {
        return -1;
    }
    if (read_inode(dir_inum, &dir) != 0 || dir.type != DIRECTORY) {
        return -1;
    }

    memset(&new_entry, 0, sizeof(dir_entry_t));
    strncpy(new_entry.name, name, MAX_FILE_NAME - 1);
    new_entry.inode_no = target_inum;

    for (off = 0; off + entry_size <= dir.size; off += entry_size) {
        if (read_bytes_from_inode(&dir, off, (char *)&existing, entry_size) != entry_size) {
            return -1;
        }
        if (existing.inode_no == INVALID_INODE) {
            return write_bytes_to_inode(&dir, off, (char *)&new_entry, entry_size);
        }
    }

    if (dir.size + entry_size > MAX_FILE_SIZE) {
        return -1;
    }
    if (write_bytes_to_inode(&dir, dir.size, (char *)&new_entry, entry_size) != 0) {
        write_inode(dir_inum, &dir);
        return -1;
    }
    dir.size += entry_size;
    return write_inode(dir_inum, &dir);
}

static int dir_remove_entry(int dir_inum, const char *name) {
    inode_t dir;
    dir_entry_t entry;
    int entry_size = (int)sizeof(dir_entry_t);
    int off;

    if (!is_valid_name(name)) {
        return -1;
    }
    if (read_inode(dir_inum, &dir) != 0 || dir.type != DIRECTORY) {
        return -1;
    }

    for (off = 0; off + entry_size <= dir.size; off += entry_size) {
        if (read_bytes_from_inode(&dir, off, (char *)&entry, entry_size) != entry_size) {
            return -1;
        }
        if (entry.inode_no != INVALID_INODE && strcmp(entry.name, name) == 0) {
            memset(&entry, 0, sizeof(dir_entry_t));
            entry.inode_no = INVALID_INODE;
            return write_bytes_to_inode(&dir, off, (char *)&entry, entry_size);
        }
    }
    return -1;
}

static int is_dir_empty(int dir_inum) {
    inode_t dir;
    dir_entry_t entry;
    int entry_size = (int)sizeof(dir_entry_t);
    int off;

    if (read_inode(dir_inum, &dir) != 0 || dir.type != DIRECTORY) {
        return 0;
    }

    for (off = 0; off + entry_size <= dir.size; off += entry_size) {
        if (read_bytes_from_inode(&dir, off, (char *)&entry, entry_size) != entry_size) {
            return 0;
        }
        if (entry.inode_no != INVALID_INODE && !is_dot_name(entry.name)) {
            return 0;
        }
    }
    return 1;
}

static int count_new_blocks_needed(inode_t *inode, int first_blk, int last_blk) {
    int ind_ptrs[PTRS_PER_BLOCK];
    int ind_loaded = 0;
    int need_indirect_blk = 0;
    int needed = 0;
    int blk;

    for (blk = first_blk; blk <= last_blk; blk++) {
        if (blk < DIRECT_BLOCKS) {
            if (inode->direct[blk] == INVALID_BLOCK) {
                needed++;
            }
            continue;
        }

        if (inode->indirect == INVALID_BLOCK) {
            if (!need_indirect_blk) {
                need_indirect_blk = 1;
                needed++;
            }
            needed++;
            continue;
        }

        if (!ind_loaded) {
            if (block_read(inode->indirect, (char *)ind_ptrs) != 0) {
                return -1;
            }
            ind_loaded = 1;
        }
        if (ind_ptrs[blk - DIRECT_BLOCKS] == INVALID_BLOCK) {
            needed++;
        }
    }

    return needed;
}

void fs_init(void) {
    char buf[BLOCK_SIZE];

    block_init();
    clear_fd_table();
    fs_mounted = 0;
    current_dir_inode = INVALID_INODE;

    if (block_read(0, buf) != 0) {
        return;
    }
    memcpy(&sb, buf, sizeof(superblock_t));

    if (sb.magic == FS_MAGIC && sb.fs_size == FS_SIZE) {
        fs_mounted = 1;
        current_dir_inode = sb.root_inode;
    }
}

int fs_mkfs(void) {
    int inode_bitmap_blocks = (NUM_INODES + BITS_PER_BLOCK - 1) / BITS_PER_BLOCK;
    int data_bitmap_blocks = (FS_SIZE + BITS_PER_BLOCK - 1) / BITS_PER_BLOCK;
    int inode_table_blocks = (NUM_INODES * (int)sizeof(inode_t) + BLOCK_SIZE - 1) / BLOCK_SIZE;
    int root_inum;
    int root_blk;
    int i;
    inode_t inode;

    sb.magic = FS_MAGIC;
    sb.fs_size = FS_SIZE;
    sb.inode_bitmap_start = 1;
    sb.data_bitmap_start = sb.inode_bitmap_start + inode_bitmap_blocks;
    sb.inode_table_start = sb.data_bitmap_start + data_bitmap_blocks;
    sb.data_blocks_start = sb.inode_table_start + inode_table_blocks;
    sb.num_inodes = NUM_INODES;
    sb.num_data_blocks = FS_SIZE - sb.data_blocks_start;
    sb.root_inode = 0;

    if (sb.num_data_blocks <= 0 || save_superblock() != 0) {
        return -1;
    }

    for (i = 0; i < inode_bitmap_blocks; i++) {
        if (zero_block(sb.inode_bitmap_start + i) != 0) {
            return -1;
        }
    }
    for (i = 0; i < data_bitmap_blocks; i++) {
        if (zero_block(sb.data_bitmap_start + i) != 0) {
            return -1;
        }
    }

    init_empty_inode(&inode, FREE_INODE);
    for (i = 0; i < sb.num_inodes; i++) {
        if (write_inode(i, &inode) != 0) {
            return -1;
        }
    }

    root_inum = bitmap_alloc(sb.inode_bitmap_start, sb.num_inodes);
    if (root_inum != 0) {
        return -1;
    }
    root_blk = alloc_data_block();
    if (root_blk == INVALID_BLOCK || init_dir_block(root_blk, root_inum, root_inum) != 0) {
        return -1;
    }

    init_empty_inode(&inode, DIRECTORY);
    inode.links = 2;
    inode.size = 2 * (int)sizeof(dir_entry_t);
    inode.num_blocks = 1;
    inode.direct[0] = root_blk;
    if (write_inode(root_inum, &inode) != 0) {
        return -1;
    }

    clear_fd_table();
    current_dir_inode = root_inum;
    fs_mounted = 1;
    return 0;
}

int fs_stat(char *filename, fileStat *buf) {
    int inum;
    inode_t inode;

    if (!fs_mounted || buf == NULL || !is_valid_name(filename)) {
        return -1;
    }

    inum = dir_lookup(current_dir_inode, filename);
    if (inum == INVALID_INODE || read_inode(inum, &inode) != 0) {
        return -1;
    }

    buf->inodeNo = inum;
    buf->type = (int)inode.type;
    buf->links = (int)inode.links;
    buf->size = inode.size;
    buf->numBlocks = inode.num_blocks;
    return 0;
}

int fs_mkdir(char *dirname) {
    inode_t parent;
    inode_t new_dir;
    int new_inum;
    int new_blk;

    if (!fs_mounted || !is_valid_name(dirname) || is_dot_name(dirname)) {
        return -1;
    }
    if (dir_lookup(current_dir_inode, dirname) != INVALID_INODE) {
        return -1;
    }
    if (read_inode(current_dir_inode, &parent) != 0 || parent.type != DIRECTORY) {
        return -1;
    }
    if (parent.links >= 127) {
        return -1;
    }

    new_inum = bitmap_alloc(sb.inode_bitmap_start, sb.num_inodes);
    if (new_inum < 0) {
        return -1;
    }
    new_blk = alloc_data_block();
    if (new_blk == INVALID_BLOCK) {
        bitmap_free(sb.inode_bitmap_start, new_inum);
        return -1;
    }
    if (init_dir_block(new_blk, new_inum, current_dir_inode) != 0) {
        free_data_block(new_blk);
        bitmap_free(sb.inode_bitmap_start, new_inum);
        return -1;
    }

    init_empty_inode(&new_dir, DIRECTORY);
    new_dir.links = 2;
    new_dir.size = 2 * (int)sizeof(dir_entry_t);
    new_dir.num_blocks = 1;
    new_dir.direct[0] = new_blk;

    if (write_inode(new_inum, &new_dir) != 0 || dir_add_entry(current_dir_inode, dirname, new_inum) != 0) {
        free_data_block(new_blk);
        release_inode_slot(new_inum);
        return -1;
    }

    if (read_inode(current_dir_inode, &parent) != 0) {
        dir_remove_entry(current_dir_inode, dirname);
        free_data_block(new_blk);
        release_inode_slot(new_inum);
        return -1;
    }

    parent.links++;
    if (write_inode(current_dir_inode, &parent) != 0) {
        return -1;
    }
    return 0;
}

int fs_rmdir(char *dirname) {
    inode_t parent;
    inode_t target;
    int target_inum;

    if (!fs_mounted || !is_valid_name(dirname) || is_dot_name(dirname)) {
        return -1;
    }

    target_inum = dir_lookup(current_dir_inode, dirname);
    if (target_inum == INVALID_INODE || target_inum == sb.root_inode) {
        return -1;
    }
    if (read_inode(target_inum, &target) != 0 || target.type != DIRECTORY) {
        return -1;
    }
    if (is_inode_open(target_inum) || !is_dir_empty(target_inum)) {
        return -1;
    }
    if (dir_remove_entry(current_dir_inode, dirname) != 0) {
        return -1;
    }

    if (read_inode(current_dir_inode, &parent) == 0 && parent.links > 0) {
        parent.links--;
        write_inode(current_dir_inode, &parent);
    }

    free_all_inode_blocks(&target);
    release_inode_slot(target_inum);
    return 0;
}

int fs_cd(char *dirname) {
    inode_t target;
    int target_inum;

    if (!fs_mounted || !is_valid_name(dirname)) {
        return -1;
    }

    target_inum = dir_lookup(current_dir_inode, dirname);
    if (target_inum == INVALID_INODE) {
        return -1;
    }
    if (read_inode(target_inum, &target) != 0 || target.type != DIRECTORY) {
        return -1;
    }

    current_dir_inode = target_inum;
    return 0;
}

int fs_open(char *filename, int flags) {
    int fd;
    int inum;
    inode_t inode;

    if (!fs_mounted || !is_valid_name(filename)) {
        return -1;
    }
    if (flags != FS_O_RDONLY && flags != FS_O_WRONLY && flags != FS_O_RDWR) {
        return -1;
    }

    for (fd = 0; fd < MAX_OPEN_FILES; fd++) {
        if (!fd_table[fd].in_use) {
            break;
        }
    }
    if (fd == MAX_OPEN_FILES) {
        return -1;
    }

    inum = dir_lookup(current_dir_inode, filename);
    if (inum == INVALID_INODE) {
        if (flags == FS_O_RDONLY || is_dot_name(filename)) {
            return -1;
        }

        inum = bitmap_alloc(sb.inode_bitmap_start, sb.num_inodes);
        if (inum < 0) {
            return -1;
        }

        init_empty_inode(&inode, FILE_TYPE);
        inode.links = 1;
        if (write_inode(inum, &inode) != 0 || dir_add_entry(current_dir_inode, filename, inum) != 0) {
            release_inode_slot(inum);
            return -1;
        }
    } else {
        if (read_inode(inum, &inode) != 0) {
            return -1;
        }
        if (inode.type == DIRECTORY && flags != FS_O_RDONLY) {
            return -1;
        }
    }

    fd_table[fd].in_use = 1;
    fd_table[fd].inode_no = inum;
    fd_table[fd].offset = 0;
    fd_table[fd].flags = flags;
    return fd;
}

int fs_close(int fd) {
    int inum;

    if (!fs_mounted || !is_valid_fd(fd)) {
        return -1;
    }

    inum = fd_table[fd].inode_no;
    fd_table[fd].in_use = 0;
    fd_table[fd].inode_no = INVALID_INODE;
    fd_table[fd].offset = 0;
    fd_table[fd].flags = 0;

    free_inode_if_unused(inum);
    return 0;
}

int fs_read(int fd, char *buf, int count) {
    inode_t inode;
    int offset;
    int to_read;
    int bytes_read;

    if (!fs_mounted || buf == NULL || count < 0 || !is_valid_fd(fd)) {
        return -1;
    }
    if (fd_table[fd].flags == FS_O_WRONLY) {
        return -1;
    }
    if (read_inode(fd_table[fd].inode_no, &inode) != 0) {
        return -1;
    }

    offset = fd_table[fd].offset;
    if (offset >= inode.size || count == 0) {
        return 0;
    }

    to_read = count;
    if (to_read > inode.size - offset) {
        to_read = inode.size - offset;
    }

    bytes_read = read_bytes_from_inode(&inode, offset, buf, to_read);
    if (bytes_read < 0) {
        return -1;
    }

    fd_table[fd].offset = offset + bytes_read;
    return bytes_read;
}

int fs_lseek(int fd, int offset) {
    if (!fs_mounted || offset < 0 || !is_valid_fd(fd)) {
        return -1;
    }

    fd_table[fd].offset = offset;
    return offset;
}

int fs_write(int fd, char *buf, int count) {
    inode_t inode;
    int offset;
    int first_blk;
    int last_blk;
    int needed;

    if (!fs_mounted || buf == NULL || count < 0 || !is_valid_fd(fd)) {
        return -1;
    }
    if (fd_table[fd].flags == FS_O_RDONLY) {
        return -1;
    }
    if (read_inode(fd_table[fd].inode_no, &inode) != 0 || inode.type != FILE_TYPE) {
        return -1;
    }
    if (count == 0) {
        return 0;
    }

    offset = fd_table[fd].offset;
    if (offset < 0 || (long long)offset + count > MAX_FILE_SIZE) {
        return -1;
    }

    first_blk = (offset > inode.size ? inode.size : offset) / BLOCK_SIZE;
    last_blk = (offset + count - 1) / BLOCK_SIZE;
    needed = count_new_blocks_needed(&inode, first_blk, last_blk);
    if (needed < 0 || needed > bitmap_count_free(sb.data_bitmap_start, sb.num_data_blocks)) {
        return -1;
    }

    if (offset > inode.size) {
        if (write_bytes_to_inode(&inode, inode.size, NULL, offset - inode.size) != 0) {
            write_inode(fd_table[fd].inode_no, &inode);
            return -1;
        }
    }

    if (write_bytes_to_inode(&inode, offset, buf, count) != 0) {
        write_inode(fd_table[fd].inode_no, &inode);
        return -1;
    }

    fd_table[fd].offset = offset + count;
    if (fd_table[fd].offset > inode.size) {
        inode.size = fd_table[fd].offset;
    }
    if (write_inode(fd_table[fd].inode_no, &inode) != 0) {
        return -1;
    }
    return count;
}

int fs_link(char *oldpath, char *newpath) {
    int target_inum;
    inode_t inode;

    if (!fs_mounted || !is_valid_name(oldpath) || !is_valid_name(newpath) || is_dot_name(newpath)) {
        return -1;
    }

    target_inum = dir_lookup(current_dir_inode, oldpath);
    if (target_inum == INVALID_INODE) {
        return -1;
    }
    if (read_inode(target_inum, &inode) != 0 || inode.type != FILE_TYPE || inode.links >= 127) {
        return -1;
    }
    if (dir_lookup(current_dir_inode, newpath) != INVALID_INODE) {
        return -1;
    }
    if (dir_add_entry(current_dir_inode, newpath, target_inum) != 0) {
        return -1;
    }

    inode.links++;
    if (write_inode(target_inum, &inode) != 0) {
        dir_remove_entry(current_dir_inode, newpath);
        return -1;
    }
    return 0;
}

int fs_unlink(char *filename) {
    int target_inum;
    inode_t inode;

    if (!fs_mounted || !is_valid_name(filename) || is_dot_name(filename)) {
        return -1;
    }

    target_inum = dir_lookup(current_dir_inode, filename);
    if (target_inum == INVALID_INODE) {
        return -1;
    }
    if (read_inode(target_inum, &inode) != 0 || inode.type != FILE_TYPE) {
        return -1;
    }
    if (dir_remove_entry(current_dir_inode, filename) != 0) {
        return -1;
    }

    if (inode.links > 0) {
        inode.links--;
    }
    if (write_inode(target_inum, &inode) != 0) {
        return -1;
    }

    free_inode_if_unused(target_inum);
    return 0;
}
