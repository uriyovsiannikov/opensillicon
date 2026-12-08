#define _GNU_SOURCE
#include <sys/socket.h>
#include <sys/un.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/syscall.h>
#include <errno.h>
#include <stdint.h>
#include <string.h>
#include "abi/syscall.h"
#include "abi/inet.h"
#include "abi/socket.h"
#include "abi/uio.h"
#include "abi/unix_socket.h"

_Static_assert(sizeof(struct sockaddr_in) == sizeof(struct os_sockaddr_in) &&
    offsetof(struct sockaddr_in, sin_family) == offsetof(struct os_sockaddr_in, family) &&
    offsetof(struct sockaddr_in, sin_port) == offsetof(struct os_sockaddr_in, port) &&
    offsetof(struct sockaddr_in, sin_addr) == offsetof(struct os_sockaddr_in, address), "IPv4 socket address layout");

_Static_assert(sizeof(struct iovec) == sizeof(struct os_iovec) && offsetof(struct iovec, iov_base) == offsetof(struct os_iovec, base) && offsetof(struct iovec, iov_len) == offsetof(struct os_iovec, length), "Native vector layout");

_Static_assert(sizeof(struct sockaddr_un) == sizeof(struct os_unix_address) &&
    offsetof(struct sockaddr_un, sun_path) == offsetof(struct os_unix_address, path), "Unix address layout");

_Static_assert(SOL_SOCKET == OS_SOL_SOCKET && IPPROTO_TCP == OS_SOL_TCP &&
    SO_TYPE == OS_SO_TYPE && SO_DOMAIN == OS_SO_DOMAIN && SO_PROTOCOL == OS_SO_PROTOCOL &&
    SO_ERROR == OS_SO_ERROR && SO_SNDBUF == OS_SO_SNDBUF && SO_RCVBUF == OS_SO_RCVBUF &&
    SO_KEEPALIVE == OS_SO_KEEPALIVE && SO_PEERCRED == OS_SO_PEERCRED &&
    TCP_NODELAY == OS_TCP_NODELAY, "socket options");

_Static_assert(SHUT_RD == OS_SHUT_RD && SHUT_WR == OS_SHUT_WR &&
    SHUT_RDWR == OS_SHUT_RDWR, "shutdown modes");

_Static_assert(AF_UNIX == OS_AF_UNIX && AF_INET == OS_AF_INET, "socket families");
_Static_assert(SOCK_STREAM == OS_SOCK_STREAM && SOCK_DGRAM == OS_SOCK_DGRAM, "socket types");
_Static_assert(IPPROTO_TCP == OS_IPPROTO_TCP && IPPROTO_UDP == OS_IPPROTO_UDP, "socket protocols");
long __os_native_call(long,long,long,long,long,long,long);
#define call __os_native_call
static long from_address(long address,long size,struct os_ipv4_endpoint *ep)
{
 if(!address) return -EFAULT;
 if(size<sizeof(struct sockaddr_in)) return -EINVAL;
 const struct sockaddr_in *in=(const void *)address;
 if(in->sin_family!=AF_INET) return -EAFNOSUPPORT;
 memcpy(ep->address,&in->sin_addr,4);
 ep->port=ntohs(in->sin_port);
 return 0;
}
static long to_address(const struct os_ipv4_endpoint *ep,long address,long length)
{
 if(!address) return 0;
 if(!length) return -EFAULT;
 struct sockaddr_in in={.sin_family=AF_INET,.sin_port=htons(ep->port)};
 memcpy(&in.sin_addr,ep->address,4);
 socklen_t *size=(void *)length;
 memcpy((void *)address,&in,*size<sizeof in ? *size : sizeof in);
 *size=sizeof in;
 return 0;
}
static long set_flags(long fd,long flags)
{
 if(fd<0) return fd;
 long r=0;
 if(flags&SOCK_CLOEXEC) r=call(SYSCALL_FCNTL,fd,2,1,0,0,0);
 if(r>=0 && (flags&SOCK_NONBLOCK)) r=call(SYSCALL_FCNTL,fd,4,0x800,0,0,0);
 if(r<0) { call(SYSCALL_CLOSE,fd,0,0,0,0,0); return r; }
 return fd;
}
static long unix_message(long number, long descriptor, struct msghdr *msg, long flags)
{
 int32_t descriptors[OS_UNIX_RIGHTS_MAX];
 size_t count = 0, control_capacity = msg->msg_controllen;
 int receiving = number == SYS_recvmsg;
 long allowed = receiving ? MSG_CMSG_CLOEXEC | MSG_DONTWAIT | MSG_PEEK : MSG_NOSIGNAL | MSG_DONTWAIT;
 if (flags & ~allowed) return -EOPNOTSUPP;
 if (msg->msg_name) return receiving ? -EOPNOTSUPP : -EISCONN;
 if (msg->msg_controllen && !msg->msg_control) return -EFAULT;
 if (!receiving) {
  size_t offset = 0;
  while (offset < msg->msg_controllen) {
   size_t remaining = msg->msg_controllen - offset;
   if (remaining < sizeof(struct cmsghdr)) { if (!offset) return -EINVAL; break; }
   struct cmsghdr header;
   memcpy(&header, (unsigned char *)msg->msg_control + offset, sizeof header);
   if (header.cmsg_len < sizeof header || header.cmsg_len > remaining) return -EINVAL;
   if (header.cmsg_level != SOL_SOCKET || header.cmsg_type != SCM_RIGHTS) return -EOPNOTSUPP;
   size_t bytes = header.cmsg_len - sizeof header;
   if (bytes % sizeof(int32_t)) return -EINVAL;
   size_t more = bytes / sizeof(int32_t);
   if (more > OS_UNIX_RIGHTS_MAX - count) return -EMSGSIZE;
   memcpy(descriptors + count, (unsigned char *)msg->msg_control + offset + sizeof header, bytes);
   count += more;
   size_t step = CMSG_ALIGN(header.cmsg_len);
   if (step >= remaining) break;
   offset += step;
  }
 } else if (msg->msg_controllen >= CMSG_LEN(sizeof(int32_t))) {
  count = (msg->msg_controllen - CMSG_LEN(0)) / sizeof(int32_t);
  if (count > OS_UNIX_RIGHTS_MAX) count = OS_UNIX_RIGHTS_MAX;
 }
 struct os_unix_message native = {
  .vectors = (uintptr_t)msg->msg_iov,
  .descriptors = (uintptr_t)descriptors,
  .vector_count = msg->msg_iovlen,
  .descriptor_count = count,
  .flags = (flags & MSG_DONTWAIT ? OS_UNIX_MSG_DONTWAIT : 0) |
   (flags & MSG_CMSG_CLOEXEC ? OS_UNIX_MSG_CLOEXEC : 0) |
   (flags & MSG_PEEK ? OS_UNIX_MSG_PEEK : 0) |
   (flags & MSG_NOSIGNAL ? OS_UNIX_MSG_NOSIGNAL : 0)
 };
 long result = call(receiving ? SYSCALL_UNIX_RECVMSG : SYSCALL_UNIX_SENDMSG,
  descriptor, (long)&native, 0, 0, 0, 0);
 if (receiving && result >= 0) {
  msg->msg_flags = native.result_flags & OS_UNIX_MSG_CTRUNC ? MSG_CTRUNC : 0;
  msg->msg_controllen = 0;
  if (native.descriptor_count) {
   size_t bytes = native.descriptor_count * sizeof(int32_t);
   size_t used = CMSG_SPACE(bytes);
   if (used > control_capacity) used = CMSG_LEN(bytes);
   struct cmsghdr *header = msg->msg_control;
   memset(header, 0, used);
   header->cmsg_len = CMSG_LEN(bytes);
   header->cmsg_level = SOL_SOCKET;
   header->cmsg_type = SCM_RIGHTS;
   memcpy(CMSG_DATA(header), descriptors, bytes);
   msg->msg_controllen = used;
  }
 }
 return result;
}

long __os_network(long n,long a,long b,long c,long d,long e,long f)
{
 if(n==SYS_socketpair) {
  if(b & ~(SOCK_CLOEXEC|SOCK_NONBLOCK|SOCK_STREAM|SOCK_DGRAM)) return -EINVAL;
  int pair[2];
  long r=call(SYSCALL_SOCKETPAIR,a,b & ~(SOCK_CLOEXEC|SOCK_NONBLOCK),c,d,0,0);
  if(r<0) return r;
  memcpy(pair,(const void *)d,sizeof pair);
  r=set_flags(pair[0],b);
  if(r<0) { call(SYSCALL_CLOSE,pair[1],0,0,0,0,0); return r; }
  r=set_flags(pair[1],b);
  if(r<0) { call(SYSCALL_CLOSE,pair[0],0,0,0,0,0); return r; }
  return 0;
 }
 if(n==SYS_recvmsg || n==SYS_sendmsg) {
  struct msghdr *msg=(void *)b;
  if(!msg) return -EFAULT;
  if(msg->msg_iovlen>OS_IOV_MAX) return -EMSGSIZE;
  long kind=call(SYSCALL_SOCKET_KIND,a,0,0,0,0,0);
  if(kind<0) return kind;
  if(kind==OS_SOCKET_KIND_UNIX) return unix_message(n,a,msg,c);
  if(kind!=OS_SOCKET_KIND_UDP) {
   /* Native stream writes return EPIPE without generating SIGPIPE.
    * Receives deliver no ancillary descriptors, so CLOEXEC is vacuous. */
   long allowed=n==SYS_sendmsg ? MSG_NOSIGNAL : MSG_CMSG_CLOEXEC;
   if(c & ~allowed) return -EOPNOTSUPP;
   if(n==SYS_sendmsg) {
    if(msg->msg_controllen) return -EOPNOTSUPP;
    if(msg->msg_name) return -EISCONN;
    return call(SYSCALL_WRITEV,a,(long)msg->msg_iov,msg->msg_iovlen,0,0,0);
   }
   if(msg->msg_name) return -EOPNOTSUPP;
   long received=call(SYSCALL_READV,a,(long)msg->msg_iov,msg->msg_iovlen,0,0,0);
   if(received>=0) { msg->msg_controllen=0; msg->msg_flags=0; }
   return received;
  }
  size_t total=0;
  for(size_t i=0;i<msg->msg_iovlen;i++) {
   if(msg->msg_iov[i].iov_len>(size_t)INT64_MAX-total) return -EINVAL;
   total+=msg->msg_iov[i].iov_len;
  }
  unsigned char payload[512];
  size_t limit=sizeof payload;
  if(n==SYS_sendmsg) {
   if(msg->msg_controllen) return -EOPNOTSUPP;
   if(total>limit) return -EMSGSIZE;
   size_t size=total<limit ? total : limit, copied=0;
   for(size_t i=0;i<msg->msg_iovlen && copied<size;i++) {
    size_t chunk=msg->msg_iov[i].iov_len;
    if(chunk>size-copied)chunk=size-copied;
    if(chunk)memcpy(payload+copied,msg->msg_iov[i].iov_base,chunk);
    copied+=chunk;
   }
   return __os_network(SYS_sendto,a,(long)payload,size,c,(long)msg->msg_name,msg->msg_namelen);
  }
  if(c & ~MSG_TRUNC) return -EOPNOTSUPP;
  long got=__os_network(SYS_recvfrom,a,(long)payload,
      limit,0,
      (long)msg->msg_name,(long)&msg->msg_namelen);
  if(got<0)return got;
  size_t size=(size_t)got<total ? (size_t)got : total, copied=0;
  for(size_t i=0;i<msg->msg_iovlen && copied<size;i++) {
   size_t chunk=msg->msg_iov[i].iov_len;
   if(chunk>size-copied)chunk=size-copied;
   if(chunk)memcpy(msg->msg_iov[i].iov_base,payload+copied,chunk);
   copied+=chunk;
  }
  msg->msg_controllen=0;
  msg->msg_flags=(size_t)got>total ? MSG_TRUNC : 0;
  return c & MSG_TRUNC ? got : (long)size;
 }
 if(n==SYS_socket) {
  long type=b & ~(SOCK_CLOEXEC|SOCK_NONBLOCK);
  return set_flags(call(SYSCALL_SOCKET,a,type,c,0,0,0),b);
 }
 if(n==SYS_getsockopt || n==SYS_setsockopt)
  return call(n==SYS_getsockopt ? SYSCALL_GETSOCKOPT : SYSCALL_SETSOCKOPT,a,b,c,d,e,0);
 if(n==SYS_accept || n==SYS_accept4) {
  if(n==SYS_accept) d=0;
  if(d & ~(SOCK_CLOEXEC|SOCK_NONBLOCK)) return -EINVAL;
  return set_flags(call(SYSCALL_ACCEPT,a,b,c,0,0,0),d);
 }
 if(n==SYS_shutdown) return call(SYSCALL_SHUTDOWN,a,b,0,0,0,0);
 if(n==SYS_listen) return call(SYSCALL_LISTEN,a,b,0,0,0,0);
 switch(n) {
 case SYS_bind: case SYS_connect:
 case SYS_getsockname: case SYS_getpeername: case SYS_sendto: case SYS_recvfrom:
  break;
 default: return -ENOSYS;
 }
 long kind=call(SYSCALL_SOCKET_KIND,a,0,0,0,0,0);
 if(kind<0) return kind;
 int unix_socket=kind==OS_SOCKET_KIND_UNIX, tcp=kind==OS_SOCKET_KIND_TCP;
 struct os_ipv4_endpoint ep={0};
 long op, r;
 switch(n) {
 case SYS_bind: case SYS_connect:
  if(unix_socket) return call(n==SYS_bind ? SYSCALL_BIND : SYSCALL_CONNECT,a,b,c,0,0,0);
  r=from_address(b,c,&ep); if(r<0)return r;
  op=n==SYS_bind ? SYSCALL_BIND : SYSCALL_CONNECT;
  return call(op,a,(long)&ep,sizeof ep,0,0,0);
 case SYS_getsockname: case SYS_getpeername:
  if(!b || !c) return -EFAULT;
  op=n==SYS_getsockname ? SYSCALL_GETSOCKNAME : SYSCALL_GETPEERNAME;
  if(unix_socket) {
   socklen_t *length=(void *)c;
   r=call(op,a,b,*length,0,0,0);
   if(r>=0) *length=(socklen_t)r;
   return r<0 ? r : 0;
  }
  r=call(op,a,(long)&ep,sizeof ep,0,0,0);
  return r<0 ? r : to_address(&ep,b,c);
 case SYS_sendto:
  d &= ~MSG_NOSIGNAL; /* Native writes do not generate SIGPIPE. */
  if(c<0) return -EINVAL;
  if(d) return -EOPNOTSUPP;
  if(unix_socket || tcp) {
   if(e) return -EISCONN;
   return call(SYSCALL_WRITE,a,b,c,0,0,0);
  }
  if(!e) return call(SYSCALL_UDP_SEND,a,b,c,0,0,0);
  r=from_address(e,f,&ep); if(r<0)return r;
  return call(SYSCALL_UDP_SENDTO,a,b,c,(long)&ep,0,0);
 case SYS_recvfrom:
  if(c<0) return -EINVAL;
  if(d) return -EOPNOTSUPP;
  if(unix_socket || tcp) {
   if(e) return -EOPNOTSUPP;
   return call(SYSCALL_READ,a,b,c,0,0,0);
  } else {
   unsigned char payload[512];
   if(e && !f) return -EFAULT;
   r=call(SYSCALL_UDP_RECVFROM,a,(long)payload,sizeof payload,(long)&ep,0,0);
   if(r<0)return r;
   long converted=to_address(&ep,e,f);
   if(converted<0)return converted;
   if(r>c)r=c;
   if(r) memcpy((void *)b,payload,r);
   return r;
  }
 }
 return -ENOSYS;
}
