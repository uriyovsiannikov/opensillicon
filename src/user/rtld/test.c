/* This init runs only inside the disposable rtld-check ISO. */
#include <stdio.h>
#include <unistd.h>
#include <sys/wait.h>

#ifdef DRIVER
static int run(const char *path, int expected)
{
	pid_t child = fork();
	if (child == 0) {
		execl(path, path, "-c", "help", (char *)0);
		_exit(126);
	}
	int status;
	return child > 0 && waitpid(child, &status, 0) == child &&
	    WIFEXITED(status) && WEXITSTATUS(status) == expected;
}

int main(void)
{
	if (!run("/bin/sh", 0) || !run("/bin/libc-test", 0) ||
	    unlink("/usr/local/lib/libfixture.so.1") || !run("/bin/libc-test", 127) ||
	    unlink("/libexec/ld-opensillicon.so.1") || !run("/bin/sh", 126) ||
	    !run("/rescue/sh", 0))
		return 1;
	puts("RTLD_CHECK_PASS");
	return 0;
}
#elif defined(LIBRARY)
int answer = 40;
__attribute__((constructor)) static void start(void) { answer++; }
__attribute__((destructor)) static void finish(void) { puts("fixture fini"); }
int result(void) { return answer; }
#else
extern int answer;
extern int result(void);
static _Thread_local volatile int number = 11;
static int ok;
__attribute__((constructor)) static void start(void)
{
	ok = number == 11 && result() == 41;
	answer++;
}

int main(void)
{
	if (!ok || result() != 42) return 1;
	puts("ET_EXEC TLS and COPY");
	return 0;
}
#endif
