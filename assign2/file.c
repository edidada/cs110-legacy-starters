#include <stdio.h>
#include <assert.h>
#include "file.h"
#include "inode.h"
#include "diskimg.h"

int file_getblock(struct unixfilesystem *fs, int inumber, int blockNum, void *buf) {
  struct inode node;
  if (!buf || inode_iget(fs, inumber, &node) < 0 || !(node.i_mode & IALLOC)) return -1;
  int sector = inode_indexlookup(fs, &node, blockNum);
  if (sector < 0 || diskimg_readsector(fs->dfd, sector, buf) != DISKIMG_SECTOR_SIZE) return -1;
  int remaining = inode_getsize(&node) - blockNum * DISKIMG_SECTOR_SIZE;
  return remaining < DISKIMG_SECTOR_SIZE ? remaining : DISKIMG_SECTOR_SIZE;
}
