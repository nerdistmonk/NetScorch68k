/* Stands in for newlib's <fcntl.h>, whose O_NONBLOCK, O_NDELAY and O_ASYNC
 * macros break Open Transport's enum of the same names. The values are
 * newlib's (sys/_default_fcntl.h), which open() reads (posix68k.c's
 * _open_r: access mode, O_CREAT, O_EXCL and O_TRUNC; newlib's stdio
 * handles O_APPEND). */
#ifndef NETSCORCH_COMPAT_FCNTL_H
#define NETSCORCH_COMPAT_FCNTL_H

#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_ACCMODE (O_RDONLY | O_WRONLY | O_RDWR)
#define O_APPEND 0x0008
#define O_CREAT 0x0200
#define O_TRUNC 0x0400
#define O_EXCL 0x0800

int open(const char *, int, ...);

#endif
