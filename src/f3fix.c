#define _POSIX_C_SOURCE 200112L
#define _XOPEN_SOURCE 600
#ifdef __APPLE__
/* Bring back the BSD and Darwin extensions hidden by the macros above. */
#define _DARWIN_C_SOURCE
#endif

#include <stdbool.h>
#include <assert.h>
#include <argp.h>
#ifdef __APPLE__
/* libparted is not available on macOS; the MBR is written directly and
 * the file system is created with the system's newfs_msdos.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <sys/disk.h>
#include <sys/mount.h>
#include <sys/wait.h>

typedef long long PedSector;
#else
#include <parted/parted.h>
#endif

#include "version.h"
#include "libutils.h"

/* Argp's global variables. */
const char *argp_program_version = "F3 Fix " F3_STR_VERSION;

/* Arguments. */
static char adoc[] = "<DISK_DEV>";

static char doc[] = "F3 Fix -- edit the partition table of "
	"a fake flash drive to have a single partition that fully covers "
	"the real capacity of the drive";

static struct argp_option options[] = {
	{"disk-type",		'd',	"TYPE",		0,
		"Disk type of the partition table",			2},
	{"fs-type",		'f',	"TYPE",		0,
		"Type of the file system of the partition",		0},
	{"boot",			'b',	NULL,		0,
		"Mark the partition for boot",				0},
	{"no-boot",		'n',	NULL,		0,
		"Do not mark the partition for boot",			0},
	{"first-sec",		'a',	"SEC-NUM",	0,
		"Sector where the partition starts",			0},
	{"last-sec",		'l',	"SEC-NUM",	0,
		"Sector where the partition ends",			0},
	{"list-disk-types",	'k',	NULL,		0,
		"List all supported disk types",			3},
	{"list-fs-types",	's',	NULL,		0,
		"List all supported types of file systems",		0},
	{ 0 }
};

struct args {
	bool	list_disk_types;
	bool	list_fs_types;

	bool	boot;

	/* 29 free bytes. */

	const char		*dev_filename;
#ifdef __APPLE__
	/* Disk types: "msdos" and "gpt".
	 * File systems: "fat32" and "exfat".
	 */
	const char		*disk_type;
	const char		*fs_type;
#else
	PedDiskType		*disk_type;
	PedFileSystemType	*fs_type;
#endif
	PedSector		first_sec;
	PedSector		last_sec;
};

static error_t parse_opt(int key, char *arg, struct argp_state *state)
{
	struct args *args = state->input;
	long long ll;

	switch (key) {
	case 'd':
#ifdef __APPLE__
		args->disk_type = (!strcmp(arg, "msdos") || !strcmp(arg, "gpt"))
			? arg : NULL;
#else
		args->disk_type = ped_disk_type_get(arg);
#endif
		if (!args->disk_type)
			argp_error(state,
				"Disk type `%s' is not supported; use --list-disk-types to see the supported types",
				arg);
		break;

	case 'f':
#ifdef __APPLE__
		args->fs_type = (!strcmp(arg, "fat32") || !strcmp(arg, "exfat"))
			? arg : NULL;
#else
		args->fs_type = ped_file_system_type_get(arg);
#endif
		if (!args->fs_type)
			argp_error(state,
				"File system type `%s' is not supported; use --list-fs-types to see the supported types",
				arg);
		break;

	case 'b':
		args->boot = true;
		break;

	case 'n':
		args->boot = false;
		break;

	case 'a':
		ll = arg_to_ll_bytes(state, arg);
		if (ll < 0)
			argp_error(state,
				"First sector must be greater or equal to 0");
		args->first_sec = ll;
		break;

	case 'l':
		ll = arg_to_ll_bytes(state, arg);
		if (ll < 0)
			argp_error(state,
				"Last sector must be greater or equal to 0");
		args->last_sec = ll;
		break;

	case 'k':
		args->list_disk_types = true;
		break;

	case 's':
		args->list_fs_types = true;
		break;

	case ARGP_KEY_INIT:
		args->dev_filename = NULL;
		args->last_sec = -1;
		break;

	case ARGP_KEY_ARG:
		if (args->dev_filename)
			argp_error(state,
				"Wrong number of arguments; only one is allowed");
		args->dev_filename = arg;
		break;

	case ARGP_KEY_END:
		if (args->list_disk_types || args->list_fs_types)
			break;

		if (!args->dev_filename)
			argp_error(state,
				"The disk device was not specified");

		if (args->last_sec < 0)
			argp_error(state,
				"Option --last-sec is required");
		if (args->first_sec > args->last_sec)
			argp_error(state,
				"Option --fist_sec must be less or equal to option --last_sec");
		break;

	default:
		return ARGP_ERR_UNKNOWN;
	}
	return 0;
}

static struct argp argp = {options, parse_opt, adoc, doc, NULL, NULL, NULL};

#ifdef __APPLE__

static void list_disk_types(void)
{
	printf("Disk types:\nmsdos\tgpt\n\n");
}

static void list_fs_types(void)
{
	printf("File system types:\nfat32\texfat\n\n");
}

#define NEWFS_MSDOS	"/sbin/newfs_msdos"
#define NEWFS_EXFAT	"/sbin/newfs_exfat"

/* Parse "/dev/diskN" or "/dev/rdiskN" (whole disk only).
 * Return the number N, or -1 if @filename is something else.
 */
static int parse_disk_number(const char *filename)
{
	const char *p;
	char *end;
	long n;

	if (!strncmp(filename, "/dev/rdisk", 10))
		p = filename + 10;
	else if (!strncmp(filename, "/dev/disk", 9))
		p = filename + 9;
	else
		return -1;

	if (*p < '0' || *p > '9')
		return -1;
	n = strtol(p, &end, 10);
	if (*end || n > 100000)
		return -1;
	return n;
}

/* Return true if some volume of disk @disk_num is mounted.
 * If @unmount is true, try to unmount those volumes first; macOS may
 * auto-mount the partition as soon as the kernel finds it.
 */
static bool disk_is_mounted(int disk_num, bool unmount_it)
{
	struct statfs *fs;
	char prefix[32];
	size_t len;
	bool mounted = false;
	int i, n;

	n = getmntinfo(&fs, MNT_NOWAIT);
	snprintf(prefix, sizeof(prefix), "/dev/disk%i", disk_num);
	len = strlen(prefix);
	for (i = 0; i < n; i++) {
		const char *name = fs[i].f_mntfromname;
		if (strncmp(name, prefix, len) ||
			(name[len] != '\0' && name[len] != 's'))
			continue;
		/* A busy volume (Spotlight, for example) refuses a plain
		 * unmount; the file system is about to be replaced, so force it.
		 */
		if (unmount_it && (!unmount(fs[i].f_mntonname, 0) ||
				!unmount(fs[i].f_mntonname, MNT_FORCE)))
			continue;
		mounted = true;
	}
	return mounted;
}

static void put_le32(unsigned char *p, uint32_t v)
{
	p[0] = v;
	p[1] = v >> 8;
	p[2] = v >> 16;
	p[3] = v >> 24;
}

static void put_le64(unsigned char *p, uint64_t v)
{
	put_le32(p, v);
	put_le32(p + 4, v >> 32);
}

static uint32_t crc32_calc(const unsigned char *p, size_t len)
{
	uint32_t crc = 0xFFFFFFFF;
	size_t i;
	int k;

	for (i = 0; i < len; i++) {
		crc ^= p[i];
		for (k = 0; k < 8; k++)
			crc = (crc >> 1) ^ (0xEDB88320 & (0 - (crc & 1)));
	}
	return ~crc;
}

/* Write @len bytes at @offset. 0 on failure, 1 otherwise. */
static int zero_at(int fd, unsigned char *zero, size_t len, off_t offset)
{
	return pwrite(fd, zero, len, offset) == (ssize_t)len;
}

#define GPT_ENTRIES		128
#define GPT_ENTRY_SIZE		128
#define GPT_HEADER_SIZE		92
/* Legacy BIOS bootable attribute, the closest thing to a boot flag. */
#define GPT_ATTR_LEGACY_BOOT	4

/* Build a GPT header in @hdr, a buffer of @block_size bytes. */
static void gpt_build_header(unsigned char *hdr, uint32_t block_size,
	uint64_t my_lba, uint64_t alt_lba, uint64_t first_usable,
	uint64_t last_usable, const unsigned char *disk_guid,
	uint64_t entries_lba, uint32_t entries_crc)
{
	memset(hdr, 0, block_size);
	memcpy(hdr, "EFI PART", 8);
	put_le32(hdr + 8, 0x00010000);
	put_le32(hdr + 12, GPT_HEADER_SIZE);
	put_le64(hdr + 24, my_lba);
	put_le64(hdr + 32, alt_lba);
	put_le64(hdr + 40, first_usable);
	put_le64(hdr + 48, last_usable);
	memcpy(hdr + 56, disk_guid, 16);
	put_le64(hdr + 72, entries_lba);
	put_le32(hdr + 80, GPT_ENTRIES);
	put_le32(hdr + 84, GPT_ENTRY_SIZE);
	put_le32(hdr + 88, entries_crc);
	put_le32(hdr + 16, crc32_calc(hdr, GPT_HEADER_SIZE));
}

/* Write a protective MBR, a GPT with a single partition, and its backup.
 * @start and @end are in blocks of @block_size bytes.
 * 0 on failure, 1 otherwise.
 */
static int write_gpt(int fd, uint32_t block_size, uint64_t block_count,
	bool boot, PedSector start, PedSector end)
{
	/* Basic data partition: EBD0A0A2-B9E5-4433-87C0-68B6B72699C7. */
	static const unsigned char basic_data[16] = {
		0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44,
		0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7
	};
	uint64_t ent_blocks = ((uint64_t)GPT_ENTRIES * GPT_ENTRY_SIZE +
		block_size - 1) / block_size;
	size_t ent_len = ent_blocks * block_size;
	uint64_t first_usable = 2 + ent_blocks;
	uint64_t last_usable, backup_ents_lba;
	unsigned char *ents = NULL, *hdr = NULL;
	unsigned char disk_guid[16];
	uint32_t ents_crc;
	int ret = 0;

	if (block_count < 3 + 2 * ent_blocks + 1) {
		fprintf(stderr, "The drive is too small for a GPT\n");
		return 0;
	}
	last_usable = block_count - 2 - ent_blocks;
	backup_ents_lba = block_count - 1 - ent_blocks;

	if ((uint64_t)start < first_usable) {
		fprintf(stderr, "The first sector must be at or after sector %llu (of %u bytes) to leave room for the GPT\n",
			(unsigned long long)first_usable, block_size);
		return 0;
	}
	if ((uint64_t)end > last_usable) {
		fprintf(stderr, "The last sector must be at or before sector %llu (of %u bytes) to leave room for the backup GPT\n",
			(unsigned long long)last_usable, block_size);
		return 0;
	}

	if (posix_memalign((void **)&ents, 4096, ent_len) ||
		posix_memalign((void **)&hdr, 4096, block_size)) {
		fprintf(stderr, "Out of memory\n");
		goto out;
	}

	arc4random_buf(disk_guid, sizeof(disk_guid));

	/* The only partition entry. */
	memset(ents, 0, ent_len);
	memcpy(ents, basic_data, 16);
	arc4random_buf(ents + 16, 16);
	put_le64(ents + 32, start);
	put_le64(ents + 40, end);
	put_le64(ents + 48, boot ? GPT_ATTR_LEGACY_BOOT : 0);
	ents_crc = crc32_calc(ents, (size_t)GPT_ENTRIES * GPT_ENTRY_SIZE);

	/* Write the backup first and the primary last, so an interrupted
	 * write never leaves a primary table that points to nothing.
	 */
	gpt_build_header(hdr, block_size, block_count - 1, 1, first_usable,
		last_usable, disk_guid, backup_ents_lba, ents_crc);
	if (!zero_at(fd, ents, ent_len, (off_t)backup_ents_lba * block_size) ||
		!zero_at(fd, hdr, block_size,
			(off_t)(block_count - 1) * block_size))
		goto werr;

	gpt_build_header(hdr, block_size, 1, block_count - 1, first_usable,
		last_usable, disk_guid, 2, ents_crc);
	if (!zero_at(fd, ents, ent_len, (off_t)2 * block_size) ||
		!zero_at(fd, hdr, block_size, (off_t)block_size))
		goto werr;

	/* Protective MBR. */
	memset(hdr, 0, block_size);
	hdr[446] = 0x00;
	hdr[447] = 0x00; hdr[448] = 0x02; hdr[449] = 0x00;
	hdr[450] = 0xEE;
	hdr[451] = 0xFE; hdr[452] = 0xFF; hdr[453] = 0xFF;
	put_le32(hdr + 454, 1);
	put_le32(hdr + 458, block_count - 1 > 0xFFFFFFFFULL ?
		0xFFFFFFFFU : (uint32_t)(block_count - 1));
	hdr[510] = 0x55;
	hdr[511] = 0xAA;
	if (!zero_at(fd, hdr, block_size, 0) || fsync(fd))
		goto werr;

	ret = 1;
	goto out;

werr:
	fprintf(stderr, "Cannot write the GPT: %s\n", strerror(errno));
out:
	free(ents);
	free(hdr);
	return ret;
}

/* Write a fresh MBR or GPT with a single partition.
 * 0 on failure, 1 otherwise.
 */
static int write_table(const char *filename, bool gpt, bool exfat,
	bool boot, PedSector start, PedSector end, uint64_t *part_blocks)
{
	unsigned char *buf = NULL;
	uint32_t block_size = 0;
	uint64_t block_count = 0;
	int fd, ret = 0;

	fd = open(filename, O_RDWR);
	if (fd < 0) {
		fprintf(stderr, "Cannot open `%s': %s\n",
			filename, strerror(errno));
		if (errno == EACCES || errno == EPERM)
			fprintf(stderr, "Run f3fix as root (sudo)\n");
		else if (errno == EBUSY)
			fprintf(stderr, "Unmount the volumes first: diskutil unmountDisk %s\n",
				filename);
		return 0;
	}

	if (ioctl(fd, DKIOCGETBLOCKSIZE, &block_size) ||
		ioctl(fd, DKIOCGETBLOCKCOUNT, &block_count)) {
		fprintf(stderr, "Cannot get the size of `%s': %s\n",
			filename, strerror(errno));
		goto out;
	}
	if (block_size < SECTOR_SIZE || (block_size & (SECTOR_SIZE - 1))) {
		fprintf(stderr, "Unsupported logical sector size %u\n",
			block_size);
		goto out;
	}

	/* Sectors on the command line are 512 bytes long. */
	start /= block_size >> SECTOR_ORDER;
	end /= block_size >> SECTOR_ORDER;
	if (start < 1) {
		fprintf(stderr, "The first sector must be after the MBR\n");
		goto out;
	}
	if ((uint64_t)end >= block_count) {
		fprintf(stderr, "Last sector is beyond the end of the drive (%llu sectors of %u bytes)\n",
			(unsigned long long)block_count, block_size);
		goto out;
	}
	if (gpt) {
		*part_blocks = end - start + 1;
		ret = write_gpt(fd, block_size, block_count, boot, start, end);
		goto out;
	}
	if (end >= (1LL << 32)) {
		fprintf(stderr, "The MBR cannot address sector %lld; use --disk-type=gpt for large drives\n",
			end);
		goto out;
	}

	if (posix_memalign((void **)&buf, 4096, block_size)) {
		fprintf(stderr, "Out of memory\n");
		goto out;
	}

	/* Remove any GPT: its headers are in the second and last sectors. */
	memset(buf, 0, block_size);
	if (!zero_at(fd, buf, block_size, (off_t)block_size) ||
		!zero_at(fd, buf, block_size,
			(off_t)(block_count - 1) * block_size)) {
		fprintf(stderr, "Cannot write to `%s': %s\n",
			filename, strerror(errno));
		goto out;
	}

	/* MBR: disk signature, one partition entry, and boot signature. */
	put_le32(buf + 440, arc4random());
	buf[446] = boot ? 0x80 : 0x00;
	/* CHS addresses are out of range; use LBA instead. */
	buf[447] = 0xFE; buf[448] = 0xFF; buf[449] = 0xFF;
	buf[450] = exfat ? 0x07 : 0x0C;		/* ExFAT : FAT32 (LBA) */
	buf[451] = 0xFE; buf[452] = 0xFF; buf[453] = 0xFF;
	put_le32(buf + 454, start);
	put_le32(buf + 458, end - start + 1);
	*part_blocks = end - start + 1;
	buf[510] = 0x55;
	buf[511] = 0xAA;

	if (pwrite(fd, buf, block_size, 0) != (ssize_t)block_size ||
		fsync(fd)) {
		fprintf(stderr, "Cannot write the MBR to `%s': %s\n",
			filename, strerror(errno));
		goto out;
	}
	ret = 1;

out:
	free(buf);
	/* Closing a writable whole-disk node makes the kernel
	 * re-read the partition table.
	 */
	if (close(fd))
		ret = 0;
	return ret;
}

/* Wait until the kernel exposes the new partition at @path.
 * An old node may still be there from the previous partition table,
 * so wait until its size is @blocks. 0 on failure, 1 otherwise.
 */
static int wait_for_partition(const char *path, uint64_t blocks)
{
	int i;

	for (i = 0; i < 100; i++) {
		uint64_t count = 0;
		int fd = open(path, O_RDONLY);

		if (fd >= 0) {
			int err = ioctl(fd, DKIOCGETBLOCKCOUNT, &count);
			close(fd);
			if (!err && count == blocks)
				return 1;
		} else if (errno == EACCES || errno == EPERM) {
			fprintf(stderr, "Cannot open `%s'; run f3fix as root (sudo)\n",
				path);
			return 0;
		}
		usleep(100000);
	}
	return 0;
}

/* Run newfs_msdos or newfs_exfat on @part_path.
 * 0 on failure, 1 otherwise.
 */
static int format_fs(const char *part_path, bool exfat)
{
	char *argv_fat[] = {
		(char *)NEWFS_MSDOS, (char *)"-F", (char *)"32",
		(char *)part_path, NULL
	};
	char *argv_exfat[] = {
		(char *)NEWFS_EXFAT, (char *)part_path, NULL
	};
	const char *prog = exfat ? NEWFS_EXFAT : NEWFS_MSDOS;
	char **argv = exfat ? argv_exfat : argv_fat;
	pid_t pid;
	int status;

	pid = fork();
	if (pid < 0) {
		perror("fork");
		return 0;
	}
	if (pid == 0) {
		execv(prog, argv);
		perror(prog);
		_exit(127);
	}
	if (waitpid(pid, &status, 0) < 0) {
		perror("waitpid");
		return 0;
	}
	return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

/* 0 on failure, 1 otherwise. */
static int fix_disk_mac(const char *filename, bool gpt, bool exfat,
	bool boot, PedSector start, PedSector end)
{
	char part_path[64];
	uint64_t part_blocks;
	int disk_num = parse_disk_number(filename);
	int i;

	if (disk_num < 0) {
		fprintf(stderr, "`%s' is not a whole disk; use /dev/diskN or /dev/rdiskN\n",
			filename);
		return 0;
	}
	if (disk_is_mounted(disk_num, false)) {
		fprintf(stderr, "Some volume of `%s' is mounted; unmount it first: diskutil unmountDisk /dev/disk%i\n",
			filename, disk_num);
		return 0;
	}

	if (!write_table(filename, gpt, exfat, boot, start, end, &part_blocks))
		return 0;

	snprintf(part_path, sizeof(part_path), "/dev/rdisk%is1", disk_num);
	if (!wait_for_partition(part_path, part_blocks)) {
		fprintf(stderr, "The partition `%s' did not appear; unplug and replug the drive, and format it with: diskutil eraseVolume %s NAME /dev/disk%is1\n",
			part_path, exfat ? "ExFAT" : "FAT32", disk_num);
		return 0;
	}

	/* If the new partition has the same geometry as the previous one,
	 * the old slice appears at once, and macOS may still be probing and
	 * mounting its old file system; let it settle.
	 */
	sleep(1);

	/* The partition may hold an old file system that macOS mounts
	 * as soon as it appears; unmount it and retry if formatting fails.
	 */
	for (i = 0; i < 5; i++) {
		if (disk_is_mounted(disk_num, true))
			fprintf(stderr, "Cannot unmount the volumes of `/dev/disk%i'; retrying\n",
				disk_num);
		else if (format_fs(part_path, exfat))
			return 1;
		sleep(1);
	}
	fprintf(stderr, "%s failed repeatedly\n",
		exfat ? NEWFS_EXFAT : NEWFS_MSDOS);
	return 0;
}

#else /* !__APPLE__ */

static void list_disk_types(void)
{
	PedDiskType *type;
	int i = 0;
	printf("Disk types:\n");
	for (type = ped_disk_type_get_next(NULL); type;
		type = ped_disk_type_get_next(type)) {
		printf("%s\t", type->name);
		i++;
		if (i == 5) {
			printf("\n");
			i = 0;
		}
	}
	if (i > 0)
		printf("\n");
	printf("\n");
}

static void list_fs_types(void)
{
	PedFileSystemType *fs_type;
	int i = 0;
	printf("File system types:\n");
	for (fs_type = ped_file_system_type_get_next(NULL); fs_type;
		fs_type = ped_file_system_type_get_next(fs_type)) {
		printf("%s\t", fs_type->name);
		i++;
		if (i == 5) {
			printf("\n");
			i = 0;
		}
	}
	if (i > 0)
		printf("\n");
	printf("\n");
}

static PedSector map_sector_to_logical_sector(PedSector sector,
	unsigned int logical_sector_size)
{
	assert(logical_sector_size >= SECTOR_SIZE);
	assert((logical_sector_size & (SECTOR_SIZE - 1)) == 0);
	return sector / (logical_sector_size >> SECTOR_ORDER);
}

/* 0 on failure, 1 otherwise. */
static int fix_disk(PedDevice *dev, PedDiskType *type,
	PedFileSystemType *fs_type, int boot, PedSector start, PedSector end)
{
	PedDisk *disk;
	PedPartition *part;
	PedGeometry *geom;
	PedConstraint *constraint;
	int ret = 0;

	disk = ped_disk_new_fresh(dev, type);
	if (!disk)
		goto out;

	start = map_sector_to_logical_sector(start, dev->sector_size);
	end = map_sector_to_logical_sector(end, dev->sector_size);
	part = ped_partition_new(disk, PED_PARTITION_NORMAL,
		fs_type, start, end);
	if (!part)
		goto disk;
	if (boot && !ped_partition_set_flag(part, PED_PARTITION_BOOT, 1))
		goto part;

	geom = ped_geometry_new(dev, start, end - start + 1);
	if (!geom)
		goto part;
	constraint = ped_constraint_exact(geom);
	ped_geometry_destroy(geom);
	if (!constraint)
		goto part;

	ret = ped_disk_add_partition(disk, part, constraint);
	ped_constraint_destroy(constraint);
	if (!ret)
		goto part;
	/* ped_disk_print(disk); */

	ret = ped_disk_commit(disk);
	goto disk;

part:
	ped_partition_destroy(part);
disk:
	ped_disk_destroy(disk);
out:
	return ret;
}

#endif /* __APPLE__ */

int main(int argc, char *argv[])
{
	struct args args = {
		/* Defaults. */
		.list_disk_types	= false,
		.list_fs_types		= false,

		.boot			= true,

#ifdef __APPLE__
		.disk_type		= "msdos",
		.fs_type		= "fat32",
#else
		.disk_type		= ped_disk_type_get("msdos"),
		.fs_type		= ped_file_system_type_get("fat32"),
#endif
		/* Skip first 1MB to avoid the partition table. */
		.first_sec		= MEGABYTE_SIZE / SECTOR_SIZE,
	};

#ifndef __APPLE__
	PedDevice *dev;
#endif
	int ret;

	/* Read parameters. */
	argp_parse(&argp, argc, argv, 0, NULL, &args);
	print_header(stdout, "fix");

	if (args.list_disk_types)
		list_disk_types();

	if (args.list_fs_types)
		list_fs_types();

	if (args.list_disk_types || args.list_fs_types) {
		/* If the user has asked for the types,
		 * she doesn't want to fix the drive yet.
		 */
		return 0;
	}

#ifdef __APPLE__
	ret = !fix_disk_mac(args.dev_filename,
		!strcmp(args.disk_type, "gpt"),
		!strcmp(args.fs_type, "exfat"),
		args.boot, args.first_sec, args.last_sec);
	if (!ret)
		printf("Drive `%s' was successfully fixed\n",
			args.dev_filename);
	return ret;
#else
	/* XXX If @dev is a partition, refer the user to
	 * the disk of this partition.
	 */
	dev = ped_device_get(args.dev_filename);
	if (!dev)
		return 1;

	ret = !fix_disk(dev, args.disk_type, args.fs_type, args.boot,
		args.first_sec, args.last_sec);
	printf("Drive `%s' was successfully fixed\n", args.dev_filename);
	ped_device_destroy(dev);
	return ret;
#endif
}
