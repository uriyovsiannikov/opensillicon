#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/disk.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include "common/uuid.h"
#include "../storage/storage.h"
#include "../storage/install_copy.h"
#include "ui.h"
#include "dual.h"

#define TARGET "/mnt"
static FILE *journal;
static const char *stage = "preflight";
static void
note(const char *format, ...)
{
	va_list args;
	va_start(args, format);
	if (ui_active()) {
		char text[512];
		vsnprintf(text, sizeof(text), format, args);
		ui_note(text);
	} else {
		vprintf(format, args);
		fflush(stdout);
	}
	va_end(args);
	if (journal) {
		va_start(args, format);
		vfprintf(journal, format, args);
		va_end(args);
		fflush(journal);
	}
}
static int
line(char *out, size_t size)
{
	if (!fgets(out, (int)size, stdin))
		return -1;
	size_t n = strlen(out);
	if (!n || out[n - 1] != '\n') {
		int c;
		while ((c = fgetc(stdin)) != '\n' && c != EOF) {
		}
		return -1;
	}
	while (n && (out[n - 1] == '\n' || out[n - 1] == '\r'))
		out[--n] = 0;
	return 0;
}
static int
disk_path(const char *text, char out[32])
{
	const char *p = text;
	if (!strncmp(p, "/dev/", 5))
		p += 5;
	if (strlen(p) + 5 >= 32)
		return -ENAMETOOLONG;
	strcpy(out, "/dev/");
	strcat(out, p);
	return storage_valid_path(out, 0) ? 0 : -EINVAL;
}
static int
live_root(void)
{
	int fd = open("/dev/ram0", O_RDONLY);
	if (fd < 0)
		return 0;
	struct os_disk_partinfo info;
	int live = ioctl(fd, DIOCGPARTINFO, &info) == 0 &&
	    (info.flags & OS_DISK_MOUNTED);
	close(fd);
	return live;
}
static int
directory(const char *path, unsigned mode)
{
	if (mkdir(path, mode) == 0)
		return 0;
	if (errno != EEXIST)
		return -errno;
	struct stat st;
	if (stat(path, &st) != 0)
		return -errno;
	return S_ISDIR(st.st_mode) ? 0 : -ENOTDIR;
}
static size_t
read_disks(struct disk_choice disks[STORAGE_DISK_COUNT])
{
	size_t count = 0;
	for (unsigned i = 0; i < STORAGE_DISK_COUNT; i++) {
		struct disk_choice *disk = &disks[count];
		storage_disk_path(i, disk->path);
		struct storage_device device;
		if (storage_open(&device, disk->path, 0))
			continue;
		struct os_disk_partinfo info;
		if (ioctl(device.fd, DIOCGPARTINFO, &info) == 0) {
			(void)ioctl(device.fd, DIOCGMODEL, disk->model);
			(void)ioctl(device.fd, DIOCGIDENT, disk->serial);
			disk->mib = device.io.bytes / (1024 * 1024);
			disk->writable = (info.flags & OS_DISK_RAW_WRITE_ALLOWED) &&
			    !(info.flags & OS_DISK_PARTITION);
			count++;
		}
		storage_close(&device);
	}
	return count;
}

static int
choose_disk(char path[32], bool dual)
{
	struct disk_choice disks[STORAGE_DISK_COUNT] = {0};
	size_t count = read_disks(disks);
	if (ui_active()) {
		int selected = ui_choose_disk(disks, count, dual);
		if (selected == UI_DISK_CANCELLED)
			return 1;
		if (selected < 0)
			return selected;
		strcpy(path, disks[selected].path);
		return 0;
	}
	puts("Available SATA and NVMe disks:");
	for (size_t i = 0; i < count; i++)
		printf("  %s  %llu MiB  %s  serial=%s%s\n", disks[i].path,
		    disks[i].mib, disks[i].model, disks[i].serial,
		    disks[i].writable ? "" : "  [IN USE]");
	fputs("Target disk: ", stdout);
	fflush(stdout);
	char answer[128];
	if (line(answer, sizeof(answer)) || !strcmp(answer, "q"))
		return 1;
	return disk_path(answer, path);
}

static int
boot_sources(bool creating_gpt)
{
	static const char *paths[] = {
	    "/boot/BOOTX64.EFI", "/boot/kernel.elf", "/boot/init.cpi"};
	for (unsigned i = 0; i < 3; i++) {
		int fd = open(paths[i], O_RDONLY);
		if (fd < 0)
			return -errno;
		unsigned char bytes[8];
		ssize_t n = read(fd, bytes, sizeof(bytes));
		close(fd);
		if (n != sizeof(bytes) || (i == 0 && memcmp(bytes, "MZ", 2)) ||
		    (i == 1 &&
			memcmp(bytes,
			    "\x7f"
			    "ELF",
			    4)) ||
		    (i == 2 && memcmp(bytes, "070701", 6) &&
			memcmp(bytes, "070702", 6)))
			return -EINVAL;
	}
	/* Existing GPT partitions already have UUIDs. */
	if (!creating_gpt)
		return 0;
	int fd = open("/dev/urandom", O_RDONLY);
	if (fd < 0)
		return -errno;
	unsigned char random[48];
	ssize_t n = read(fd, random, sizeof(random));
	close(fd);
	return n == sizeof(random) ? 0 : -EAGAIN;
}
static int
run(char **argv)
{
	if (journal)
		fflush(journal);
	pid_t pid = fork();
	if (pid < 0)
		return -errno;
	if (pid == 0) {
		if (journal &&
		    (dup2(fileno(journal), 1) < 0 ||
			dup2(fileno(journal), 2) < 0))
			_exit(126);
		execv(argv[0], argv);
		_exit(127);
	}
	int status = 0;
	if (waitpid(pid, &status, 0) != pid)
		return -errno;
	if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
		note("%s failed: child status %d\n", stage, status);
		return -EIO;
	}
	return 0;
}
static int
install_boot(char *mode, char *uuid, char *path, const struct esp_menu *menu)
{
	char options[ESP_ENTRY_MAX][sizeof("--efi=") + 37 + ESP_PATH_MAX];
	char *args[6 + ESP_ENTRY_MAX] = {"/bin/installboot", mode, "-r", uuid, path};
	for (unsigned i = 0; i < menu->count; i++) {
		char id[37];
		uuid_format(menu->entries[i].uuid, id);
		snprintf(options[i], sizeof(options[i]), "--efi=%s:%s", id, menu->entries[i].path);
		args[5 + i] = options[i];
	}
	return run(args);
}

static int
progress(void *context, const char *path, size_t done, size_t total)
{
	const char *action = context;
	if (journal &&
	    (fprintf(journal, "%s %s\n", action, path) < 0 ||
		fflush(journal) != 0))
		return -EIO;
	if (ui_active()) {
		ui_progress(action, done, total);
	} else if (done % 20 == 0 || done == total) {
		printf("%s: %u/%u entries\n", action, (unsigned)done,
		    (unsigned)total);
		fflush(stdout);
	}
	return 0;
}
static int
save_journal(void)
{
	int error = directory(TARGET "/var", 0755);
	if (!error)
		error = directory(TARGET "/var/log", 0755);
	if (error)
		return error;
	if (fflush(journal) != 0)
		return -errno;
	int source = open("/tmp/scinstall.log", O_RDONLY);
	if (source < 0)
		return -errno;
	int output = open(
	    TARGET "/var/log/install.log", O_WRONLY | O_CREAT | O_TRUNC, 0600);
	if (output < 0) {
		error = -errno;
		close(source);
		return error;
	}
	unsigned char buffer[4096];
	for (;;) {
		ssize_t n = read(source, buffer, sizeof(buffer));
		if (n < 0) {
			error = -errno;
			break;
		}
		if (!n)
			break;
		for (ssize_t done = 0; done < n;) {
			ssize_t w =
			    write(output, buffer + done, (size_t)(n - done));
			if (w <= 0) {
				error = w < 0 ? -errno : -EIO;
				break;
			}
			done += w;
		}
		if (error)
			break;
	}
	if (!error && fsync(output) != 0)
		error = -errno;
	if (close(output) != 0 && !error)
		error = -errno;
	if (close(source) != 0 && !error)
		error = -errno;
	return error;
}
int
main(int argc, char **argv)
{
	bool dual = argc > 1 && !strcmp(argv[1], "--dual");
	if (dual) {
		argc--;
		argv++;
	}
	bool preview = argc == 3 && !strcmp(argv[1], "-N");
	bool text = argc == 2 && !strcmp(argv[1], "--text");
	if (argc != 1 && !preview && !text) {
		fputs("usage: scinstall [--dual] [--text | -N disk]\n", stderr);
		return 2;
	}
	if (geteuid() != 0) {
		fputs(
		    "scinstall: select OpenSillicon Installer in the Live boot menu (root required).\n",
		    stderr);
		return 1;
	}
	if (!live_root()) {
		fputs(
		    "scinstall: installation is allowed only from the Live RAM root.\n",
		    stderr);
		return 1;
	}
	journal = fopen("/tmp/scinstall.log", "w");
	if (!journal) {
		perror("scinstall log");
		return 1;
	}
	if (!preview && !text)
		(void)ui_open();
	if (dual)
		note("Dual boot: preserve GPT and use two prepared partitions.\n");
	else
		note("Whole disk: all data on the selected disk will be replaced.\n");
	char answer[128], path[32];
	int selection = preview ? disk_path(argv[2], path) : choose_disk(path, dual);
	if (selection) {
		bool terminal_error = ui_active() && selection < 0;
		ui_close();
		if (terminal_error)
			note("Cannot read installer keyboard: %s (errno %d). No disk writes.\n",
			    strerror(-selection), -selection);
		else if (selection < 0)
			note("Invalid disk name; no disk writes.\n");
		else
			note("Installation cancelled; no disk writes.\n");
		fclose(journal);
		return terminal_error ? 1 : selection < 0 ? 2 : 0;
	}
	ui_reset();
	struct storage_device d = {.fd = -1};
	struct os_disk_partinfo original;
	char model[41] = {0}, ident[256] = {0};
	struct gpt_layout plan = {0};
	struct dual_targets targets = {0};

	char root_path[40], esp_path[40], inode_text[16], uuid[37];
	struct sfs_layout fsplan;
	struct install_tree tree = {0};
	int mounted = 0, error = storage_open(&d, path, 0);
	if (!error && ioctl(d.fd, DIOCGPARTINFO, &original) != 0)
		error = -errno;
	if (!error &&
	    ((original.flags & OS_DISK_PARTITION) ||
		!(original.flags & OS_DISK_RAW_WRITE_ALLOWED)))
		error = -EBUSY;
	if (!error &&
	    (ioctl(d.fd, DIOCGMODEL, model) != 0 ||
		ioctl(d.fd, DIOCGIDENT, ident) != 0))
		error = -errno;
	if (!error && dual) {
		stage = "prepared partition selection";
		error = ioctl(d.fd, DIOCREREADGPT) ? -errno : dual_find(path, &targets);
		if (error) {
			note("Need one unused ESP and one unused SilliconFS partition.\n");
			note("Check both GPT copies and target attributes.\n");
			note("No GPT or filesystem writes.\n");
			goto failed;
		}
		plan.root_sectors = targets.root.media_bytes / d.io.sector;
	} else if (!error)
		error = gpt_layout_plan(&d.io, 512, &plan);
	if (error)
		goto failed;
	snprintf(root_path, sizeof(root_path), "%sp%u", path,
	    dual ? targets.root.partition_number : 2U);
	snprintf(esp_path, sizeof(esp_path), "%sp%u", path,
	    dual ? targets.esp.partition_number : 1U);
	if (dual) {
		stage = "EFI partition preflight";
		uuid_format(targets.root.uuid, uuid);
		error = install_boot("-N", uuid, esp_path, &targets.menu);
		if (error)
			goto failed;
	}
	stage = "preflight";
	unsigned char probe[4096];
	if (!error)
		error = d.io.read(d.io.context, 0, probe, d.io.sector);
	if (!error)
		error = d.io.read(
		    d.io.context, d.io.bytes - d.io.sector, probe, d.io.sector);
	if (!error && ioctl(d.fd, DIOCGFLUSH) != 0)
		error = -errno;
	if (!error)
		error = boot_sources(!dual);
	if (!error)
		error = directory(TARGET, 0755);
	if (!error) {
		note("Scanning and verifying Live files...\n");
		error = install_tree_scan(&tree, "/");
	}
	if (!error)
		error = install_tree_target_check(&tree, TARGET);
	uint32_t inodes = 4096;
	while (inodes < tree.count + 16)
		inodes *= 2;
	if (!error) {
		struct storage_io target = d.io;
		target.bytes = plan.root_sectors * d.io.sector;
		error = sfs_plan(&target, inodes, &fsplan);
		if (!error &&
		    tree.required_blocks > fsplan.blocks - fsplan.data_start)
			error = -ENOSPC;
	}
	if (error)
		goto failed;
	note("Target: %s | %s | serial=%s | %llu bytes\n", path, model, ident,
	    (unsigned long long)d.io.bytes);
	if (dual) {
		for (unsigned i = 0; i < targets.menu.count; i++) {
			char id[37];
			uuid_format(targets.menu.entries[i].uuid, id);
			note("EFI %.8s %s\n", id, targets.menu.entries[i].path);
		}
		note("Limine: %u additional entries%s\n", targets.menu.count,
		    targets.menu.truncated ? " (scan limit reached)" : "");
		note("Keep GPT and all other partitions.\n");
		note("Format EFI: %s (%llu MiB)\n", esp_path,
		    (unsigned long long)(targets.esp.media_bytes >> 20));
		note("Format root: %s (%llu MiB)\n", root_path,
		    (unsigned long long)(targets.root.media_bytes >> 20));
	} else
		note("New GPT, EFI 512 MiB, SilliconFS %llu MiB, %u inodes\n",
		    (unsigned long long)(plan.root_sectors * d.io.sector >> 20), inodes);
	note(
	    "Source: %u entries, %llu file bytes\n",
	    (unsigned)tree.count, (unsigned long long)tree.file_bytes);
	if (preview) {
		note("Preview complete; no partition or filesystem writes.\n");
		storage_close(&d);
		install_tree_free(&tree);
		fclose(journal);
		return 0;
	}
	char confirmation[64];
	if (dual)
		snprintf(confirmation, sizeof(confirmation), "FORMAT %s %s",
		    esp_path + 5, root_path + 5);
	else
		snprintf(confirmation, sizeof(confirmation), "ERASE %s", path);
	int confirmed;
	if (ui_active()) {
		confirmed = ui_confirm(confirmation, dual);
	} else {
		note("To confirm, type: %s\nConfirmation: ", confirmation);
		confirmed = !line(answer, sizeof(answer)) && !strcmp(answer, confirmation);
	}
	if (confirmed <= 0) {
		ui_close();
		if (confirmed < 0)
			note("Cannot read installer keyboard: %s (errno %d). No disk writes.\n",
			    strerror(-confirmed), -confirmed);
		else
			note("Installation cancelled; no disk writes.\n");
		storage_close(&d);
		install_tree_free(&tree);
		fclose(journal);
		return confirmed < 0 ? 1 : 0;
	}
	note("Rechecking source and target...\n");
	error = install_tree_recheck(&tree);
	if (error)
		goto failed;
	/* Revalidate identity and in-use state immediately before launching
	 * writers. */
	char current_ident[256];
	struct os_disk_partinfo current;
	if (ioctl(d.fd, DIOCGPARTINFO, &current) != 0 ||
	    ioctl(d.fd, DIOCGIDENT, current_ident) != 0)
		error = -errno;
	if (!error &&
	    (memcmp(&current, &original, sizeof(current)) ||
		strcmp(current_ident, ident)))
		error = -EAGAIN;
	if (error)
		goto failed;
	if (dual && ioctl(d.fd, DIOCREREADGPT) != 0) {
		error = -errno;
		goto failed;
	}
	storage_close(&d);
	if (dual) {
		stage = "rechecking prepared partitions";
		note("[1/7] %s\n", stage);
		struct dual_targets current_targets;
		error = dual_find(path, &current_targets);
		if (!error && memcmp(&targets, &current_targets, sizeof(targets)))
			error = -EAGAIN;
	} else {
		stage = "GPT creation";
		note("[1/7] %s\n", stage);
		char *gpart[] = {"/bin/gpart", "bootlayout", "-F", path, NULL};
		error = run(gpart);
	}
	if (error)
		goto failed;
	int fd = open(root_path, O_RDONLY);
	if (fd < 0) {
		error = -errno;
		goto failed;
	}
	struct os_disk_partinfo rootinfo;
	error = ioctl(fd, DIOCGPARTINFO, &rootinfo) == 0 ? 0 : -errno;
	close(fd);
	if (error)
		goto failed;
	if (dual && memcmp(&rootinfo, &targets.root, sizeof(rootinfo))) {
		error = -EAGAIN;
		goto failed;
	}
	uuid_format(rootinfo.uuid, uuid);
	note("Root PARTUUID=%s\n", uuid);
	snprintf(inode_text, sizeof(inode_text), "%u", inodes);
	stage = "root filesystem creation";
	note("[2/7] %s\n", stage);
	char *newfs[] = {
	    "/bin/newfs_silliconfs", "-F", "-i", inode_text, root_path, NULL};
	error = run(newfs);
	if (error)
		goto failed;

	if (mount(root_path, TARGET, "silliconfs", 0, NULL) != 0) {
		error = -errno;
		goto failed;
	}
	mounted = 1;
	stage = "copying system files";
	note("[3/7] %s\n", stage);
	error = install_tree_copy(&tree, TARGET, progress, "Copied");
	if (error)
		goto failed;
	stage = "verifying written files";
	ui_clear_progress();
	note("[4/7] %s\n", stage);
	error = install_tree_verify(&tree, TARGET, progress, "Verified");
	if (error)
		goto failed;
	stage = "UEFI boot installation";
	note("[5/7] %s\n", stage);
	if (dual) {
		error = dual_check_esp(esp_path, &targets.esp);
		if (error)
			goto failed;
	}
	error = install_boot("-F", uuid, esp_path, &targets.menu);
	if (error)
		goto failed;
	stage = "installation journal and filesystem flush";
	note("[6/7] %s\n", stage);
	error = save_journal();
	if (error)
		goto failed;
	if (umount2(TARGET, 0) != 0) {
		error = -errno;
		goto failed;
	}
	mounted = 0;
	stage = "final disk flush";
	note("[7/7] %s\n", stage);
	error = storage_open(&d, path, 0);
	if (!error && ioctl(d.fd, DIOCGFLUSH) != 0)
		error = -errno;
	if (error)
		goto failed;
	storage_close(&d);
	install_tree_free(&tree);
	note(
	    "INSTALLATION COMPLETE: %s\nRemove the Live USB before booting the installed system.\n",
	    path);
	if (dual)
		note("UEFI: select %s /EFI/BOOT/BOOTX64.EFI\n", esp_path);
	bool reboot_now;
	if (ui_active()) {
		reboot_now = ui_reboot();
		ui_close();
		note("Installation complete on %s.\n", path);
	} else {
		fputs("Reboot now? [y/N]: ", stdout);
		fflush(stdout);
		reboot_now = !line(answer, sizeof(answer)) &&
		    (!strcmp(answer, "y") || !strcmp(answer, "Y"));
	}
	if (reboot_now) {
		stage = "reboot";
		char *reboot[] = {"/bin/reboot", NULL};
		(void)run(reboot);
	}
	fclose(journal);
	return 0;
failed:
	note(
	    "INSTALLATION FAILED at %s (errno %d), path=%s. See /tmp/scinstall.log\n",
	    stage, -error, tree.failed_path);
	if (mounted && umount2(TARGET, 0) != 0)
		note(
		    "Target remains mounted at %s; close files and retry umount (errno %d).\n",
		    TARGET, errno);
	if (ui_active()) {
		ui_wait();
		ui_close();
	}
	if (d.fd >= 0)
		storage_close(&d);
	install_tree_free(&tree);
	fclose(journal);
	return 1;
}
