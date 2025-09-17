#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdbool.h>
#include <time.h>
#include <unistd.h>    
#include <fcntl.h>     
#include <errno.h>     
#include <sys/types.h>  

// Constants
#define MAGIC_NUMBER 0xD34D
#define BLOCK_SIZE 4096
#define TOTAL_BLOCKS 64
#define INODE_SIZE 256
#define INODE_COUNT (5 * BLOCK_SIZE / INODE_SIZE)  // 5 blocks of inodes, 20 inodes per block = 80 inodes
#define SUPERBLOCK_IDX 0
#define INODE_BITMAP_IDX 1
#define DATA_BITMAP_IDX 2
#define INODE_TABLE_START_IDX 3
#define DATA_BLOCK_START_IDX 8
#define DATA_BLOCKS_COUNT (TOTAL_BLOCKS - DATA_BLOCK_START_IDX)
#define POINTERS_PER_BLOCK (BLOCK_SIZE / sizeof(uint32_t))  // Number of block pointers in a single block

// Structure definitions 
typedef struct {
    uint16_t magic;                  
    uint32_t block_size;             // Block size: 4 Bytes
    uint32_t total_blocks;           // Total number of blocks: 4 Bytes
    uint32_t inode_bitmap_block;     // Inode bitmap block number: 4 Bytes
    uint32_t data_bitmap_block;      // Data bitmap block number: 4 Bytes
    uint32_t inode_table_start;      // Inode table start block number: 4 Bytes
    uint32_t first_data_block;       // First data block number: 4 Bytes
    uint32_t inode_size;             // Inode size: 4 Bytes
    uint32_t inode_count;            
    uint8_t reserved[4058];          // Reserved: 4058 Bytes
} Superblock;

typedef struct {
    uint32_t mode;                   // Mode: 4 Bytes
    uint32_t uid;                    // User ID of the file owner: 4 Bytes
    uint32_t gid;                    // Group ID of the file owner: 4 Bytes
    uint32_t size;                   // File size in Bytes: 4 Bytes
    uint32_t atime;                  // Last access time: 4 Bytes
    uint32_t ctime;                  // Creation time: 4 Bytes
    uint32_t mtime;                  // Last modification time: 4 Bytes
    uint32_t dtime;                  // Deletion time: 4 Bytes
    uint32_t links_count;            // Number of hard links to this inode: 4 Bytes
    uint32_t blocks_count;           // Number of data blocks allocated to the file: 4 Bytes
    uint32_t direct_blocks[10];      // Direct block pointers: 40 Bytes (10 pointers * 4 Bytes)
    uint32_t indirect_block;         // Single Indirect block pointer: 4 Bytes
    uint32_t double_indirect_block;  // Double Indirect block pointer: 4 Bytes
    uint32_t triple_indirect_block;  // Triple Indirect block pointer: 4 Bytes
    uint8_t reserved[156];           // Reserved: 156 Bytes
} Inode;

// Global variables
int fs_image;  // File descriptor 
Superblock superblock;
uint8_t inode_bitmap[BLOCK_SIZE];
uint8_t data_bitmap[BLOCK_SIZE];
Inode inode_table[INODE_COUNT];
bool block_references[TOTAL_BLOCKS];
int block_reference_count[TOTAL_BLOCKS];
int errors_found = 0;
int errors_fixed = 0;

// Function prototypes
void read_superblock();
void read_bitmaps();
void read_inode_table();
void check_superblock();
void check_data_bitmap_consistency();
void check_inode_bitmap_consistency();
void check_for_duplicate_blocks();
void check_for_bad_blocks();
void check_indirect_block(uint32_t block_num, int inode_idx, const char* block_type);
void check_double_indirect_block(uint32_t block_num, int inode_idx);
void check_triple_indirect_block(uint32_t block_num, int inode_idx);
void read_block(uint32_t block_num, void* buffer);
void write_block(uint32_t block_num, void* buffer);
void update_bitmaps();
void write_superblock();
void write_bitmaps();
void write_inode_table();
bool is_bit_set(uint8_t *bitmap, int index);
void set_bit(uint8_t *bitmap, int index);
void clear_bit(uint8_t *bitmap, int index);
void print_report();

int main(int argc, char *argv[]) {
    
    const char *file_path = "vsfs.img";
    
    // Open the image
    fs_image = open(file_path, O_RDWR);
    if (fs_image == -1) {
        perror("Failed to open file system image");
        return 1;
    }

    printf("VSFSck: Starting file system check on %s\n", file_path);
    
    // Read superblock, bitmaps, and inode table
    read_superblock();
    read_bitmaps();
    read_inode_table();

    // Initializing br array
    memset(block_references, 0, sizeof(block_references));
    memset(block_reference_count, 0, sizeof(block_reference_count));

    check_superblock();
    check_data_bitmap_consistency();
    check_inode_bitmap_consistency();
    check_for_duplicate_blocks();
    check_for_bad_blocks();

    // Write back fixed data 
    if (errors_fixed > 0) {
        write_superblock();
        write_bitmaps();
        write_inode_table();
        printf("Successfully fixed %d errors.\n", errors_fixed);
    }

    // final report
    print_report();

    close(fs_image);
    return 0;
}

void read_superblock() {
    off_t offset = lseek(fs_image, SUPERBLOCK_IDX * BLOCK_SIZE, SEEK_SET);
    if (offset == -1) {
        perror("Failed to seek to superblock");
        exit(1);
    }
    
    ssize_t read_bytes = read(fs_image, &superblock, sizeof(Superblock));
    if (read_bytes != sizeof(Superblock)) {
        perror("Failed to read superblock");
        exit(1);
    }
}

void read_bitmaps() {
    // Read inode bitmap
    off_t offset = lseek(fs_image, superblock.inode_bitmap_block * BLOCK_SIZE, SEEK_SET);
    if (offset == -1) {
        perror("Failed to seek to inode bitmap");
        exit(1);
    }
    
    if (read(fs_image, inode_bitmap, BLOCK_SIZE) != BLOCK_SIZE) {
        perror("Failed to read inode bitmap");
        exit(1);
    }

    // Read data bitmap
    offset = lseek(fs_image, superblock.data_bitmap_block * BLOCK_SIZE, SEEK_SET);
    if (offset == -1) {
        perror("Failed to seek to data bitmap");
        exit(1);
    }
    
    if (read(fs_image, data_bitmap, BLOCK_SIZE) != BLOCK_SIZE) {
        perror("Failed to read data bitmap");
        exit(1);
    }
}

void read_inode_table() {
    off_t offset = lseek(fs_image, superblock.inode_table_start * BLOCK_SIZE, SEEK_SET);
    if (offset == -1) {
        perror("Failed to seek to inode table");
        exit(1);
    }
    
    size_t total_size = sizeof(Inode) * INODE_COUNT;
    ssize_t read_bytes = read(fs_image, inode_table, total_size);
    if (read_bytes != total_size) {
        perror("Failed to read inode table");
        exit(1);
    }
}

void read_block(uint32_t block_num, void* buffer) {
    off_t offset = lseek(fs_image, block_num * BLOCK_SIZE, SEEK_SET);
    if (offset == -1) {
        perror("Failed to seek to block");
        return;
    }
    
    ssize_t read_bytes = read(fs_image, buffer, BLOCK_SIZE);
    if (read_bytes != BLOCK_SIZE) {
        perror("Failed to read block");
        return;
    }
}

void write_block(uint32_t block_num, void* buffer) {
    off_t offset = lseek(fs_image, block_num * BLOCK_SIZE, SEEK_SET);
    if (offset == -1) {
        perror("Failed to seek to block for writing");
        return;
    }
    
    ssize_t write_bytes = write(fs_image, buffer, BLOCK_SIZE);
    if (write_bytes != BLOCK_SIZE) {
        perror("Failed to write block");
        return;
    }
}

void check_superblock() {
    printf("Checking superblock...\n");
    bool has_error = false;

    // Check magic number
    if (superblock.magic != MAGIC_NUMBER) {
        printf("Error: Invalid magic number. Found 0x%04x, expected 0x%04x\n", 
               superblock.magic, MAGIC_NUMBER);
        superblock.magic = MAGIC_NUMBER;
        has_error = true;
        errors_found++;
        errors_fixed++;
    }

    // Check block size
    if (superblock.block_size != BLOCK_SIZE) {
        printf("Error: Invalid block size. Found %u, expected %u\n", 
               superblock.block_size, BLOCK_SIZE);
        superblock.block_size = BLOCK_SIZE;
        has_error = true;
        errors_found++;
        errors_fixed++;
    }

    // Check total blocks
    if (superblock.total_blocks != TOTAL_BLOCKS) {
        printf("Error: Invalid total blocks. Found %u, expected %u\n", 
               superblock.total_blocks, TOTAL_BLOCKS);
        superblock.total_blocks = TOTAL_BLOCKS;
        has_error = true;
        errors_found++;
        errors_fixed++;
    }

    // Check inode bitmap block number
    if (superblock.inode_bitmap_block != INODE_BITMAP_IDX) {
        printf("Error: Invalid inode bitmap block number. Found %u, expected %u\n", 
               superblock.inode_bitmap_block, INODE_BITMAP_IDX);
        superblock.inode_bitmap_block = INODE_BITMAP_IDX;
        has_error = true;
        errors_found++;
        errors_fixed++;
    }

    // Check data bitmap block number
    if (superblock.data_bitmap_block != DATA_BITMAP_IDX) {
        printf("Error: Invalid data bitmap block number. Found %u, expected %u\n", 
               superblock.data_bitmap_block, DATA_BITMAP_IDX);
        superblock.data_bitmap_block = DATA_BITMAP_IDX;
        has_error = true;
        errors_found++;
        errors_fixed++;
    }

    // Check inode table start block
    if (superblock.inode_table_start != INODE_TABLE_START_IDX) {
        printf("Error: Invalid inode table start block. Found %u, expected %u\n", 
               superblock.inode_table_start, INODE_TABLE_START_IDX);
        superblock.inode_table_start = INODE_TABLE_START_IDX;
        has_error = true;
        errors_found++;
        errors_fixed++;
    }

    // Check first data block
    if (superblock.first_data_block != DATA_BLOCK_START_IDX) {
        printf("Error: Invalid first data block. Found %u, expected %u\n", 
               superblock.first_data_block, DATA_BLOCK_START_IDX);
        superblock.first_data_block = DATA_BLOCK_START_IDX;
        has_error = true;
        errors_found++;
        errors_fixed++;
    }

    // Check inode size
    if (superblock.inode_size != INODE_SIZE) {
        printf("Error: Invalid inode size. Found %u, expected %u\n", 
               superblock.inode_size, INODE_SIZE);
        superblock.inode_size = INODE_SIZE;
        has_error = true;
        errors_found++;
        errors_fixed++;
    }

    // Check inode count
    if (superblock.inode_count != INODE_COUNT) {
        printf("Error: Invalid inode count. Found %u, expected %u\n", 
               superblock.inode_count, INODE_COUNT);
        superblock.inode_count = INODE_COUNT;
        has_error = true;
        errors_found++;
        errors_fixed++;
    }

    if (!has_error) {
        printf("Superblock is valid.\n");
    }
}

void check_data_bitmap_consistency() {
    printf("Checking data bitmap consistency...\n");
    int data_bitmap_errors = 0;
    
    // First, identify all blocks that are actually used by inodes
    for (int i = 0; i < INODE_COUNT; i++) {
        if (inode_table[i].links_count > 0 && inode_table[i].dtime == 0) {
            // Check direct blocks
            for (int j = 0; j < 10; j++) {
                uint32_t block_num = inode_table[i].direct_blocks[j];
                if (block_num >= DATA_BLOCK_START_IDX && block_num < TOTAL_BLOCKS) {
                    block_references[block_num] = true;
                    block_reference_count[block_num]++;
                }
            }
            
            // Check indirect blocks
            if (inode_table[i].indirect_block != 0) {
                check_indirect_block(inode_table[i].indirect_block, i, "indirect");
            }
            
            // Check double indirect blocks
            if (inode_table[i].double_indirect_block != 0) {
                check_double_indirect_block(inode_table[i].double_indirect_block, i);
            }
            
            // Check triple indirect blocks
            if (inode_table[i].triple_indirect_block != 0) {
                check_triple_indirect_block(inode_table[i].triple_indirect_block, i);
            }
        }
    }

    // Check if every used block is marked in the bitmap
    for (int i = DATA_BLOCK_START_IDX; i < TOTAL_BLOCKS; i++) {
        int bitmap_idx = i - DATA_BLOCK_START_IDX;
        bool should_be_set = block_references[i];
        bool is_set = is_bit_set(data_bitmap, bitmap_idx);
        
        if (should_be_set && !is_set) {
            printf("Error: Block %d is used but not marked in data bitmap\n", i);
            set_bit(data_bitmap, bitmap_idx);
            data_bitmap_errors++;
            errors_found++;
            errors_fixed++;
        } else if (!should_be_set && is_set) {
            printf("Error: Block %d is marked in data bitmap but not used\n", i);
            clear_bit(data_bitmap, bitmap_idx);
            data_bitmap_errors++;
            errors_found++;
            errors_fixed++;
        }
    }

    if (data_bitmap_errors == 0) {
        printf("Data bitmap is consistent.\n");
    } else {
        printf("Fixed %d data bitmap inconsistencies.\n", data_bitmap_errors);
    }
}

void check_indirect_block(uint32_t block_num, int inode_idx, const char* block_type) {
    // First, check if the indirect block itself is valid
    if (block_num < DATA_BLOCK_START_IDX || block_num >= TOTAL_BLOCKS) {
        printf("Error: Inode %d has invalid %s block number %u\n", 
               inode_idx, block_type, block_num);
        errors_found++;
        return;
    }
    
    // Mark the indirect block itself as referenced
    block_references[block_num] = true;
    block_reference_count[block_num]++;
    
    // Read the indirect block
    uint32_t block_pointers[POINTERS_PER_BLOCK];
    read_block(block_num, block_pointers);
    
    // Check each pointer in the indirect block
    bool modified = false;
    for (int i = 0; i < POINTERS_PER_BLOCK; i++) {
        uint32_t data_block = block_pointers[i];
        if (data_block != 0) {
            if (data_block < DATA_BLOCK_START_IDX || data_block >= TOTAL_BLOCKS) {
                printf("Error: Invalid data block %u in %s block %u for inode %d\n", 
                       data_block, block_type, block_num, inode_idx);
                block_pointers[i] = 0;  // Fix by setting to 0
                modified = true;
                errors_found++;
                errors_fixed++;
            } else {
                // Mark the data block as referenced
                block_references[data_block] = true;
                block_reference_count[data_block]++;
            }
        }
    }
    
    // Write back the indirect block if modified
    if (modified) {
        write_block(block_num, block_pointers);
    }
}

void check_double_indirect_block(uint32_t block_num, int inode_idx) {
    // First, check if the double indirect block itself is valid
    if (block_num < DATA_BLOCK_START_IDX || block_num >= TOTAL_BLOCKS) {
        printf("Error: Inode %d has invalid double indirect block number %u\n", 
               inode_idx, block_num);
        errors_found++;
        return;
    }
    
    // Mark the double indirect block itself as referenced
    block_references[block_num] = true;
    block_reference_count[block_num]++;
    
    // Read the double indirect block
    uint32_t indirect_block_pointers[POINTERS_PER_BLOCK];
    read_block(block_num, indirect_block_pointers);
    
    // Check each indirect block pointer
    bool modified = false;
    for (int i = 0; i < POINTERS_PER_BLOCK; i++) {
        uint32_t indirect_block = indirect_block_pointers[i];
        if (indirect_block != 0) {
            if (indirect_block < DATA_BLOCK_START_IDX || indirect_block >= TOTAL_BLOCKS) {
                printf("Error: Invalid indirect block %u in double indirect block %u for inode %d\n", 
                       indirect_block, block_num, inode_idx);
                indirect_block_pointers[i] = 0;  // Fix by setting to 0
                modified = true;
                errors_found++;
                errors_fixed++;
            } else {
                // Check this indirect block
                check_indirect_block(indirect_block, inode_idx, "double indirect");
            }
        }
    }
    
    // Write back the double indirect block if modified
    if (modified) {
        write_block(block_num, indirect_block_pointers);
    }
}

void check_triple_indirect_block(uint32_t block_num, int inode_idx) {
    // First, check if the triple indirect block itself is valid
    if (block_num < DATA_BLOCK_START_IDX || block_num >= TOTAL_BLOCKS) {
        printf("Error: Inode %d has invalid triple indirect block number %u\n", 
               inode_idx, block_num);
        errors_found++;
        return;
    }
    
    // Mark the triple indirect block itself as referenced
    block_references[block_num] = true;
    block_reference_count[block_num]++;
    
    // Read the triple indirect block
    uint32_t double_indirect_block_pointers[POINTERS_PER_BLOCK];
    read_block(block_num, double_indirect_block_pointers);
    
    // Check each double indirect block pointer
    bool modified = false;
    for (int i = 0; i < POINTERS_PER_BLOCK; i++) {
        uint32_t double_indirect_block = double_indirect_block_pointers[i];
        if (double_indirect_block != 0) {
            if (double_indirect_block < DATA_BLOCK_START_IDX || double_indirect_block >= TOTAL_BLOCKS) {
                printf("Error: Invalid double indirect block %u in triple indirect block %u for inode %d\n", 
                       double_indirect_block, block_num, inode_idx);
                double_indirect_block_pointers[i] = 0;  // Fix by setting to 0
                modified = true;
                errors_found++;
                errors_fixed++;
            } else {
                // Check this double indirect block
                check_double_indirect_block(double_indirect_block, inode_idx);
            }
        }
    }
    
    // Write back the triple indirect block if modified
    if (modified) {
        write_block(block_num, double_indirect_block_pointers);
    }
}

void check_inode_bitmap_consistency() {
    printf("Checking inode bitmap consistency...\n");
    int inode_bitmap_errors = 0;
    
    for (int i = 0; i < INODE_COUNT; i++) {
        bool is_valid_inode = (inode_table[i].links_count > 0 && inode_table[i].dtime == 0);
        bool is_set = is_bit_set(inode_bitmap, i);
        
        if (is_valid_inode && !is_set) {
            printf("Error: Inode %d is valid but not marked in inode bitmap\n", i);
            set_bit(inode_bitmap, i);
            inode_bitmap_errors++;
            errors_found++;
            errors_fixed++;
        } else if (!is_valid_inode && is_set) {
            printf("Error: Inode %d is marked in inode bitmap but not valid\n", i);
            clear_bit(inode_bitmap, i);
            inode_bitmap_errors++;
            errors_found++;
            errors_fixed++;
        }
    }
    
    if (inode_bitmap_errors == 0) {
        printf("Inode bitmap is consistent.\n");
    } else {
        printf("Fixed %d inode bitmap inconsistencies.\n", inode_bitmap_errors);
    }
}

void check_for_duplicate_blocks() {
    printf("Checking for duplicate blocks...\n");
    int duplicate_blocks = 0;
    
    for (int i = 0; i < TOTAL_BLOCKS; i++) {
        if (block_reference_count[i] > 1) {
            printf("Error: Block %d is referenced by %d inodes\n", i, block_reference_count[i]);
            duplicate_blocks++;
            errors_found++;
            
            // Fix strategy: We'll fix this by duplicating the block content or 
            // allocating new blocks in a real implementation
            // For simplicity, we're just reporting it here
        }
    }
    
    if (duplicate_blocks == 0) {
        printf("No duplicate blocks found.\n");
    } else {
        printf("Found %d duplicate blocks.\n", duplicate_blocks);
    }
}

void check_for_bad_blocks() {
    printf("Checking for bad blocks...\n");
    int bad_blocks = 0;
    
    for (int i = 0; i < INODE_COUNT; i++) {
        if (inode_table[i].links_count > 0 && inode_table[i].dtime == 0) {
            // Check direct blocks
            for (int j = 0; j < 10; j++) {
                uint32_t block_num = inode_table[i].direct_blocks[j];
                if (block_num != 0 && (block_num < DATA_BLOCK_START_IDX || block_num >= TOTAL_BLOCKS)) {
                    printf("Error: Inode %d has invalid block number %u in direct pointer %d\n", 
                           i, block_num, j);
                    bad_blocks++;
                    errors_found++;
                    
                    // Fix by setting the bad block pointer to 0
                    inode_table[i].direct_blocks[j] = 0;
                    errors_fixed++;
                }
            }
            
            // Check indirect block
            if (inode_table[i].indirect_block != 0) {
                if (inode_table[i].indirect_block < DATA_BLOCK_START_IDX || 
                    inode_table[i].indirect_block >= TOTAL_BLOCKS) {
                    printf("Error: Inode %d has invalid indirect block number %u\n", 
                           i, inode_table[i].indirect_block);
                    bad_blocks++;
                    errors_found++;
                    
                    // Fix by setting the bad block pointer to 0
                    inode_table[i].indirect_block = 0;
                    errors_fixed++;
                }
            }
            
            // Check double indirect block
            if (inode_table[i].double_indirect_block != 0) {
                if (inode_table[i].double_indirect_block < DATA_BLOCK_START_IDX || 
                    inode_table[i].double_indirect_block >= TOTAL_BLOCKS) {
                    printf("Error: Inode %d has invalid double indirect block number %u\n", 
                           i, inode_table[i].double_indirect_block);
                    bad_blocks++;
                    errors_found++;
                    
                    // Fix by setting the bad block pointer to 0
                    inode_table[i].double_indirect_block = 0;
                    errors_fixed++;
                }
            }
            
            // Check triple indirect block
            if (inode_table[i].triple_indirect_block != 0) {
                if (inode_table[i].triple_indirect_block < DATA_BLOCK_START_IDX || 
                    inode_table[i].triple_indirect_block >= TOTAL_BLOCKS) {
                    printf("Error: Inode %d has invalid triple indirect block number %u\n", 
                           i, inode_table[i].triple_indirect_block);
                    bad_blocks++;
                    errors_found++;
                    
                    // Fix by setting the bad block pointer to 0
                    inode_table[i].triple_indirect_block = 0;
                    errors_fixed++;
                }
            }
        }
    }
    
    if (bad_blocks == 0) {
        printf("No bad blocks found.\n");
    } else {
        printf("Fixed %d bad blocks.\n", bad_blocks);
    }
}

void write_superblock() {
    off_t offset = lseek(fs_image, SUPERBLOCK_IDX * BLOCK_SIZE, SEEK_SET);
    if (offset == -1) {
        perror("Failed to seek to superblock for writing");
        return;
    }
    
    if (write(fs_image, &superblock, sizeof(Superblock)) != sizeof(Superblock)) {
        perror("Failed to write superblock");
    }
}

void write_bitmaps() {
    // Write inode bitmap
    off_t offset = lseek(fs_image, superblock.inode_bitmap_block * BLOCK_SIZE, SEEK_SET);
    if (offset == -1) {
        perror("Failed to seek to inode bitmap for writing");
        return;
    }
    
    if (write(fs_image, inode_bitmap, BLOCK_SIZE) != BLOCK_SIZE) {
        perror("Failed to write inode bitmap");
    }

    // Write data bitmap
    offset = lseek(fs_image, superblock.data_bitmap_block * BLOCK_SIZE, SEEK_SET);
    if (offset == -1) {
        perror("Failed to seek to data bitmap for writing");
        return;
    }
    
    if (write(fs_image, data_bitmap, BLOCK_SIZE) != BLOCK_SIZE) {
        perror("Failed to write data bitmap");
    }
}

void write_inode_table() {
    off_t offset = lseek(fs_image, superblock.inode_table_start * BLOCK_SIZE, SEEK_SET);
    if (offset == -1) {
        perror("Failed to seek to inode table for writing");
        return;
    }
    
    size_t total_size = sizeof(Inode) * INODE_COUNT;
    if (write(fs_image, inode_table, total_size) != total_size) {
        perror("Failed to write inode table");
    }
}

bool is_bit_set(uint8_t *bitmap, int index) {
    int byte_index = index / 8;
    int bit_index = index % 8;
    return (bitmap[byte_index] & (1 << bit_index)) != 0;
}

void set_bit(uint8_t *bitmap, int index) {
    int byte_index = index / 8;
    int bit_index = index % 8;
    bitmap[byte_index] |= (1 << bit_index);
}

void clear_bit(uint8_t *bitmap, int index) {
    int byte_index = index / 8;
    int bit_index = index % 8;
    bitmap[byte_index] &= ~(1 << bit_index);
}

void print_report() {
    printf("\nVSFSck Report:\n");
    printf("Total errors found: %d\n", errors_found);
    printf("Total errors fixed: %d\n", errors_fixed);
    
    if (errors_found == 0) {
        printf("File system is clean.\n");
    } else if (errors_found == errors_fixed) {
        printf("All errors have been fixed.\n");
    } else {
        printf("Some errors could not be fixed automatically.\n");
    }
}