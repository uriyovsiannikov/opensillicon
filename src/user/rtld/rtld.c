/* Freestanding x86-64 ELF interpreter. No self relocations or libc calls. */
#include <abi/syscall.h>
#include <abi/exec.h>
#include <elf.h>
#include <stdint.h>
#include <stddef.h>

#define MAX_OBJECTS 48
#define MAX_PHDR OS_LIBRARY_MAX_TEXT
#define PAGE 4096UL
#define DOWN(x) ((x) & -PAGE)
#define UP(x) DOWN((x) + PAGE - 1)
typedef uintptr_t Addr;
typedef void (*hook)(void);
extern long __os_raw(long,long,long,long,long,long,long);
#define sys(n,a,b,c) __os_raw(SYSCALL_##n,(long)(a),(long)(b),(long)(c),0,0,0)

struct object {
	const char *name;
	Addr base;
	Elf64_Phdr ph[MAX_PHDR];
	size_t count;
	Elf64_Dyn *dyn;
	Addr tags[DT_NUM];
	Elf64_Sym *symbols;
	uint32_t nsyms, nbuckets;
	const uint32_t *buckets, *chains;
	const char *strings;
	int visited;
};

static struct object objects[MAX_OBJECTS], *order[MAX_OBJECTS];
static size_t total = 1, initialized;

static void message(const char *s)
{
	size_t n = 0;
	while (s[n]) n++;
	sys(WRITE,2,s,n);
}

static _Noreturn void fail(const char *s)
{
	message("ld-opensillicon: ");
	message(s);
	message("\n");
	sys(EXIT_GROUP,127,0,0);
	__builtin_trap();
}

static int equal(const char *a, const char *b)
{
	while (*a && *a == *b) a++, b++;
	return *a == *b;
}

static void read_at(long fd, Addr offset, void *buf, size_t size)
{
	if ((long)offset < 0 || sys(LSEEK,fd,offset,0) != (long)offset)
		fail("seek failed");
	while (size) {
		long n = sys(READ,fd,buf,size);
		if (n <= 0) fail("short read");
		size -= n;
		buf = (char *)buf + n;
	}
}

static long open_lib(const char *dir, const char *name)
{
	char path[256];
	size_t i = 0;
	while (*dir) path[i++] = *dir++;
	while (*name) {
		if (*name == '/' || i >= sizeof(path)-1) fail("bad dependency name");
		path[i++] = *name++;
	}
	path[i] = 0;
	return sys(OPENAT,OS_AT_FDCWD,path,0);
}

static void map_library(struct object *o)
{
	Elf64_Ehdr h;
	struct os_library_text text[MAX_PHDR];
	size_t count = 0;
	Addr end = 0;
	long fd = open_lib("/lib/",o->name);
	if (fd < 0) fd = open_lib("/usr/lib/",o->name);
	if (fd < 0) fd = open_lib("/usr/local/lib/",o->name);
	if (fd < 0) fail(o->name);
	read_at(fd,0,&h,sizeof h);
	if (h.e_ident[0] != 127 || h.e_ident[1] != 'E' || h.e_ident[2] != 'L' ||
	    h.e_ident[3] != 'F' || h.e_ident[EI_CLASS] != ELFCLASS64 ||
	    h.e_ident[EI_DATA] != ELFDATA2LSB || h.e_machine != EM_X86_64 ||
	    h.e_type != ET_DYN || h.e_phentsize != sizeof *o->ph || h.e_phnum > MAX_PHDR)
		fail(o->name);
	o->count = h.e_phnum;
	read_at(fd,h.e_phoff,o->ph,o->count * sizeof *o->ph);
	for (size_t i = 0; i < o->count; i++) {
		Elf64_Phdr *p = o->ph+i;
		if (p->p_type == PT_TLS && p->p_memsz) fail("DSO TLS unsupported");
		if (p->p_type != PT_LOAD || (!p->p_memsz && !p->p_filesz)) continue;
		if (p->p_filesz > p->p_memsz || DOWN(p->p_vaddr) < end ||
		    p->p_vaddr > OS_LIBRARY_MAX_SPAN || p->p_memsz > OS_LIBRARY_MAX_SPAN-p->p_vaddr ||
		    !(p->p_flags & PF_R) || (p->p_flags & (PF_W|PF_X)) == (PF_W|PF_X) ||
		    p->p_align > PAGE || (p->p_offset ^ p->p_vaddr) % PAGE)
			fail("invalid LOAD");
		if ((p->p_flags & PF_X) && p->p_filesz)
			text[count++] = (struct os_library_text){
				p->p_vaddr, p->p_offset, p->p_filesz
			};
		end = UP(p->p_vaddr + p->p_memsz);
	}
	long base = count ? __os_raw(SYSCALL_MAP_LIBRARY, fd, end, (long)text,
	    count, 0, 0) : sys(MMAP,end,3,0);
	if (!end || base <= 0) fail("mmap failed");
	o->base = base;
	for (size_t i = 0; i < o->count; i++) {
		Elf64_Phdr *p = o->ph+i;
		if (p->p_type == PT_LOAD && !(p->p_flags & PF_X) && p->p_filesz)
			read_at(fd,p->p_offset,(void *)(base+p->p_vaddr),p->p_filesz);
	}
	sys(CLOSE,fd,0,0);
}

static void *checked(struct object *o, Addr v, size_t n, unsigned flags)
{
	for (size_t i = 0; i < o->count; i++) {
		Elf64_Phdr *p = o->ph+i;
		if (p->p_type == PT_LOAD && (p->p_flags & flags) == flags &&
		    v >= p->p_vaddr && n <= p->p_memsz && v-p->p_vaddr <= p->p_memsz-n)
			return (void *)(o->base+v);
	}
	fail("ELF address outside segment");
}

static const char *string(struct object *o, Addr offset)
{
	if (offset >= o->tags[DT_STRSZ]) fail("invalid string");
	return o->strings+offset;
}

static void parse(struct object *o)
{
	for (size_t i = 0; i < o->count; i++) {
		Elf64_Phdr *p = o->ph+i;
		if (p->p_type != PT_DYNAMIC) continue;
		if (o->dyn) fail("duplicate dynamic table");
		o->dyn = checked(o,p->p_vaddr,p->p_filesz,PF_R);
		size_t n = p->p_filesz/sizeof *o->dyn;
		for (size_t j = 0; ; j++) {
			if (j >= n) fail("unterminated dynamic table");
			Addr tag = o->dyn[j].d_tag;
			if (!tag) break;
			if (tag == DT_TEXTREL || tag == DT_REL || tag == DT_RELR)
				fail("unsupported relocation format");
			if (tag < DT_NUM) o->tags[tag] = o->dyn[j].d_un.d_val;
		}
	}
	Addr *t = o->tags;
	if ((t[DT_RELASZ] && t[DT_RELAENT] != sizeof(Elf64_Rela)) ||
	    (t[DT_PLTRELSZ] && t[DT_PLTREL] != DT_RELA))
		fail("invalid RELA format");
	if (!t[DT_HASH] || !t[DT_STRSZ] || t[DT_SYMENT] != sizeof(Elf64_Sym))
		fail("missing ELF hash or symbol table");
	uint32_t *hash = checked(o,t[DT_HASH],8,PF_R);
	o->nbuckets = hash[0];
	o->nsyms = hash[1];
	if (!o->nbuckets || !o->nsyms) fail("empty ELF hash");
	checked(o,t[DT_HASH],(2UL+o->nbuckets+o->nsyms)*sizeof *hash,PF_R);
	o->buckets = hash+2;
	o->chains = o->buckets+o->nbuckets;
	o->symbols = checked(o,t[DT_SYMTAB],o->nsyms*sizeof(Elf64_Sym),PF_R);
	o->strings = checked(o,t[DT_STRTAB],t[DT_STRSZ],PF_R);
	if (o->strings[t[DT_STRSZ]-1]) fail("unterminated string table");
}

static struct object *find(const char *name)
{
	for (size_t i = 1; i < total; i++)
		if (equal(objects[i].name,name)) return objects+i;
	if (total == MAX_OBJECTS) fail("too many libraries");
	struct object *o = objects+total++;
	o->name = name;
	map_library(o);
	parse(o);
	return o;
}

/* DT_HASH uses the ELF SysV hash even when DT_GNU_HASH is also present. */
static uint32_t elf_hash(const char *name)
{
	uint32_t h = 0;
	while (*name) {
		h = (h << 4) + (unsigned char)*name++;
		uint32_t top = h & 0xf0000000U;
		h = (h ^ (top >> 24)) & ~top;
	}
	return h;
}

static Addr lookup(const char *name, size_t first, size_t last, size_t bytes)
{
	uint32_t hash = elf_hash(name);
	for (size_t i = first; i < last; i++) {
		struct object *o = objects+i;
		uint32_t left = o->nsyms;
		for (uint32_t j = o->buckets[hash % o->nbuckets]; j; j = o->chains[j]) {
			if (j >= o->nsyms || !left--) fail("invalid ELF hash chain");
			Elf64_Sym *s = o->symbols+j;
			if (!s->st_shndx || ELF64_ST_BIND(s->st_info) == STB_LOCAL ||
			    (s->st_other & 3) == STV_HIDDEN || !equal(name,string(o,s->st_name)))
				continue;
			if (bytes > s->st_size) fail("COPY size mismatch");
			if (bytes) checked(o,s->st_value,bytes,PF_R);
			return (s->st_shndx == SHN_ABS ? 0 : o->base)+s->st_value;
		}
	}
	return 0;
}

static void relocate(struct object *o, Addr table, size_t size)
{
	if (!size) return;
	if (size % sizeof(Elf64_Rela)) fail("bad RELA");
	Elf64_Rela *r = checked(o,table,size,PF_R);
	for (size_t i = 0; i < size/sizeof *r; i++, r++) {
		unsigned type = ELF64_R_TYPE(r->r_info), idx = ELF64_R_SYM(r->r_info);
		if (!type) continue;
		if (idx >= o->nsyms) fail("invalid symbol");
		Elf64_Sym *s = o->symbols+idx;
		int copy = type == R_X86_64_COPY;
		Addr *dest = checked(o,r->r_offset,copy ? s->st_size : sizeof(Addr),PF_W);
		if (type == R_X86_64_RELATIVE) {
			*dest = o->base+r->r_addend;
			continue;
		}
		const char *name = string(o,s->st_name);
		Addr value;
		if (copy && o != objects) fail("COPY in shared object");
		if (!copy && s->st_shndx && (ELF64_ST_BIND(s->st_info) == STB_LOCAL ||
		    (s->st_other & 3) != STV_DEFAULT))
			value = (s->st_shndx == SHN_ABS ? 0 : o->base)+s->st_value;
		else
			value = lookup(name,copy,total,copy ? s->st_size : 0);
		if (!value && (copy || ELF64_ST_BIND(s->st_info) != STB_WEAK)) fail(name);
		if (copy) {
			for (size_t k = 0; k < s->st_size; k++)
				((char *)dest)[k] = ((char *)value)[k];
		} else if (type == R_X86_64_64) *dest = value+r->r_addend;
		else if (type == R_X86_64_GLOB_DAT || type == R_X86_64_JUMP_SLOT)
			*dest = value;
		else fail("unsupported x86-64 relocation");
	}
}

static void protect(Addr base, Addr length, int mode)
{
	if (length && sys(MPROTECT,base,length,mode)) fail("mprotect failed");
}

static void seal(struct object *o)
{
	Addr prev = 0;
	for (size_t i = 0; i < o->count; i++) {
		Elf64_Phdr *p = o->ph+i;
		if (p->p_type != PT_LOAD || (!p->p_memsz && !p->p_filesz)) continue;
		Addr start = DOWN(p->p_vaddr);
		protect(o->base+prev,start-prev,0);
		prev = UP(p->p_vaddr+p->p_memsz);
		protect(o->base+start,prev-start,1 | (p->p_flags & PF_W) |
		    ((p->p_flags & PF_X) ? 4 : 0));
	}
	for (size_t i = 0; i < o->count; i++) {
		Elf64_Phdr *p = o->ph+i;
		if (p->p_type != PT_GNU_RELRO) continue;
		checked(o,p->p_vaddr,p->p_memsz,PF_W);
		Addr start = DOWN(p->p_vaddr);
		protect(o->base+start,DOWN(p->p_vaddr+p->p_memsz)-start,1);
	}
}

static void array(struct object *o, int tag, int size, int reverse)
{
	size_t bytes = o->tags[size];
	if (!bytes) return;
	if (bytes % sizeof(hook)) fail("bad constructor array");
	hook *a = checked(o,o->tags[tag],bytes,PF_R);
	size_t n = bytes/sizeof *a;
	for (size_t i = 0; i < n; i++) a[reverse ? n-1-i : i]();
}

static void init_object(struct object *o)
{
	if (o->visited) return;
	o->visited = 1;
	for (Elf64_Dyn *d = o->dyn; d->d_tag; d++)
		if (d->d_tag == DT_NEEDED) init_object(find(string(o,d->d_un.d_val)));
	if (o->tags[DT_INIT]) ((hook)(o->base+o->tags[DT_INIT]))();
	array(o,DT_INIT_ARRAY,DT_INIT_ARRAYSZ,0);
	order[initialized++] = o;
}

static void init(void)
{
	array(objects,DT_PREINIT_ARRAY,DT_PREINIT_ARRAYSZ,0);
	init_object(objects);
}

static void fini(void)
{
	while (initialized) {
		struct object *o = order[--initialized];
		array(o,DT_FINI_ARRAY,DT_FINI_ARRAYSZ,1);
		if (o->tags[DT_FINI]) ((hook)(o->base+o->tags[DT_FINI]))();
	}
}

Addr rtld(Addr *stack)
{
	Addr *aux = stack+stack[0]+2, entry = 0;
	Elf64_Phdr *ph = NULL;
	while (*aux++) {}
	for (; *aux; aux += 2) {
		if (*aux == AT_ENTRY) entry = aux[1];
		if (*aux == AT_PHDR) ph = (void *)aux[1];
		if (*aux == AT_PHNUM) objects->count = aux[1];
	}
	if (!ph || !entry || objects->count > MAX_PHDR) fail("invalid auxv");
	for (size_t i = 0; i < objects->count; i++) {
		objects->ph[i] = ph[i];
		if (ph[i].p_type == PT_PHDR) objects->base = (Addr)ph-ph[i].p_vaddr;
	}
	parse(objects);
	for (size_t i = 0; i < total; i++)
		for (Elf64_Dyn *d = objects[i].dyn; d->d_tag; d++)
			if (d->d_tag == DT_NEEDED) find(string(objects+i,d->d_un.d_val));
	for (size_t i = total; i--;) {
		struct object *o = objects+i;
		Addr *t = o->tags;
		relocate(o,t[DT_RELA],t[DT_RELASZ]);
		relocate(o,t[DT_JMPREL],t[DT_PLTRELSZ]);
		if (i) seal(o);
	}
	void (*install)(hook,hook) = (void *)lookup("__os_rtld_hooks",1,total,0);
	if (install) install(init,fini);
	return entry;
}
