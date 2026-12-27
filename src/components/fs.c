/*
 * fs.c - FAT32 on the SD card: mount and the "ls" console command
 */
#include <platform.h>
#include <stdlib.h>
#include <string.h>
#include <log.h>
#include <smhc.h>
#include <command.h>
#include <fat.h>
#include "fs.h"

#define MOUNT_NAME "sd"     /* the library puts the volume at "/sd" */

static Fat fat;
static int mounted;

/* Bounce buffer: the library's own buffers have no alignment guarantee,
 * the SD controller wants an aligned buffer */
static uint8_t sect_buf[SMHC_BLOCK_SIZE] __attribute__((aligned(64)));

static bool sd_read(uint8_t *buf, uint32_t sect)
{
	if (smhc_read(sect, 1, sect_buf) != SMHC_OK)
		return false;
	memcpy(buf, sect_buf, SMHC_BLOCK_SIZE);
	return true;
}

static bool sd_write(const uint8_t *buf, uint32_t sect)
{
	memcpy(sect_buf, buf, SMHC_BLOCK_SIZE);
	return smhc_write(sect, 1, sect_buf) == SMHC_OK;
}

static DiskOps ops = { .read = sd_read, .write = sd_write };

int fs_mount(void)
{
	int err;

	if (mounted)
		return 0;
	if (smhc_init() != SMHC_OK) {
		small_printf("fs: no SD card\n");
		return -1;
	}
	err = fat_probe(&ops, 0);           /* first MBR partition, or no MBR */
	if (err == FAT_ERR_NONE)
		err = fat_mount(&ops, 0, &fat, MOUNT_NAME);
	if (err != FAT_ERR_NONE) {
		small_printf("fs: no FAT32 volume (%s)\n", fat_get_error(err));
		return -1;
	}
	mounted = 1;
	return 0;
}

/* "" -> "/sd",  "games" or "/games" -> "/sd/games" */
static void make_path(char *out, size_t size, const char *arg)
{
	size_t n = 0;

	for (const char *p = "/" MOUNT_NAME; *p && n < size - 1; p++)
		out[n++] = *p;
	if (*arg && *arg != '/' && n < size - 1)
		out[n++] = '/';
	while (*arg && *arg != ' ' && n < size - 1)
		out[n++] = *arg++;
	while (n > 1 + sizeof(MOUNT_NAME) - 1 && out[n - 1] == '/')    /* drop trailing '/' */
		n--;
	out[n] = 0;
}

void cmd_ls(void)
{
	char path[128], name[256];
	Dir dir;
	DirInfo info;
	unsigned dirs = 0, files = 0;
	uint32_t bytes = 0;
	int err;

	if (fs_mount())
		return;

	make_path(path, sizeof(path), cmd_args);
	err = fat_dir_open(&dir, path);
	if (err) {
		small_printf("ls: %s: %s\n", path,
		             err == FAT_ERR_EOF ? "no such folder" : fat_get_error(err));
		return;
	}

	while ((err = fat_dir_read(&dir, &info)) == FAT_ERR_NONE) {
		if (!(info.attr & FAT_ATTR_LABEL)) {           /* skip volume label */
			memcpy(name, info.name, info.name_len);
			name[info.name_len] = 0;

			small_printf("%04u-%02u-%02u %02u:%02u ",
			             info.modified.year, info.modified.month, info.modified.day,
			             info.modified.hour, info.modified.min);
			if (info.attr & FAT_ATTR_DIR) {
				small_printf("     <DIR>  %s/\n", name);
				dirs++;
			} else {
				small_printf("%10u  %s\n", (unsigned)info.size, name);
				files++;
				bytes += info.size;
			}
		}
		err = fat_dir_next(&dir);
		if (err)
			break;
	}
	if (err != FAT_ERR_EOF)
		small_printf("ls: %s\n", fat_get_error(err));
	small_printf("%u dirs, %u files, %u bytes\n", dirs, files, (unsigned)bytes);
}

/* Whole file into a malloc'ed buffer, name relative to /sd. NULL: error
 * (message printed). Caller frees. */
void *fs_read_file(const char *name, size_t *length)
{
	char path[128];
	File file;
	int err, n = 0;

	if (fs_mount())
		return NULL;

	make_path(path, sizeof(path), name);
	err = fat_file_open(&file, path, FAT_READ);
	if (err) {
		small_printf("%s: %s\n", path,
		             (err == FAT_ERR_EOF || err == FAT_ERR_DENIED) ? "no such file" : fat_get_error(err));
		return NULL;
	}

	char *buf = malloc(file.size ? file.size : 1);
	if (!buf) {
		small_printf("%s: out of memory (%u bytes)\n", path, (unsigned)file.size);
		fat_file_close(&file);
		return NULL;
	}
	err = fat_file_read(&file, buf, (int)file.size, &n);
	fat_file_close(&file);
	if (err || (uint32_t)n != file.size) {
		small_printf("%s: read error (%s)\n", path, fat_get_error(err));
		free(buf);
		return NULL;
	}
	*length = (size_t)n;
	return buf;
}

/* "cat file": print a text file, 128 bytes at a time */
void cmd_cat(void)
{
	char path[128], buf[129];
	File file;
	int err, n;

	if (!*cmd_args) {
		small_printf("usage: cat <file>\n");
		return;
	}
	if (fs_mount())
		return;

	make_path(path, sizeof(path), cmd_args);
	err = fat_file_open(&file, path, FAT_READ);
	if (err) {
		/* the library says DENIED for "not found" when opening without FAT_CREATE */
		small_printf("cat: %s: %s\n", path,
		             (err == FAT_ERR_EOF || err == FAT_ERR_DENIED) ? "no such file" : fat_get_error(err));
		return;
	}

	while ((err = fat_file_read(&file, buf, sizeof(buf) - 1, &n)) == FAT_ERR_NONE && n > 0) {
		buf[n] = 0;                     /* text: stops at a 0 byte */
		small_printf("%s", buf);
	}
	if (err)
		small_printf("\ncat: %s\n", fat_get_error(err));
	fat_file_close(&file);              /* updates the access date */
}
