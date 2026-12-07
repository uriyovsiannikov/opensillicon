#define _GNU_SOURCE
#include <errno.h>
#include <sched.h>
#include <stdarg.h>
#include <stdint.h>
#include <sys/syscall.h>
#include "abi/thread.h"
#include "abi/syscall.h"
long __os_syscall(long,long,long,long,long,long,long);
long __os_native_call(long,long,long,long,long,long,long);
void __os_thread_start(void);
int __set_thread_area(void *p) { return __os_syscall(SYS_arch_prctl,0x1002,(long)p,0,0,0,0); }
int __clone(int (*fn)(void *),void *stack,int flags,void *arg,...)
{
 const unsigned supported = CLONE_VM | CLONE_FS | CLONE_FILES | CLONE_SIGHAND
  | CLONE_THREAD | CLONE_SYSVSEM | CLONE_SETTLS | CLONE_PARENT_SETTID
  | CLONE_CHILD_CLEARTID | CLONE_DETACHED;
 if ((unsigned)flags != supported) return -ENOTSUP;
 va_list ap;
 va_start(ap,arg);
 void *ptid=va_arg(ap,void *), *tls=va_arg(ap,void *), *ctid=va_arg(ap,void *);
 va_end(ap);
 struct os_thread_create request = {
  (uintptr_t)__os_thread_start, (uintptr_t)stack & -16UL,
  (uintptr_t)fn, (uintptr_t)arg, (uintptr_t)tls,
  (uintptr_t)ptid, (uintptr_t)ctid
 };
 return __os_native_call(SYSCALL_THREAD_CREATE,(long)&request,0,0,0,0,0);
}
