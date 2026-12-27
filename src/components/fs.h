#ifndef FS_H_
#define FS_H_

/* FAT32 on the SD card (src/external/fat32). Files are under "/sd/...". */
#include <stddef.h>

int  fs_mount(void);        /* 0 = mounted; safe to call again */
void *fs_read_file(const char *name, size_t *length);  /* name under /sd, malloc'ed, NULL: error */
void cmd_ls(void);          /* console: ls [path] */
void cmd_cat(void);         /* console: cat <file> */

#endif /* FS_H_ */
