#ifndef FS_H_
#define FS_H_

/* FAT32 on the SD card (src/external/fat32). Files are under "/sd/...". */
int  fs_mount(void);        /* 0 = mounted; safe to call again */
void cmd_ls(void);          /* console: ls [path] */
void cmd_cat(void);         /* console: cat <file> */

#endif /* FS_H_ */
