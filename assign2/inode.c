#include <stdio.h>
#include <assert.h>
#include <string.h>

#include "inode.h"
#include "diskimg.h"

int inode_iget(struct unixfilesystem *fs, int inumber, struct inode *inp) {
  if (!fs || !inp || inumber < 1 || inumber > fs->superblock.s_isize * 16) return -1;
  struct inode entries[DISKIMG_SECTOR_SIZE / sizeof(struct inode)];
  int index = inumber - 1;
  int sector = INODE_START_SECTOR + index / 16;
  if (diskimg_readsector(fs->dfd, sector, entries) != DISKIMG_SECTOR_SIZE) return -1;
  *inp = entries[index % 16];
  return 0;
}

static int indirect_entry(struct unixfilesystem *fs, int sector, int index) {
  uint16_t addresses[DISKIMG_SECTOR_SIZE / sizeof(uint16_t)];
  if (sector <= 0 || sector >= fs->superblock.s_fsize || index < 0 || index >= 256) return -1;
  if (diskimg_readsector(fs->dfd, sector, addresses) != DISKIMG_SECTOR_SIZE) return -1;
  return addresses[index];
}

int inode_indexlookup(struct unixfilesystem *fs, struct inode *inp, int blockNum) {
  if (!fs || !inp || blockNum < 0 || blockNum >= (inode_getsize(inp) + 511) / 512) return -1;
  int sector;
  if (!(inp->i_mode & ILARG)) {
    if (blockNum >= 8) return -1;
    sector = inp->i_addr[blockNum];
  } else if (blockNum < 7 * 256) {
    sector = indirect_entry(fs, inp->i_addr[blockNum / 256], blockNum % 256);
  } else {
    int offset = blockNum - 7 * 256;
    int indirect = indirect_entry(fs, inp->i_addr[7], offset / 256);
    if (indirect < 0) return -1;
    sector = indirect_entry(fs, indirect, offset % 256);
  }
  return sector > 0 && sector < fs->superblock.s_fsize ? sector : -1;
}

int inode_getsize(struct inode *inp) {
  return ((inp->i_size0 << 16) | inp->i_size1);
}
