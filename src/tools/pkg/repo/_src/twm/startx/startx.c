/* OpenSillicon graphical session supervisor. */
#include "abi/ioctl.h"
#include "abi/process_info.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t stopping;
static void stop(int signo) { (void)signo; stopping = 1; }

static int display_socket(void)
{
	struct sockaddr_un address = {.sun_family = AF_UNIX};
	static const char path[] = "/tmp/.X11-unix/X0";
	int fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0) return -1;
	memcpy(address.sun_path, path, sizeof(path));
	if (connect(fd, (struct sockaddr *)&address,
	    offsetof(struct sockaddr_un, sun_path) + sizeof(path)) < 0) {
		close(fd); return -1;
	}
	return fd;
}

static pid_t launch(char *const argv[])
{
	pid_t pid = fork();
	if (pid == 0) {
		signal(SIGINT, SIG_DFL); signal(SIGTERM, SIG_DFL);
		execv(argv[0], argv);
		fprintf(stderr, "startx: cannot execute %s: %s\n", argv[0], strerror(errno));
		_exit(127);
	}
	if (pid < 0) perror("startx: fork");
	return pid;
}

static int xfce_environment(char *runtime)
{
	const char *home = getenv("HOME");
	if (!home || *home != '/') {
		errno = EINVAL;
		return -1;
	}
	const char *config_dirs = getenv("XDG_CONFIG_DIRS");
	if ((!config_dirs || !*config_dirs) && setenv("XDG_CONFIG_DIRS", "/usr/etc/xdg", 1) < 0)
		return -1;
	if (setenv("DESKTOP_SESSION", "xfce", 1) < 0 ||
	    setenv("XDG_SESSION_TYPE", "x11", 1) < 0 ||
	    setenv("XDG_CURRENT_DESKTOP", "XFCE", 1) < 0 ||
	    setenv("XDG_MENU_PREFIX", "xfce-", 1) < 0 ||
	    unsetenv("SESSION_MANAGER") < 0)
		return -1;
	const char *dir = getenv("XDG_RUNTIME_DIR");
	struct stat st;
	if (dir && *dir == '/' && stat(dir, &st) == 0 && S_ISDIR(st.st_mode) &&
	    st.st_uid == geteuid() && (st.st_mode & 0777) == 0700)
		return 0;
	strcpy(runtime, "/tmp/xfce-session-XXXXXX");
	if (!mkdtemp(runtime)) {
		*runtime = '\0';
		return -1;
	}
	return setenv("XDG_RUNTIME_DIR", runtime, 1);
}

static int stop_child(pid_t child, unsigned grace_intervals)
{
	if (child <= 0 || waitpid(child, NULL, WNOHANG) == child) return 0;
	if (kill(child, SIGTERM) < 0 && errno != ESRCH) return -1;
	for (unsigned i = 0; i < grace_intervals; i++) {
		pid_t state = waitpid(child, NULL, WNOHANG);
		if (state == child || (state < 0 && errno == ECHILD)) return 0;
		struct timespec delay = {0, 100000000};
		nanosleep(&delay, NULL);
	}
	if (waitpid(child, NULL, WNOHANG) == child) return 0;
	if (kill(child, SIGKILL) < 0 && errno != ESRCH) return -1;
	pid_t result;
	do result = waitpid(child, NULL, 0); while (result < 0 && errno == EINTR);
	return result < 0 && errno != ECHILD ? -1 : 0;
}

static int stop_xfce_clients(pid_t server)
{
	struct os_process_info processes[OS_PROCESS_INFO_MAX];
	uint64_t parent = getpid();
	int error = 0;
	/* On OpenSillicon, orphaned children are adopted by their grandparent.
	 * Reap the D-Bus runner's remaining descendants before closing X. */
	for (;;) {
		size_t size = sizeof(processes);
		if (sysctlbyname("kern.proc.all", processes, &size, NULL, 0) < 0)
			return -1;
		int found = 0;
		for (size_t i = 0; i < size / sizeof(processes[0]); i++) {
			if (processes[i].parent_pid != parent || processes[i].pid == (uint64_t)server)
				continue;
			if (stop_child((pid_t)processes[i].pid, 10) < 0)
				error = errno;
			else
				found = 1;
		}
		if (!found) {
			errno = error;
			return error ? -1 : 0;
		}
	}
}

int main(int argc, char **argv)
{
	int xfce = argc == 2 && !strcmp(argv[1], "xfce");
	if (argc != 1 && !xfce) {
		fputs("usage: startx [xfce]\n", stderr);
		return 2;
	}
	if (setenv("DISPLAY", ":0", 1) < 0) {
		perror("startx: set DISPLAY");
		return 1;
	}
	char *server_args[] = {"/usr/bin/X", ":0", NULL};
	char *wm_args[] = {"/usr/bin/twm", "-display", ":0", "-f", "/usr/etc/twmrc", NULL};
	char *xfce_args[] = {"/usr/bin/dbus-run-session", "--", "/usr/bin/xfce4-session", NULL};
	char *wallpaper_args[] = {"/usr/bin/feh", "--no-fehbg", "--bg-fill",
	    "/usr/share/xorg/background.jpg", NULL};
	char *term_args[] = {"/usr/bin/xterm", "-display", ":0", "-geometry", "80x24+40+40",
	    "-e", "/bin/sh", "--xterm", NULL};
	char **commands[] = {server_args, xfce ? xfce_args : wm_args,
	    xfce ? NULL : wallpaper_args, xfce ? NULL : term_args};
	pid_t children[4] = {-1, -1, -1, -1};
	char runtime[sizeof("/tmp/xfce-session-XXXXXX")] = "";
	int result = 1, fd, status, framebuffer_console = 0;
	const char *failed_child = NULL;
	int failed_status = 0;
	const char *failure = NULL;
	int failure_error = 0;
	/* Check executables before taking over the framebuffer. */
	for (unsigned i = 0; i < 4; i++) {
		if (!commands[i]) continue;
		const char *path = commands[i][0];
		fd = open(path, 0);
		if (fd < 0) { fprintf(stderr, "startx: missing %s\n", path); return 1; }
		close(fd);
	}
	if (xfce && access(xfce_args[2], X_OK) < 0) {
		fprintf(stderr, "startx: cannot execute %s: %s\n", xfce_args[2], strerror(errno));
		return 1;
	}
	fd = display_socket();
	if (fd >= 0) { close(fd); fputs("startx: display :0 already active\n", stderr); return 1; }
	struct sigaction action = {.sa_handler = stop};
	sigemptyset(&action.sa_mask);
	if (sigaction(SIGINT, &action, NULL) < 0 ||
	    sigaction(SIGTERM, &action, NULL) < 0) {
		perror("startx: install signal handlers");
		return 1;
	}
	if (ioctl(STDOUT_FILENO, OS_TIOCSFB, &framebuffer_console) < 0) {
		perror("startx: cannot suppress framebuffer console output");
		return 1;
	}
	if (xfce && xfce_environment(runtime) < 0) {
		failure = "configure XFCE session environment"; failure_error = errno; goto cleanup;
	}
	children[0] = launch(commands[0]);
	if (children[0] < 0) { failure = "fork X server"; failure_error = errno; goto cleanup; }
	for (unsigned i = 0; i < 200 && !stopping; i++) {
		fd = display_socket();
		if (fd >= 0) break;
		struct timespec delay = {0, 50000000};
		nanosleep(&delay, NULL);
	}
	if (fd < 0 || stopping) {
		failure = "display :0 did not become ready";
		goto cleanup;
	}
	close(fd);
	children[1] = launch(commands[1]);
	if (children[1] < 0) { failure = "fork desktop session"; failure_error = errno; goto cleanup; }
	if (xfce) {
		puts("startx: TinyX and XFCE launched");
		goto supervise;
	}
	{
		struct timespec delay = {0, 300000000};
		nanosleep(&delay, NULL);
	}
	/* The terminal must remain available even if wallpaper decoding stalls. */
	children[3] = launch(commands[3]);
	if (children[3] < 0) { failure = "fork terminal"; failure_error = errno; goto cleanup; }
	children[2] = launch(commands[2]);
	if (children[2] < 0) { failure = "fork wallpaper client"; failure_error = errno; goto cleanup; }
	for (unsigned i = 0; i < 100 && !stopping; i++) {
		pid_t pid = waitpid(children[2], &status, WNOHANG);
		if (pid == children[2]) {
			if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
				fputs("startx: could not set desktop wallpaper\n", stderr);
			children[2] = -1;
			break;
		}
		if (pid < 0 && errno != EINTR) {
			failure = "wait for wallpaper client"; failure_error = errno;
			goto cleanup;
		}
		struct timespec delay = {0, 100000000};
		nanosleep(&delay, NULL);
	}
	if (children[2] > 0) {
		fputs("startx: wallpaper timed out; continuing without it\n", stderr);
		kill(children[2], SIGKILL);
		while (waitpid(children[2], &status, 0) < 0 && errno == EINTR) {}
		children[2] = -1;
	}
	puts("startx: TinyX, twm and xterm launched");
supervise:
	while (!stopping) {
		pid_t pid = waitpid(-1, &status, 0);
		if (pid < 0) {
			if (errno == EINTR) continue;
			failure = "wait for desktop clients"; failure_error = errno;
			break;
		}
		for (unsigned i = 0; i < 4; i++) {
			if (children[i] != pid) continue;
			failed_child = commands[i][0];
			failed_status = status;
			children[i] = -1;
		}
		if (!failed_child) continue;
		result = WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : 1;
		break;
	}
cleanup:
	if (stopping) result = 0;
	/* Clients leave first so they can still communicate with the server. */
	for (int i = 3; i >= 1; i--)
		if (stop_child(children[i], xfce ? 10 : 1) < 0) perror("startx: stop session client");
	if (xfce && stop_xfce_clients(children[0]) < 0) {
		failure = "reap XFCE clients";
		failure_error = errno;
		result = 1;
	}
	if (stop_child(children[0], 20) < 0) {
		perror("startx: stop X server");
		result = 1;
	}
	if (*runtime && rmdir(runtime) < 0 && errno != ENOENT) {
		/* Session services can leave files in the private fallback directory. */
		char *remove_args[] = {"/bin/rm", "-rf", "--", runtime, NULL};
		pid_t cleaner = launch(remove_args), waited;
		do {
			waited = cleaner > 0 ? waitpid(cleaner, &status, 0) : -1;
		} while (cleaner > 0 && waited < 0 && errno == EINTR);
		if (waited < 0 || !WIFEXITED(status) || WEXITSTATUS(status)) {
			fputs("startx: could not remove the XFCE runtime directory\n", stderr);
			result = 1;
		}
	}
	framebuffer_console = 1;
	if (ioctl(STDOUT_FILENO, OS_TIOCSFB, &framebuffer_console) < 0)
		perror("startx: cannot restore framebuffer console output");
	if (result != 0 && failure != NULL)
		fprintf(stderr, "startx: %s%s%s\n", failure,
		    failure_error ? ": " : "", failure_error ? strerror(failure_error) : "");
	if (result != 0 && failed_child != NULL) {
		if (WIFSIGNALED(failed_status))
			fprintf(stderr, "startx: %s terminated by signal %d\n",
			    failed_child, WTERMSIG(failed_status));
		else if (WIFEXITED(failed_status))
			fprintf(stderr, "startx: %s exited with status %d\n",
			    failed_child, WEXITSTATUS(failed_status));
	}
	return result;
}
