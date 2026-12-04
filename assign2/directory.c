#include "directory.h"
#include "inode.h"
#include "diskimg.h"
#include "file.h"
#include <string.h>

int directory_findname(struct unixfilesystem *fs, const char *name,
                       int dirinumber, struct direntv6 *dirEnt) {
  struct inode node;
  if (!name || !dirEnt || strlen(name) > 14 || inode_iget(fs, dirinumber, &node) < 0 ||
      (node.i_mode & (IALLOC | IFMT)) != (IALLOC | IFDIR)) return -1;
  struct direntv6 entries[DISKIMG_SECTOR_SIZE / sizeof(struct direntv6)];
  int blocks = (inode_getsize(&node) + DISKIMG_SECTOR_SIZE - 1) / DISKIMG_SECTOR_SIZE;
  for (int block = 0; block < blocks; block++) {
    int bytes = file_getblock(fs, dirinumber, block, entries);
    if (bytes < 0) return -1;
    for (int i = 0; i < bytes / (int) sizeof(struct direntv6); i++) {
      if (entries[i].d_inumber && strncmp(entries[i].d_name, name, 14) == 0) {
        *dirEnt = entries[i];
        return 0;
      }
    }
  }
  return -1;
}
