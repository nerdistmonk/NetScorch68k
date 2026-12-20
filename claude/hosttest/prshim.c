/* The parts of NSPR netlib calls, over POSIX, for the host harness.
 *
 * The Mac build runs the real 1998 NSPR over Open Transport
 * (nsprpub/pr/src/md/mac); this keeps the same contract netlib relies on:
 * nonblocking sockets, PR_Connect repeated until PR_IS_CONNECTED_ERROR,
 * PR_WOULD_BLOCK_ERROR from reads and writes that would wait, and PR_Poll
 * flags (which are poll(2)'s on XP_UNIX). Threads and monitors are no-ops,
 * as netlib runs on one thread. Set NETHOST_LOG=1 for NSPR log output.
 */
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/utsname.h>
#include "nspr.h"

struct PRFilePrivate {
	int fd;
};

static PRErrorCode last_error;
static PRInt32 last_os_error;

static PRErrorCode map_errno(int e)
{
	last_os_error = e;
	switch (e) {
	case EAGAIN:
		return PR_WOULD_BLOCK_ERROR;
	case EINPROGRESS:
	case EALREADY:
		return PR_IN_PROGRESS_ERROR;
	case EISCONN:
		return PR_IS_CONNECTED_ERROR;
	case ECONNREFUSED:
		return PR_CONNECT_REFUSED_ERROR;
	case ECONNRESET:
		return PR_CONNECT_RESET_ERROR;
	case ENOTCONN:
		return PR_NOT_CONNECTED_ERROR;
	case EPIPE:
		return PR_PIPE_ERROR;
	case ETIMEDOUT:
		return PR_CONNECT_TIMEOUT_ERROR;
	case ENETUNREACH:
	case EHOSTUNREACH:	/* 1998 NSPR has no host-unreachable code */
		return PR_NETWORK_UNREACHABLE_ERROR;
	case EBADF:
		return PR_BAD_DESCRIPTOR_ERROR;
	case ENOMEM:
		return PR_OUT_OF_MEMORY_ERROR;
	default:
		return PR_UNKNOWN_ERROR;
	}
}

static PRStatus fail(PRErrorCode code)
{
	last_error = code;
	return PR_FAILURE;
}

PR_IMPLEMENT(PRErrorCode) PR_GetError(void)
{
	return last_error;
}

PR_IMPLEMENT(PRInt32) PR_GetOSError(void)
{
	return last_os_error;
}

PR_IMPLEMENT(void) PR_Init(PRThreadType type, PRThreadPriority priority,
			   PRUintn maxPTDs)
{
	(void)type;
	(void)priority;
	(void)maxPTDs;
	signal(SIGPIPE, SIG_IGN);
}

/* Memory */

PR_IMPLEMENT(void *) PR_Malloc(PRUint32 size)
{
	return malloc(size ? size : 1);
}

PR_IMPLEMENT(void *) PR_Calloc(PRUint32 nelem, PRUint32 elsize)
{
	return calloc(nelem ? nelem : 1, elsize ? elsize : 1);
}

PR_IMPLEMENT(void *) PR_Realloc(void *ptr, PRUint32 size)
{
	return realloc(ptr, size ? size : 1);
}

PR_IMPLEMENT(void) PR_Free(void *ptr)
{
	free(ptr);
}

/* Time: intervals are milliseconds. */

PR_IMPLEMENT(PRIntervalTime) PR_IntervalNow(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (PRIntervalTime)((PRUint64)ts.tv_sec * 1000 +
				(PRUint64)ts.tv_nsec / 1000000);
}

PR_IMPLEMENT(PRUint32) PR_IntervalToMilliseconds(PRIntervalTime ticks)
{
	return ticks;
}

PR_IMPLEMENT(PRIntervalTime) PR_MillisecondsToInterval(PRUint32 milli)
{
	return milli;
}

PR_IMPLEMENT(PRStatus) PR_Sleep(PRIntervalTime ticks)
{
	usleep((useconds_t)ticks * 1000);
	return PR_SUCCESS;
}

/* Threads and monitors: one thread, so they do nothing. */

static int the_thread, the_monitor;

PR_IMPLEMENT(PRThread *) PR_GetCurrentThread(void)
{
	return (PRThread *)&the_thread;
}

PR_IMPLEMENT(PRMonitor *) PR_NewNamedMonitor(const char *name)
{
	(void)name;
	return (PRMonitor *)&the_monitor;
}

PR_IMPLEMENT(void) PR_EnterMonitor(PRMonitor *mon)
{
	(void)mon;
}

PR_IMPLEMENT(PRStatus) PR_ExitMonitor(PRMonitor *mon)
{
	(void)mon;
	return PR_SUCCESS;
}

PR_IMPLEMENT(PRStatus) PR_Wait(PRMonitor *mon, PRIntervalTime ticks)
{
	(void)mon;
	(void)ticks;
	return PR_SUCCESS;
}

PR_IMPLEMENT(PRStatus) PR_Notify(PRMonitor *mon)
{
	(void)mon;
	return PR_SUCCESS;
}

/* Logging and assertions */

PR_IMPLEMENT(PRLogModuleInfo *) PR_NewLogModule(const char *name)
{
	PRLogModuleInfo *m = calloc(1, sizeof *m);

	if (m) {
		m->name = name;
		m->level = getenv("NETHOST_LOG") ? PR_LOG_DEBUG : PR_LOG_NONE;
	}
	return m;
}

PR_IMPLEMENT(void) PR_LogPrint(const char *fmt, ...)
{
	va_list ap;

	if (!fmt)
		return;
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	if (*fmt && fmt[strlen(fmt) - 1] != '\n')
		fputc('\n', stderr);
}

PR_IMPLEMENT(void) PR_Assert(const char *s, const char *file, PRIntn ln)
{
	fprintf(stderr, "assertion failed: %s, %s:%d\n", s, file, (int)ln);
	abort();
}

/* System */

PR_IMPLEMENT(PRStatus) PR_GetSystemInfo(PRSysInfo cmd, char *buf,
					PRUint32 buflen)
{
	struct utsname u;
	const char *s;

	if (!buflen || uname(&u) < 0)
		return fail(PR_UNKNOWN_ERROR);
	switch (cmd) {
	case PR_SI_HOSTNAME:
		s = u.nodename;
		break;
	case PR_SI_SYSNAME:
		s = u.sysname;
		break;
	case PR_SI_RELEASE:
		s = u.release;
		break;
	default:
		s = u.machine;
		break;
	}
	snprintf(buf, buflen, "%s", s);
	return PR_SUCCESS;
}

/* Addresses and names */

PR_IMPLEMENT(PRUint16) PR_htons(PRUint16 n)
{
	return htons(n);
}

PR_IMPLEMENT(PRUint16) PR_ntohs(PRUint16 n)
{
	return ntohs(n);
}

PR_IMPLEMENT(PRStatus) PR_InitializeNetAddr(PRNetAddrValue val,
					    PRUint16 port, PRNetAddr *addr)
{
	addr->inet.family = AF_INET;
	addr->inet.port = htons(port);
	if (val == PR_IpAddrAny)
		addr->inet.ip = htonl(INADDR_ANY);
	else if (val == PR_IpAddrLoopback)
		addr->inet.ip = htonl(INADDR_LOOPBACK);
	return PR_SUCCESS;
}

PR_IMPLEMENT(PRStatus) PR_StringToNetAddr(const char *string,
					  PRNetAddr *addr)
{
	struct in_addr in;

	if (inet_pton(AF_INET, string, &in) != 1)
		return fail(PR_INVALID_ARGUMENT_ERROR);
	addr->inet.family = AF_INET;
	addr->inet.ip = in.s_addr;
	return PR_SUCCESS;
}

PR_IMPLEMENT(PRStatus) PR_NetAddrToString(const PRNetAddr *addr,
					  char *string, PRUint32 size)
{
	struct in_addr in;

	in.s_addr = addr->inet.ip;
	if (!inet_ntop(AF_INET, &in, string, size))
		return fail(PR_INVALID_ARGUMENT_ERROR);
	return PR_SUCCESS;
}

/* Lays the entry out in buf: the address list, the address, the name. */
PR_IMPLEMENT(PRStatus) PR_GetHostByName(const char *hostname, char *buf,
					PRIntn bufsize, PRHostEnt *hostentry)
{
	struct addrinfo hints, *res;
	char **list = (char **)buf;
	char *addr = buf + 3 * sizeof(char *);
	char *name = addr + 4;
	size_t need = 3 * sizeof(char *) + 4 + strlen(hostname) + 1;

	if (bufsize < 0 || (size_t)bufsize < need)
		return fail(PR_INSUFFICIENT_RESOURCES_ERROR);
	memset(&hints, 0, sizeof hints);
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	if (getaddrinfo(hostname, NULL, &hints, &res) != 0 || !res)
		return fail(PR_DIRECTORY_LOOKUP_ERROR);
	memcpy(addr, &((struct sockaddr_in *)res->ai_addr)->sin_addr, 4);
	freeaddrinfo(res);
	strcpy(name, hostname);
	list[0] = addr;
	list[1] = NULL;
	list[2] = NULL;
	hostentry->h_name = name;
	hostentry->h_aliases = &list[2];
	hostentry->h_addrtype = AF_INET;
	hostentry->h_length = 4;
	hostentry->h_addr_list = list;
	return PR_SUCCESS;
}

/* Sockets
 *
 * As in NSPR, a socket is a stack of layers (the TLS layer goes on top of
 * the TCP one) and PR_Read, PR_Write and PR_Close go through the top
 * layer's methods; the TCP layer is at the bottom. Built with
 * NETHOST_STRESS, the TCP layer moves at most a few bytes a call and says
 * every third call would block, to shake out code that assumes whole
 * reads and writes.
 */

static PRDescIdentity next_identity = 1;

static int osfd(const PRFileDesc *fd)
{
	while (fd->lower)
		fd = fd->lower;
	return fd->secret->fd;
}

#ifdef NETHOST_STRESS
/* How much of amount this call may move; 0 means it would block. */
static PRInt32 stress(PRInt32 amount)
{
	static unsigned calls;

	calls++;
	if (calls % 3 == 0)
		return 0;
	return amount < (PRInt32)(calls % 7 + 1) ? amount
						 : (PRInt32)(calls % 7 + 1);
}
#endif

static PRStatus PR_CALLBACK sock_close(PRFileDesc *fd)
{
	close(fd->secret->fd);
	free(fd->secret);
	free(fd);
	return PR_SUCCESS;
}

static PRInt32 PR_CALLBACK sock_read(PRFileDesc *fd, void *buf,
				     PRInt32 amount)
{
	ssize_t n;

#ifdef NETHOST_STRESS
	if (amount > 0 && !(amount = stress(amount))) {
		fail(PR_WOULD_BLOCK_ERROR);
		return -1;
	}
#endif
	n = recv(fd->secret->fd, buf, (size_t)amount, 0);
	if (n < 0) {
		fail(map_errno(errno));
		return -1;
	}
	return (PRInt32)n;
}

static PRInt32 PR_CALLBACK sock_write(PRFileDesc *fd, const void *buf,
				      PRInt32 amount)
{
	ssize_t n;

#ifdef NETHOST_STRESS
	if (amount > 0 && !(amount = stress(amount))) {
		fail(PR_WOULD_BLOCK_ERROR);
		return -1;
	}
#endif
	n = send(fd->secret->fd, buf, (size_t)amount, MSG_NOSIGNAL);
	if (n < 0) {
		fail(map_errno(errno));
		return -1;
	}
	return (PRInt32)n;
}

static const PRIOMethods tcp_methods = {
	.file_type = PR_DESC_SOCKET_TCP, .close = sock_close,
	.read = sock_read, .write = sock_write
};

/* What a layer that doesn't override a method gets; only the methods
 * netlib calls are needed. */
static PRStatus PR_CALLBACK def_close(PRFileDesc *fd)
{
	PRFileDesc *lower = fd->lower;
	PRStatus rv;

	fd->lower = NULL;
	lower->higher = NULL;
	rv = lower->methods->close(lower);
	fd->dtor(fd);
	return rv;
}

static PRInt32 PR_CALLBACK def_read(PRFileDesc *fd, void *buf,
				    PRInt32 amount)
{
	return fd->lower->methods->read(fd->lower, buf, amount);
}

static PRInt32 PR_CALLBACK def_write(PRFileDesc *fd, const void *buf,
				     PRInt32 amount)
{
	return fd->lower->methods->write(fd->lower, buf, amount);
}

static const PRIOMethods layer_methods = {
	.file_type = PR_DESC_LAYERED, .close = def_close,
	.read = def_read, .write = def_write
};

static void PR_CALLBACK layer_dtor(PRFileDesc *fd)
{
	free(fd);
}

PR_IMPLEMENT(const PRIOMethods *) PR_GetDefaultIOMethods(void)
{
	return &layer_methods;
}

PR_IMPLEMENT(PRDescIdentity) PR_GetUniqueIdentity(const char *layer_name)
{
	(void)layer_name;
	return next_identity++;
}

PR_IMPLEMENT(PRDescIdentity) PR_GetLayersIdentity(PRFileDesc *fd)
{
	return fd->identity;
}

PR_IMPLEMENT(PRFileDesc *) PR_CreateIOLayerStub(PRDescIdentity ident,
						const PRIOMethods *methods)
{
	PRFileDesc *fd = calloc(1, sizeof *fd);

	if (!fd) {
		fail(PR_OUT_OF_MEMORY_ERROR);
		return NULL;
	}
	fd->methods = methods;
	fd->dtor = layer_dtor;
	fd->identity = ident;
	return fd;
}

/* Only onto the top, which is all netlib does: as NSPR's, the stack's
 * PRFileDesc becomes the new layer, so pointers to it stay good. */
PR_IMPLEMENT(PRStatus) PR_PushIOLayer(PRFileDesc *stack, PRDescIdentity id,
				      PRFileDesc *fd)
{
	PRFileDesc copy;

	if (!stack || !fd || id != PR_TOP_IO_LAYER)
		return fail(PR_INVALID_ARGUMENT_ERROR);
	copy = *stack;
	*stack = *fd;
	*fd = copy;
	if (fd->lower)
		fd->lower->higher = fd;
	fd->higher = stack;
	stack->lower = fd;
	stack->higher = NULL;
	return PR_SUCCESS;
}

PR_IMPLEMENT(PRFileDesc *) PR_NewTCPSocket(void)
{
	PRFileDesc *f = calloc(1, sizeof *f);
	PRFilePrivate *p = calloc(1, sizeof *p);
	int fd = socket(AF_INET, SOCK_STREAM, 0);

	if (!f || !p || fd < 0) {
		free(f);
		free(p);
		if (fd >= 0)
			close(fd);
		fail(fd < 0 ? map_errno(errno) : PR_OUT_OF_MEMORY_ERROR);
		return NULL;
	}
	p->fd = fd;
	f->secret = p;
	f->methods = &tcp_methods;
	f->identity = PR_NSPR_IO_LAYER;
	return f;
}

PR_IMPLEMENT(PRStatus) PR_Close(PRFileDesc *fd)
{
	if (!fd)
		return fail(PR_BAD_DESCRIPTOR_ERROR);
	return fd->methods->close(fd);
}

PR_IMPLEMENT(PRStatus) PR_SetSocketOption(PRFileDesc *fd,
					  const PRSocketOptionData *data)
{
	int s = osfd(fd), on, flags;
	struct linger l;

	switch (data->option) {
	case PR_SockOpt_Nonblocking:
		flags = fcntl(s, F_GETFL);
		if (flags < 0)
			return fail(map_errno(errno));
		flags = data->value.non_blocking ? flags | O_NONBLOCK
						 : flags & ~O_NONBLOCK;
		if (fcntl(s, F_SETFL, flags) < 0)
			return fail(map_errno(errno));
		return PR_SUCCESS;
	case PR_SockOpt_NoDelay:
		on = data->value.no_delay ? 1 : 0;
		setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
		return PR_SUCCESS;
	case PR_SockOpt_Keepalive:
		on = data->value.keep_alive ? 1 : 0;
		setsockopt(s, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof on);
		return PR_SUCCESS;
	case PR_SockOpt_Linger:
		l.l_onoff = data->value.linger.polarity ? 1 : 0;
		l.l_linger = (int)(data->value.linger.linger / 1000);
		setsockopt(s, SOL_SOCKET, SO_LINGER, &l, sizeof l);
		return PR_SUCCESS;
	default:
		return PR_SUCCESS;
	}
}

PR_IMPLEMENT(PRStatus) PR_Connect(PRFileDesc *fd, const PRNetAddr *addr,
				  PRIntervalTime timeout)
{
	struct sockaddr_in sin;

	(void)timeout;
	memset(&sin, 0, sizeof sin);
	sin.sin_family = AF_INET;
	sin.sin_port = addr->inet.port;
	sin.sin_addr.s_addr = addr->inet.ip;
	if (connect(osfd(fd), (struct sockaddr *)&sin, sizeof sin) < 0)
		return fail(map_errno(errno));
	return PR_SUCCESS;
}

PR_IMPLEMENT(PRStatus) PR_GetConnectStatus(const PRPollDesc *pd)
{
	int err = 0;
	socklen_t len = sizeof err;

	if (!(pd->out_flags & (PR_POLL_WRITE | PR_POLL_EXCEPT | PR_POLL_ERR)))
		return fail(PR_IN_PROGRESS_ERROR);
	if (getsockopt(osfd(pd->fd), SOL_SOCKET, SO_ERROR, &err, &len) < 0)
		return fail(map_errno(errno));
	if (err)
		return fail(map_errno(err));
	return PR_SUCCESS;
}

PR_IMPLEMENT(PRInt32) PR_Read(PRFileDesc *fd, void *buf, PRInt32 amount)
{
	return fd->methods->read(fd, buf, amount);
}

PR_IMPLEMENT(PRInt32) PR_Write(PRFileDesc *fd, const void *buf,
			       PRInt32 amount)
{
	return fd->methods->write(fd, buf, amount);
}

PR_IMPLEMENT(PRInt32) PR_Poll(PRPollDesc *pds, PRIntn npds,
			      PRIntervalTime timeout)
{
	struct pollfd p[64];
	PRIntn i;
	int n;

	if (npds > 64) {
		fail(PR_INVALID_ARGUMENT_ERROR);
		return -1;
	}
	/* As NSPR's PR_Poll: a layer with a poll method (TLS, holding data
	 * it has already decrypted) can say it's ready without the socket
	 * being so. */
	n = 0;
	for (i = 0; i < npds; i++) {
		PRFileDesc *fd = pds[i].fd;
		PRInt16 out = 0;

		pds[i].out_flags = 0;
		if (fd && pds[i].in_flags && fd->methods->poll &&
		    (fd->methods->poll(fd, pds[i].in_flags, &out) & out)) {
			pds[i].out_flags = out;
			n++;
		}
	}
	if (n)
		return n;
	for (i = 0; i < npds; i++) {
		p[i].fd = pds[i].fd ? osfd(pds[i].fd) : -1;
		p[i].events = pds[i].in_flags;
		p[i].revents = 0;
	}
	n = poll(p, (nfds_t)npds, timeout == PR_INTERVAL_NO_TIMEOUT ? -1
						   : (int)timeout);
	if (n < 0) {
		fail(map_errno(errno));
		return -1;
	}
	/* As the Mac's _MD_poll (macsockotpt.c): only the flags asked for. A
	 * reset can come back as POLLERR alone, which netlib doesn't look
	 * for ("couldn't find the active socket"); the Mac reports a dropped
	 * connection as readable, so the read finds the error. */
	n = 0;
	for (i = 0; i < npds; i++) {
		short r = p[i].revents, in = pds[i].in_flags, out = 0;

		if (r & (POLLERR | POLLHUP | POLLNVAL))
			r |= POLLIN | POLLOUT;
		if ((in & PR_POLL_READ) && (r & POLLIN))
			out |= PR_POLL_READ;
		if ((in & PR_POLL_WRITE) && (r & POLLOUT))
			out |= PR_POLL_WRITE;
		if ((in & PR_POLL_EXCEPT) && (r & POLLPRI))
			out |= PR_POLL_EXCEPT;
		pds[i].out_flags = out;
		if (out)
			n++;
	}
	return n;
}

PR_IMPLEMENT(void) PR_SetError(PRErrorCode code, PRInt32 osErr)
{
	last_error = code;
	last_os_error = osErr;
}
