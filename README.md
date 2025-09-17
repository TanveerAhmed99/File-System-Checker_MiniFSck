
---

# MiniFSck

**MiniFSck** is a simplified file system consistency checker for a **Virtual Simple File System (VSFS)** image.
It replicates the behavior of Linux’s `fsck` tool but in a controlled, educational environment. The tool analyzes and repairs inconsistencies in the file system’s metadata structures (superblock, inodes, and bitmaps).

---

## 📂 Repository Contents

* **MiniFSck.c**
  The main C program implementing the file system checker. It includes:

  * **Data Structures**

    * `Superblock`: Stores global metadata such as block size, total blocks, inode count, etc.
    * `Inode`: Represents file metadata and pointers to data blocks (direct, indirect, double indirect, triple indirect).
    * Bitmaps (`inode_bitmap`, `data_bitmap`): Track allocation status of inodes and blocks.
  * **Functions**

    * `read_superblock()` – loads the superblock from disk.
    * `read_bitmaps()` – loads inode/data allocation bitmaps.
    * `read_inode_table()` – loads the full inode table.
    * `check_superblock()` – validates and corrects global metadata fields.
    * `check_data_bitmap_consistency()` – verifies block usage against the data bitmap.
    * `check_inode_bitmap_consistency()` – verifies inode allocation consistency.
    * `check_for_duplicate_blocks()` – detects blocks referenced by multiple inodes.
    * `check_for_bad_blocks()` – detects and repairs invalid block references.
    * `check_indirect_block()`, `check_double_indirect_block()`, `check_triple_indirect_block()` – recursively validate indirect pointers.
    * `write_superblock()`, `write_bitmaps()`, `write_inode_table()` – write back fixes to the image.
    * `print_report()` – prints a summary of errors found and fixed.

---

## ⚙️ How MiniFSck Works

1. **Initialization**

   * Opens the file system image (`vsfs.img`).
   * Reads the superblock, bitmaps, and inode table into memory.

2. **Validation**

   * Checks superblock correctness (magic number, block size, inode size, etc.).
   * Scans all inodes to find referenced blocks.
   * Ensures block references match the data bitmap.
   * Ensures valid inodes are reflected in the inode bitmap.
   * Detects duplicate references to the same block.
   * Detects invalid (bad) block numbers.

3. **Repair**

   * If inconsistencies are found, MiniFSck will:

     * Reset invalid values (e.g., bad block pointers → `0`).
     * Update bitmaps to reflect actual usage.
     * Correct metadata in the superblock.

4. **Reporting**

   * Displays all detected errors.
   * Prints how many were fixed automatically.
   * Writes corrected metadata back to the image (if necessary).

---

## 🛠️ Compilation & Execution

### Requirements

* GCC or any standard C compiler.
* A sample file system image (`vsfs.img`) generated according to the defined constants (64 blocks, block size = 4096 bytes, etc.).

### Steps

1. **Compile the program**

   ```bash
   gcc MiniFSck.c -o MiniFSck
   ```

2. **Run the checker**

   ```bash
   ./MiniFSck
   ```

3. **Expected behavior**

   * If the image is valid: MiniFSck will report “File system is clean.”
   * If errors exist: MiniFSck will attempt to fix them and print a summary.

---

## 📑 Example Output

```
MiniFSck: Starting file system check on vsfs.img

Checking superblock...
Error: Invalid magic number. Found 0x0000, expected 0xd34d
Fixed superblock magic number.
Superblock is valid.

Checking data bitmap consistency...
Error: Block 10 is used but not marked in data bitmap
Fixed 1 data bitmap inconsistencies.

Checking inode bitmap consistency...
Inode bitmap is consistent.

Checking for duplicate blocks...
No duplicate blocks found.

Checking for bad blocks...
Fixed 2 bad blocks.

MiniFSck Report:
Total errors found: 4
Total errors fixed: 4
All errors have been fixed.
```

---

## 🎯 Educational Value

This project demonstrates core file system concepts:

* **Superblock validation** – why metadata integrity is critical.
* **Bitmaps** – how inodes and blocks are tracked.
* **Indirect pointers** – how file systems scale beyond direct blocks.
* **Consistency checking** – detecting and fixing mismatches between metadata and actual data.
* **Error recovery strategies** – resetting invalid references and updating metadata.

---

## 🚀 Possible Extensions

* Add support for larger images (more blocks and inodes).
* Implement block duplication fixes (copying data to a new block).
* Provide a command-line interface (e.g., `MiniFSck vsfs.img`).
* Add logging or verbose/debug modes.

---

## 📜 License

This project is licensed under the **MIT License** – you may use, modify, and distribute it with attribution.

---
