/* -*- Mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
/*
 * The contents of this file are subject to the Netscape Public License
 * Version 1.0 (the "NPL"); you may not use this file except in
 * compliance with the NPL.  You may obtain a copy of the NPL at
 * http://www.mozilla.org/NPL/
 * 
 * Software distributed under the NPL is distributed on an "AS IS" basis,
 * WITHOUT WARRANTY OF ANY KIND, either express or implied. See the NPL
 * for the specific language governing rights and limitations under the
 * NPL.
 * 
 * The Initial Developer of this code under the NPL is Netscape
 * Communications Corporation.  Portions created by Netscape are
 * Copyright (C) 1998 Netscape Communications Corporation.  All Rights
 * Reserved.
 */

#ifndef prmacos_h___
#define prmacos_h___

//
// This file contains all changes and additions which need to be made to the NSPR runtime 
// for the Macintosh platform (specifically the Metrowerks environment).  This file should 
// only be incluced in Macintosh builds.
//

#define PR_DLL_SUFFIX		""
#define _PR_NO_PREEMPT	1

#include "prinit.h"
#include "prio.h"
#include "prlong.h"
#include "prlock.h"
#include "prcvar.h"
#include "prsem.h"
#include "prthread.h"
#include "prtime.h"
#include "prproces.h"

#if !defined(MAC_NSPR_STANDALONE)
#include "macstdlibextras.h"
#endif

#include <stddef.h>
#include <setjmp.h>
#include <Errors.h>
#include <Types.h>

/* String helpers from mdmac.c. */
extern void PStrFromCStr(const char *src, Str255 dst);
extern void CStrFromPStr(ConstStr255Param pString, char **cString);

struct _MDProcess {
    PRInt8 notused;
};

struct _MDThread {
    jmp_buf jb;
    int osErrCode;
	PRLock		*asyncIOLock;
	PRCondVar	*asyncIOCVar;
    void *cookie;
    void *waitRef;		/* OT provider an async socket wait belongs to */
    PRBool notifyPending;
};

struct _MDThreadStack {
    PRInt8 notused;
};

struct _MDLock {
    PRInt8 notused;
};

struct _MDCVar {
    PRInt8 notused;
};

struct _MDSemaphore {
    PRInt8 notused;
};

struct _MDSegment {
    PRInt8 notused;
};

struct _MDCPU {
    PRInt8 notused;
};

struct _MDFileDesc {
    PRInt32 osfd;
};

/*
** Iinitialization Related definitions
*/

extern void _MD_EarlyInit(void);
extern void _MD_FinalInit(void);
#define _MD_EARLY_INIT		_MD_EarlyInit
#define _MD_FINAL_INIT		_MD_FinalInit

/*
** Interrupts Related definitions
*/

extern void _MD_StartInterrupts(void);
extern void _MD_StopInterrupts(void);
#define _MD_START_INTERRUPTS			_MD_StartInterrupts
#define _MD_STOP_INTERRUPTS	    		_MD_StopInterrupts
#define _MD_BLOCK_CLOCK_INTERRUPTS()
#define _MD_UNBLOCK_CLOCK_INTERRUPTS()
#define _MD_DISABLE_CLOCK_INTERRUPTS()

/*
** CPU Related definitions
*/

extern void _MD_PauseCPU(PRIntervalTime timeout);
#define _MD_PAUSE_CPU		_MD_PauseCPU
#define _MD_CLEANUP_BEFORE_EXIT()
#define _MD_EXIT(status)	exit(status)
#define _MD_INIT_CPUS()
#define _MD_INIT_RUNNING_CPU(cpu)

/*
** Process Related definitions
*/

extern struct PRProcess * _MD_CreateProcess(
    const char *path,
    char *const *argv,
    char *const *envp,
    const PRProcessAttr *attr);
#define _MD_CREATE_PROCESS _MD_CreateProcess

extern PRStatus _MD_DetachProcess(PRProcess *process);
#define _MD_DETACH_PROCESS _MD_DetachProcess

extern PRStatus _MD_WaitProcess(PRProcess *process, PRInt32 *exitCode);
#define _MD_WAIT_PROCESS _MD_WaitProcess

extern PRStatus _MD_KillProcess(PRProcess *process);
#define _MD_KILL_PROCESS _MD_KillProcess

/*
** Memory Segments Related definitions
*/

#define _MD_INIT_SEGS()

/*
** Thread Stacks Debugging Related definitions
*/

extern void _MD_InitStack(PRThreadStack *ts, int redZoneBytes);
extern void _MD_ClearStack(PRThreadStack *ts);
#define _MD_INIT_STACK		_MD_InitStack
#define _MD_CLEAR_STACK		_MD_ClearStack

/*
** Locks Related definitions
*/

#define _MD_EXIT_THREAD(thread)
#define _MD_INIT_LOCKS()
#define _MD_NEW_LOCK(lock) (PR_SUCCESS)
#define _MD_FREE_LOCK(lock)
#define _MD_LOCK(lock) ((void)(lock))
#define _MD_UNLOCK(lock) ((void)(lock))

/*
** Thread Related definitions
*/

PR_EXTERN(PRThread *) PR_GetPrimaryThread();

#if defined(powerc) || defined(__powerc)
#define _MD_GET_PC(_t) (*((PRUint32 *)((_t)->md.jb)))
#define _MD_GET_SP(_t) (*((PRUint32 *)((_t)->md.jb) + 2))
#define _MD_GET_TOC(_t) (*((PRUint32 *)((_t)->md.jb) + 3))
#define INIT_STACKPTR(stackTop) ((unsigned char*)stackTop - 128)
#define kDefaultMacintoshStackSize 58 * 1024
#define PR_NUM_GCREGS 70
#else
#ifdef __GNUC__
/* newlib m68k jmp_buf: sp at byte 8, return pc at byte 12 */
#define _MD_GET_PC(_t) (*((PRUint32 *)((_t)->md.jb) + 3))
#define _MD_GET_SP(_t) (*((PRUint32 *)((_t)->md.jb) + 2))
#else
#define _MD_GET_PC(_t) (*((PRUint32 *)((_t)->md.jb) + 6))
#define _MD_GET_SP(_t) (*((PRUint32 *)((_t)->md.jb) + 12))
#endif
#define INIT_STACKPTR(stackTop) ((unsigned char*)stackTop - 4)
#define kDefaultMacintoshStackSize 58 * 1024
#define PR_NUM_GCREGS 13
#endif

#define _MD_DEFAULT_STACK_SIZE kDefaultMacintoshStackSize

/*
** Initialize the thread machine dependent data structure
*/
extern PRStatus _MD_InitThread(PRThread *thread);
#define _MD_INIT_THREAD	_MD_InitThread

/*
** Clean-up the thread machine dependent data structure
*/
#define	_MD_CLEAN_THREAD(_thread)						\
    PR_BEGIN_MACRO				      					\
	PR_DestroyCondVar(_thread->md.asyncIOCVar);			\
	PR_DestroyLock(_thread->md.asyncIOLock);			\
    PR_END_MACRO


/*
** Initialize the thread context preparing it to execute _main.
*/
#if defined(powerc) || defined(__powerc)
#define _MD_INIT_CONTEXT(_thread, _sp, _main, _status)	\
    PR_BEGIN_MACRO				      					\
 	unsigned char *sp;									\
 	unsigned long *tvect;								\
    *((PRBool *)_status) = PR_TRUE;              		\
	(void) setjmp((_thread)->md.jb);			      					\
    sp = INIT_STACKPTR(_sp);							\
    (_MD_GET_SP(_thread)) = (long) sp;   				\
	tvect = (unsigned long *)_main;						\
    (_MD_GET_PC(_thread)) = (int) *tvect;   			\
    (_MD_GET_TOC(_thread)) = (int) *(tvect+1);   		\
	_thread->no_sched = 0;                              \
    PR_END_MACRO
#elif defined(__GNUC__)
/* setjmp lives in these out-of-line helpers (macthr.c), so no caller has a
   setjmp in its own frame and the optimiser can keep its locals in registers. */
extern void _MD_InitContext(PRThread *thread, char *top, void (*start)(void));
extern void _MD_SwitchContext(PRThread *thread);
#define _MD_INIT_CONTEXT(_thread, _sp, _main, _status)	\
    PR_BEGIN_MACRO				      					\
    *((PRBool *)_status) = PR_TRUE;              		\
    _MD_InitContext((_thread), (char *)(_sp), (void (*)(void))(_main)); \
    PR_END_MACRO
#else
#define _MD_INIT_CONTEXT(_thread, _sp, _main, _status)	\
    PR_BEGIN_MACRO				      					\
 	unsigned char *sp;									\
    *((PRBool *)_status) = PR_TRUE;              		\
	(void) setjmp((_thread)->md.jb);			      					\
    sp = INIT_STACKPTR(_sp);							\
    (_MD_GET_SP(_thread)) = (long) sp;   				\
    (_MD_GET_PC(_thread)) = (int) _main;   				\
	_thread->no_sched = 0;                              \
    PR_END_MACRO
#endif

/*
** Switch away from the current thread context by saving its state and
** calling the thread scheduler. Reload cpu when we come back from the
** context switch because it might have changed.
*/
/*    	ResetTimer();	before _PR_Schedule()		   		*/
#if defined(__GNUC__) && !defined(powerc) && !defined(__powerc)
#define _MD_SWITCH_CONTEXT(_thread) _MD_SwitchContext(_thread)
#else
#define _MD_SWITCH_CONTEXT(_thread)    	\
    PR_BEGIN_MACRO                     	\
    PR_ASSERT(_thread->no_sched);       \
	if (!setjmp(_thread->md.jb)) { 		\
        _MD_SET_LAST_THREAD(_thread);   \
	    _PR_Schedule();            		\
    } else {                            \
        PR_ASSERT(_MD_LAST_THREAD() !=_MD_CURRENT_THREAD()); \
        _MD_LAST_THREAD()->no_sched = 0; \
	}                              		\
    PR_END_MACRO
#endif

/*
** Restore a thread context that was saved by _MD_SWITCH_CONTEXT or
** initialized by _MD_INIT_CONTEXT.
*/
#define _MD_RESTORE_CONTEXT(_newThread)	    \
    PR_BEGIN_MACRO			    			\
	_MD_SET_CURRENT_THREAD(_newThread); 	\
    _newThread->no_sched = 1;		        \
	longjmp((_newThread)->md.jb, 1);			    			\
    PR_END_MACRO


#define _MD_ERRNO()	 _MD_CURRENT_THREAD()->md.osErrCode

extern PRStatus _MD_wait(PRThread *thread, PRIntervalTime timeout);
#define _MD_WAIT	_MD_wait

/*
** Combined thread model related definitions
*/

#define _MD_CREATE_THREAD(a,b,c,d,e,f) (PR_SUCCESS)
#define _MD_WAKEUP_WAITER(a)
#define _MD_SET_PRIORITY(a,b)
/* No native threads on the Mac, so nothing to yield to. */
#define _MD_YIELD()

/*
** File I/O Related definitions
*/

extern PRInt32 _PR_MD_WRITE_SYNC(PRFileDesc *fd, void *buf, PRInt32 amount);
#define    _PR_MD_WRITE_SYNC _MD_WRITE_SYNC

struct _MDDir {
	short		ioVRefNum;
	long		ioDirID;
	short		ioFDirIndex;
	char		*currentEntryName;
};

#define PR_DIRECTORY_SEPARATOR		'/'
#define PR_DIRECTORY_SEPARATOR_STR	"/"
#define PR_PATH_SEPARATOR		':'
#define PR_PATH_SEPARATOR_STR		":"

typedef enum IOOperation {
    READ_ASYNC,
    WRITE_ASYNC
} IOOperation;


#define _MD_INIT_IO()

struct stat;
extern PRInt32 _MD_Open(const char *path, PRIntn oflag, int mode);
extern PRInt32 ReadWriteProc(PRFileDesc *fd, void *buf, PRUint32 bytes, IOOperation op);
extern PRInt32 WriteSyncProc(PRFileDesc *fd, void *buf, PRUint32 bytes);
extern PRInt32 _MD_LSeek(PRFileDesc *fd, PRInt32 offset, int how);
extern PRInt32 _MD_FSync(PRFileDesc *fd);
extern PRInt32 _MD_Rename(const char *fromUnixPath, const char *toUnixPath);
extern PRInt32 _MD_Access(const char *unixPath, int amode);
extern PRInt32 _MD_GetFileInfo(const char *unixPath, PRFileInfo *info);
extern PRInt32 _MD_GetOpenFileInfo(const PRFileDesc *fd, PRFileInfo *info);
extern PRInt32 _MD_Stat(const char *path, struct stat *buf);
extern PRInt32 _MD_Delete(const char *unixPath);
extern PRInt32 _MD_CloseDir(struct _MDDir *mdDir);
extern PRInt32 _MD_MkDir(const char *unixPath, PRIntn mode);

#define _MD_OPEN 					_MD_Open
#ifdef __GNUC__
/* FSClose is a Pascal trap call; use a C wrapper (shims/nsprtoolbox.c) */
extern long _MD_MacCloseFile(long refNum);
#define _MD_CLOSE_FILE 				_MD_MacCloseFile
#else
#define _MD_CLOSE_FILE 				FSClose
#endif
#define _MD_READ(fd,buf,amount) 	ReadWriteProc(fd,buf,amount,READ_ASYNC)
#define _MD_WRITE(fd,buf,amount) 	ReadWriteProc(fd,(void *)(buf),amount,WRITE_ASYNC)
#define _MD_WRITE_SYNC(fd,buf,amount) WriteSyncProc(fd,(void *)(buf),amount)
#define _MD_GET_FILE_ERROR() 		_PR_MD_CURRENT_THREAD()->md.osErrCode
#define _MD_LSEEK 					_MD_LSeek
#define _MD_FSYNC 					_MD_FSync

/* to be implemented */
#define _MD_LSEEK64(a,b,c)           LL_ZERO
#define _MD_GETOPENFILEINFO64(fd,info)   -1
#define _MD_GETFILEINFO64(fd,info)   -1

#define _MD_IOQ_LOCK()
#define _MD_IOQ_UNLOCK()

/*
** File Manipulation definitions
*/

#define	_MD_RENAME 			_MD_Rename
#define	_MD_ACCESS 			_MD_Access

#define	_MD_GETFILEINFO 	_MD_GetFileInfo
#define	_MD_GETOPENFILEINFO _MD_GetOpenFileInfo

#define	_MD_STAT 			_MD_Stat

#define	_MD_DELETE 			_MD_Delete

extern PRStatus _MD_LockFile(PRInt32 osfd);
#define	_MD_LOCKFILE 		_MD_LockFile
extern PRStatus _MD_TLockFile(PRInt32 osfd);
#define	_MD_TLOCKFILE 		_MD_TLockFile
extern PRStatus _MD_UnlockFile(PRInt32 osfd);
#define	_MD_UNLOCKFILE		_MD_UnlockFile

/* 
** Directory enumeration related definitions 
*/

extern PRStatus _MD_OpenDir(struct _MDDir *md,const char *name);
#define	_MD_OPEN_DIR 		_MD_OpenDir

extern char* _MD_ReadDir(struct _MDDir *md,PRIntn flags);
#define	_MD_READ_DIR 		_MD_ReadDir

#define	_MD_CLOSE_DIR 		_MD_CloseDir

#define	_MD_MKDIR 			_MD_MkDir
#define	_MD_RMDIR 			_MD_Delete

/*
** Socket I/O Related definitions
*/

extern PRInt32 _MD_socket(int domain, int type, int protocol);
extern PRInt32 _MD_bind(PRFileDesc *fd, const PRNetAddr *addr, PRUint32 addrlen);
extern PRInt32 _MD_listen(PRFileDesc *fd, PRIntn backlog);
extern PRInt32 _MD_getsockname(PRFileDesc *fd, PRNetAddr *addr, PRUint32 *addrlen);
extern PRInt32 _MD_socketavailable(PRFileDesc *fd);
extern PRInt32 _MD_accept(PRFileDesc *fd, PRNetAddr *addr, PRUint32 *addrlen, PRIntervalTime timeout);
extern PRInt32 _MD_connect(PRFileDesc *fd, const PRNetAddr *addr, PRUint32 addrlen, PRIntervalTime timeout);
extern PRInt32 _MD_send(PRFileDesc *fd, const void *buf, PRInt32 amount, PRIntn flags, PRIntervalTime timeout);
extern PRInt32 _MD_recv(PRFileDesc *fd, void *buf, PRInt32 amount, PRIntn flags, PRIntervalTime timeout);
extern PRInt32 _MD_closesocket(PRInt32 osfd);
extern PRInt32 _MD_sendto(PRFileDesc *fd, const void *buf, PRInt32 amount, PRIntn flags, const PRNetAddr *addr, PRUint32 addrlen, PRIntervalTime timeout);
extern PRInt32 _MD_recvfrom(PRFileDesc *fd, void *buf, PRInt32 amount, PRIntn flags, PRNetAddr *addr, PRUint32 *addrlen, PRIntervalTime timeout);
extern PRInt32 _MD_poll(PRPollDesc *pds, PRIntn npds, PRIntervalTime timeout);
extern void _MD_makenonblock(PRFileDesc *fd);
extern PRInt32 _MD_writev(PRFileDesc *fd, struct PRIOVec *iov, PRInt32 iov_size, PRIntervalTime timeout);
PR_EXTERN(PRInt32) _MD_shutdown(PRFileDesc *fd, PRIntn how);
PR_EXTERN(PRStatus) _MD_getpeername(PRFileDesc *fd, PRNetAddr *addr, PRUint32 *addrlen);
extern void _MD_InitNetAccess(void);

#define _MD_SOCKET 			_MD_socket
#define _MD_BIND			_MD_bind
#define _MD_LISTEN			_MD_listen
#define _MD_GETSOCKNAME		_MD_getsockname

extern PRStatus _MD_getsockopt(PRFileDesc *fd, PRInt32 level, PRInt32 optname, char* optval, PRInt32* optlen);
#define _MD_GETSOCKOPT		_MD_getsockopt

extern PRStatus _MD_setsockopt(PRFileDesc *fd, PRInt32 level, PRInt32 optname, const char* optval, PRInt32 optlen);
#define _MD_SETSOCKOPT		_MD_setsockopt

#define _MD_SOCKETAVAILABLE	_MD_socketavailable
#define _MD_ACCEPT			_MD_accept
#define _MD_CONNECT			_MD_connect
#define _MD_SEND			_MD_send
#define _MD_RECV			_MD_recv
#define _MD_CLOSE_SOCKET	_MD_closesocket
#define _MD_SENDTO			_MD_sendto
#define _MD_RECVFROM		_MD_recvfrom
#define _MD_PR_POLL			_MD_poll
#define _MD_MAKE_NONBLOCK	_MD_makenonblock

#define _MD_GET_SOCKET_ERROR() 		_PR_MD_CURRENT_THREAD()->md.osErrCode

#define _PR_MD_MAP_SELECT_ERROR(x) 	(x)
/*
** Netdb Related definitions
*/
extern PRStatus _MD_gethostname(char *name, int namelen);
#define _MD_GETHOSTNAME		_MD_gethostname

/* 
	XXX _MD_WRITEV, _MD_SHUTDOWN & _MD_GETPEERNAME not done yet!!!
*/
#define _MD_WRITEV			_MD_writev
#define _MD_SHUTDOWN		_MD_shutdown
#define _MD_GETPEERNAME		_MD_getpeername


#ifdef OLD_MACSOCK_LIBRARY
#define _MD_SOCKET 			macsock_socket
#define _MD_LISTEN			macsock_listen
#define _MD_SEND(fd,buf,amount,flags,timeout)	macsock_send(fd->secret->md.osfd,buf,amount,flags)
#define _MD_SENDTO(fd,buf,amount,flags,addr,addrlen,timeout)	macsock_sendto(fd->secret->md.osfd,buf,amount,flags,(struct sockaddr *)addr,addrlen)
#define _MD_RECV(fd,buf,amount,flags,timeout)	macsock_recv(fd->secret->md.osfd,buf,amount,flags)
#define _MD_RECVFROM(fd,buf,amount,flags,addr,addrlen,timeout)	macsock_recvfrom(fd->secret->md.osfd,buf,amount,flags,(struct sockaddr *)addr,addrlen)
#define _MD_CLOSE_SOCKET	macsock_close
#define _MD_SHUTDOWN(a,b)	(0)

#define _MD_ACCEPT(fd,addr,addrlen,timeout)	macsock_accept(fd->secret->md.osfd,(struct sockaddr *)addr,addrlen)
#define _MD_CONNECT(fd,name,namelen,timeout)	macsock_connect(fd->secret->md.osfd,(struct sockaddr *)name,namelen)
#define _MD_BIND(fd,name,namelen)				macsock_bind(fd->secret->md.osfd,(struct sockaddr *)name,namelen)
#define _MD_GETSOCKNAME(fd,name,namelen)		macsock_getsockname(fd->secret->md.osfd,(struct sockaddr *)name,namelen)
#define _MD_GETPEERNAME(fd,name,namelen)		macsock_getpeername(fd->secret->md.osfd,(struct sockaddr *)name,namelen)
#define _MD_GETSOCKOPT(fd,level,optname,optval,optlen)		macsock_getsockopt(fd->secret->md.osfd,level,optname,optval,optlen)
#define _MD_SETSOCKOPT(fd,level,optname,optval,optlen)		macsock_setsockopt(fd->secret->md.osfd,level,optname,optval,optlen)
#define _MD_SOCKETAVAILABLE(fd,bytes)		macsock_socketavailable(fd->secret->md.osfd,bytes)
#endif

/*
** Memory Segements Related definitions
*/

#define _MD_INIT_SEGS()		
struct PRSegment;
extern PRStatus _MD_AllocSegment(struct PRSegment *seg, PRUint32 size, void *vaddr);
extern void _MD_FreeSegment(struct PRSegment *seg);
#define _MD_ALLOC_SEGMENT	_MD_AllocSegment
#define _MD_FREE_SEGMENT	_MD_FreeSegment

/*
** Time Related definitions
*/

#define kMacTimerInMiliSecs				(1UL)
extern PRIntervalTime _MD_GetInterval(void);
extern void MacintoshInitializeTime(void);
#define _MD_GET_INTERVAL 				_MD_GetInterval
#define _MD_INTERVAL_PER_SEC() 			(PR_MSEC_PER_SEC/kMacTimerInMiliSecs)
#define _MD_INTERVAL_INIT()

/*
** Environemnt Related definitions
*/

extern char *_MD_GetEnv(const char *name);
#define _MD_GET_ENV			_MD_GetEnv

extern int _MD_PutEnv(const char *variableCopy);
#define _MD_PUT_ENV			_MD_PutEnv

/*
** Following is old stuff to be looked at.
*/

#define GCPTR
#define CALLBACK
typedef int (*FARPROC)();
#define gcmemcpy(a,b,c) memcpy(a,b,c)


#define MAX_NON_PRIMARY_TIME_SLICES 	6

extern long gTimeSlicesOnNonPrimaryThread;
extern struct PRThread *gPrimaryThread;

typedef short PROSFD;

// Errors not found in the Mac StdCLib (newlib has them all)
#ifndef ENOENT
#define EACCES  		13      	// Permission denied
#define ENOENT			-43			// No such file or directory
#define	EMFILE			24			// Too many open files
#endif
#define _OS_INVALID_FD_VALUE -1

#define	STDERR_FILENO	2

#if !defined(MAC_NSPR_STANDALONE)
#define MAC_PATH_SEPARATOR 				':'
#define PATH_SEPARATOR 					':'
#define PATH_SEPARATOR_STR		        ":"
#define DIRECTORY_SEPARATOR				'/'
#define DIRECTORY_SEPARATOR_STR			"/"
#endif

#define UNIX_THIS_DIRECTORY_STR			"./"
#define UNIX_PARENT_DIRECTORY_STR		"../"

#define MAX_PATH 			512
#define MAX_MAC_FILENAME	31
#undef MAXPATHLEN
#define MAXPATHLEN			MAX_PATH


// Alias a few names
PR_EXTERN(char*) PR_GetEnv(const char *var);
#define getenv	PR_GetEnv
#define putenv	_MD_PutEnv

#if defined(MAC_NSPR_STANDALONE)
typedef unsigned char (*MemoryCacheFlusherProc)(size_t size);
typedef void (*PreAllocationHookProc)(void);

extern char *strdup(const char *source);

extern void InstallPreAllocationHook(PreAllocationHookProc newHook);
extern void InstallMemoryCacheFlusher(MemoryCacheFlusherProc newFlusher);
#endif

extern char *PR_GetDLLSearchPath(void);

#if defined(MAC_NSPR_STANDALONE)
extern int strcmp(const char *str1, const char *str2);
extern int strcasecmp(const char *str1, const char *str2);
#endif

extern void MapFullToPartialMacFile(char *);
extern char *MapPartialToFullMacFile(const char *);

extern void ResetTimer(void);
extern void PR_PeriodicIdle(void);
extern void ActivateTimer(void);
extern void DeactivateTimer(void);
extern void PR_InitMemory(void);

extern struct hostent *gethostbyaddr(const void *addr, int addrlen, int type);

extern short GetVolumeRefNumFromName(const char *);

#include <stdio.h>			// Needed to get FILE typedef
extern FILE *_OS_FOPEN(const char *filename, const char *mode);
//
//	Macintosh only private parts.
//

#define	dprintTrace			";dprintf;doTrace"
#define	dprintNoTrace		";dprintf"
extern void dprintf(const char *format, ...);


// Entry into the memory system's cache flushing
#if defined(MAC_NSPR_STANDALONE)
extern PRUint8 CallCacheFlushers(size_t blockSize);
#endif

enum {
	kPrivateNSPREventType = 13
};

#if defined(MAC_NSPR_STANDALONE)
extern void* reallocSmaller(void* block, size_t newSize);
#endif


/*
** PR_GetSystemInfo related definitions
*/
#define _PR_SI_SYSNAME          "Mac OS"
#define _PR_SI_ARCHITECTURE     "PowerPC"

/*
 * Memory-mapped files
 */

struct _MDFileMap {
    PRInt8 unused;
};

extern PRStatus _MD_CreateFileMap(struct PRFileMap *fmap, PRInt64 size);
#define _MD_CREATE_FILE_MAP _MD_CreateFileMap

extern void * _MD_MemMap(struct PRFileMap *fmap, PRInt64 offset,
        PRUint32 len);
#define _MD_MEM_MAP _MD_MemMap

extern PRStatus _MD_MemUnmap(void *addr, PRUint32 size);
#define _MD_MEM_UNMAP _MD_MemUnmap

extern PRStatus _MD_CloseFileMap(struct PRFileMap *fmap);
#define _MD_CLOSE_FILE_MAP _MD_CloseFileMap

extern void SetLogFileTypeCreator(const char *logFile);
extern int _MD_mac_get_nonblocking_connect_error(PRInt32 osfd);

#endif /* prmacos_h___ */
