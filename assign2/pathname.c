#include "pathname.h"
#include "directory.h"
#include "inode.h"
#include <string.h>

int pathname_lookup(struct unixfilesystem *fs, const char *pathname) {
  if (!fs || !pathname || pathname[0] != '/') return -1;
  int current = ROOT_INUMBER;
  const char *cursor = pathname;
  while (*cursor) {
    while (*cursor == '/') cursor++;
    if (!*cursor) break;
    const char *start = cursor;
    while (*cursor && *cursor != '/') cursor++;
    size_t length = (size_t) (cursor - start);
    if (length > 14) return -1;
    char component[15];
    memcpy(component, start, length);
    component[length] = '\0';
    struct direntv6 entry;
    if (directory_findname(fs, component, current, &entry) < 0) return -1;
    current = entry.d_inumber;
  }
  if (pathname[strlen(pathname) - 1] == '/') {
    struct inode node;
    if (inode_iget(fs, current, &node) < 0 || (node.i_mode & IFMT) != IFDIR) return -1;
  }
  return current;
}
