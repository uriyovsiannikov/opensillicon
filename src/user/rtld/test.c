/* This init runs only inside the disposable rtld-check ISO. */
#include <stdio.h>
#include <unistd.h>
#include <sys/wait.h>

#ifndef LIBRARY
#include <sys/sysctl.h>
#include <sys/mman.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <abi/syscall.h>
#include <abi/exec.h>

#define CHECK(test) do { if (!(test)) { \
	dprintf(2, "text check line %d: %s\n", __LINE__, #test); \
	_exit(1); \
} } while (0)

static uint64_t counter(const char *name)
{
	uint64_t value;
	size_t size = sizeof(value);
	CHECK(sysctlbyname(name, &value, &size, NULL, 0) == 0 && size == sizeof(value));
	return value;
}

static void counts(uint64_t pages, uint64_t references)
{
	CHECK(counter("vm.textpages") == pages);
	CHECK(counter("vm.textrefs") == references);
}
#endif

#ifdef DRIVER
extern long __os_raw(long,long,long,long,long,long,long);

static long map(int fd, struct os_library_text *text, int count)
{
	return __os_raw(SYSCALL_MAP_LIBRARY, fd, 8192, (long)text, count, 0, 0);
}

static void snapshots(void)
{
	int fd = open("/tmp/text", O_RDWR | O_CREAT, 0600);
	CHECK(fd >= 0 && write(fd, "abcd", 4) == 4);
	struct os_library_text text[] = {{1,1,2}, {2,2,1}};
	CHECK(map(fd, text, 2) < 0);
	CHECK(map(fd, NULL, 1) < 0);
	CHECK(map(fd, text, OS_LIBRARY_MAX_TEXT+1) < 0);
	counts(0,0);
	long a = map(fd, text, 1), b = map(fd, text, 1);
	CHECK(a > 0 && b > 0 && a != b);
	unsigned char *first = (void *)a, *second = (void *)b;
	CHECK(!memcmp(first, "\0bc\0", 4) && !memcmp(second, first, 4096));
	CHECK(lseek(fd, 0, SEEK_CUR) == 4);
	counts(1,2);
	CHECK(lseek(fd, 1, SEEK_SET) == 1 && write(fd, "X", 1) == 1);
	long c = map(fd, text, 1);
	CHECK(c > 0 && !memcmp((void *)c, "\0Xc\0", 4));
	counts(2,3);
	CHECK(!mprotect(first, 4096, PROT_NONE));
	CHECK(!mprotect(first, 8192, PROT_READ | PROT_WRITE));
	first[1] = 'Z';
	first[4096] = 77;
	CHECK(second[1] == 'b' && !second[4096]);
	counts(2,2);
	CHECK(!munmap(second,8192) && !munmap(first,8192) && !munmap((void *)c,8192));
	counts(0,0);
	CHECK(!close(fd) && !unlink("/tmp/text"));
	puts("text snapshots and private writes");
}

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
	snapshots();
	if (!run("/bin/sh", 0) || !run("/bin/libc-test", 0) ||
	    unlink("/usr/local/lib/libfixture.so.1") || !run("/bin/libc-test", 127) ||
	    unlink("/libexec/ld-opensillicon.so.1") || !run("/bin/sh", 126) ||
	    !run("/rescue/sh", 0))
		return 1;
	counts(0,0);
	puts("RTLD_CHECK_PASS");
	return 0;
}
#elif defined(LIBRARY)
int answer = 40;
static int private_data = 7;
int increment(void) { return ++private_data; }
/* Return the real DSO address, not the executable's PLT entry. */
void *fixture_code(void) { return (void *)increment; }
__attribute__((constructor)) static void start(void) { answer++; }
__attribute__((destructor)) static void finish(void) { puts("fixture fini"); }
int result(void) { return answer; }
#else
extern int answer;
extern int result(void);
extern int increment(void);
extern void *fixture_code(void);
static _Thread_local volatile int number = 11;
static int ok;
__attribute__((constructor)) static void start(void)
{
	ok = number == 11 && result() == 41;
	answer++;
}

int main(int argc, char **argv)
{
	CHECK(ok && result() == 42);
	uint64_t pages = counter("vm.textpages");
	CHECK(pages > 1);
	if (argc == 3 && !strcmp(argv[1], "second")) {
		CHECK(pages == strtoull(argv[2], NULL, 10));
		counts(pages, 2*pages);
		CHECK(increment() == 8);
		volatile unsigned char *code = fixture_code();
		void *page = (void *)((uintptr_t)code & ~(uintptr_t)4095);
		CHECK(!mprotect(page, 4096, PROT_READ | PROT_WRITE));
		counts(pages, 2*pages - 1);
		*code ^= 1;
		CHECK(!mprotect(page, 4096, PROT_READ | PROT_EXEC));
		printf("shared text: %lu frames, %lu mappings\n", pages, 2*pages);
		return 0;
	}
	counts(pages, pages);
	CHECK(increment() == 8);
	char value[32];
	snprintf(value, sizeof(value), "%lu", pages);
	volatile unsigned char *code = fixture_code();
	unsigned char original = *code;
	pid_t child = fork();
	CHECK(child >= 0);
	if (!child) {
		counts(pages, 2*pages);
		CHECK(increment() == 9);
		execl("/bin/libc-test", "libc-test", "second", value, (char *)0);
		_exit(126);
	}
	int status;
	CHECK(waitpid(child, &status, 0) == child && WIFEXITED(status) && !WEXITSTATUS(status));
	counts(pages, pages);
	CHECK(*code == original && increment() == 9 && result() == 42);
	puts("ET_EXEC TLS and COPY");
	return 0;
}
#endif
