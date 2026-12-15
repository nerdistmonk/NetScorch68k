/* Stands in for newlib's <fcntl.h>, whose O_NONBLOCK, O_NDELAY and O_ASYNC
 * macros break Open Transport's enum of the same names. The values are
 * newlib's (sys/_default_fcntl.h), which Retro68's open() reads; it acts
 * on O_CREAT and O_TRUNC only, and opens every file read-write. */
#ifndef NETSCORCH_COMPAT_FCNTL_H
#define NETSCORCH_COMPAT_FCNTL_H

#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_APPEND 0x0008
#define O_CREAT 0x0200
#define O_TRUNC 0x0400
#define O_EXCL 0x0800

int open(const char *, int, ...);

#endif
