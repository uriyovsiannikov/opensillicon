/* Run constructors only once musl has installed TLS and environ. */
typedef void (*hook)(void);
static hook init, fini;

void __os_rtld_hooks(hook start, hook end)
{
	init = start;
	fini = end;
}

void __libc_start_init(void)
{
	if (init) init();
}

void __libc_exit_fini(void)
{
	if (fini) fini();
}
