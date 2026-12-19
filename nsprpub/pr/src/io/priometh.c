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

#include "primpl.h"

/*
 * Invalid methods, one per PRIOMethods slot type, for method tables
 * whose descriptor type does not support that operation.
 */

PRInt32 PR_CALLBACK _PR_InvalidSeek(PRFileDesc *fd, PRInt32 offset, PRSeekWhence how)
{
    (void)fd;
    (void)offset;
    (void)how;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return -1;
}

PRInt64 PR_CALLBACK _PR_InvalidSeek64(PRFileDesc *fd, PRInt64 offset, PRSeekWhence how)
{
    PRInt64 rv = LL_INIT( 0xffffffff, 0xffffffff );
    (void)fd;
    (void)offset;
    (void)how;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return rv;
}

PRStatus PR_CALLBACK _PR_InvalidFileInfo(PRFileDesc *fd, PRFileInfo *info)
{
    (void)fd;
    (void)info;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return PR_FAILURE;
}

PRStatus PR_CALLBACK _PR_InvalidFileInfo64(PRFileDesc *fd, PRFileInfo64 *info)
{
    (void)fd;
    (void)info;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return PR_FAILURE;
}

PRInt32 PR_CALLBACK _PR_InvalidWritev(PRFileDesc *fd, PRIOVec *iov, PRInt32 size, PRIntervalTime timeout)
{
    (void)fd;
    (void)iov;
    (void)size;
    (void)timeout;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return -1;
}

PRStatus PR_CALLBACK _PR_InvalidConnect(PRFileDesc *fd, const PRNetAddr *addr, PRIntervalTime timeout)
{
    (void)fd;
    (void)addr;
    (void)timeout;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return PR_FAILURE;
}

PRFileDesc *PR_CALLBACK _PR_InvalidAccept(PRFileDesc *fd, PRNetAddr *addr, PRIntervalTime timeout)
{
    (void)fd;
    (void)addr;
    (void)timeout;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return NULL;
}

PRStatus PR_CALLBACK _PR_InvalidBind(PRFileDesc *fd, const PRNetAddr *addr)
{
    (void)fd;
    (void)addr;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return PR_FAILURE;
}

PRStatus PR_CALLBACK _PR_InvalidListen(PRFileDesc *fd, PRIntn backlog)
{
    (void)fd;
    (void)backlog;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return PR_FAILURE;
}

PRStatus PR_CALLBACK _PR_InvalidShutdown(PRFileDesc *fd, PRIntn how)
{
    (void)fd;
    (void)how;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return PR_FAILURE;
}

PRInt32 PR_CALLBACK _PR_InvalidRecv(PRFileDesc *fd, void *buf, PRInt32 amount, PRIntn flags, PRIntervalTime timeout)
{
    (void)fd;
    (void)buf;
    (void)amount;
    (void)flags;
    (void)timeout;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return -1;
}

PRInt32 PR_CALLBACK _PR_InvalidSend(PRFileDesc *fd, const void *buf, PRInt32 amount, PRIntn flags, PRIntervalTime timeout)
{
    (void)fd;
    (void)buf;
    (void)amount;
    (void)flags;
    (void)timeout;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return -1;
}

PRInt32 PR_CALLBACK _PR_InvalidRecvfrom(PRFileDesc *fd, void *buf, PRInt32 amount, PRIntn flags, PRNetAddr *addr, PRIntervalTime timeout)
{
    (void)fd;
    (void)buf;
    (void)amount;
    (void)flags;
    (void)addr;
    (void)timeout;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return -1;
}

PRInt32 PR_CALLBACK _PR_InvalidSendto(PRFileDesc *fd, const void *buf, PRInt32 amount, PRIntn flags, const PRNetAddr *addr, PRIntervalTime timeout)
{
    (void)fd;
    (void)buf;
    (void)amount;
    (void)flags;
    (void)addr;
    (void)timeout;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return -1;
}

PRInt32 PR_CALLBACK _PR_InvalidAcceptread(PRFileDesc *sd, PRFileDesc **nd, PRNetAddr **raddr, void *buf, PRInt32 amount, PRIntervalTime t)
{
    (void)sd;
    (void)nd;
    (void)raddr;
    (void)buf;
    (void)amount;
    (void)t;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return -1;
}

PRInt32 PR_CALLBACK _PR_InvalidTransmitfile(PRFileDesc *sd, PRFileDesc *fd, const void *headers, PRInt32 hlen, PRTransmitFileFlags flags, PRIntervalTime t)
{
    (void)sd;
    (void)fd;
    (void)headers;
    (void)hlen;
    (void)flags;
    (void)t;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return -1;
}

PRStatus PR_CALLBACK _PR_InvalidGetsockname(PRFileDesc *fd, PRNetAddr *addr)
{
    (void)fd;
    (void)addr;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return PR_FAILURE;
}

PRStatus PR_CALLBACK _PR_InvalidGetpeername(PRFileDesc *fd, PRNetAddr *addr)
{
    (void)fd;
    (void)addr;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return PR_FAILURE;
}

PRStatus PR_CALLBACK _PR_InvalidGetsockopt(PRFileDesc *fd, PRSockOption optname, void *optval, PRInt32 *optlen)
{
    (void)fd;
    (void)optname;
    (void)optval;
    (void)optlen;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return PR_FAILURE;
}

PRStatus PR_CALLBACK _PR_InvalidSetsockopt(PRFileDesc *fd, PRSockOption optname, const void *optval, PRInt32 optlen)
{
    (void)fd;
    (void)optname;
    (void)optval;
    (void)optlen;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return PR_FAILURE;
}

PRStatus PR_CALLBACK _PR_InvalidGetsocketoption(PRFileDesc *fd, PRSocketOptionData *data)
{
    (void)fd;
    (void)data;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return PR_FAILURE;
}

PRStatus PR_CALLBACK _PR_InvalidSetsocketoption(PRFileDesc *fd, const PRSocketOptionData *data)
{
    (void)fd;
    (void)data;
    PR_SetError(PR_INVALID_METHOD_ERROR, 0);
    return PR_FAILURE;
}

PR_IMPLEMENT(PRDescType) PR_GetDescType(PRFileDesc *file)
{
    return file->methods->file_type;
}

PR_IMPLEMENT(PRStatus) PR_Close(PRFileDesc *fd)
{
    return (fd->methods->close)(fd);
}

PR_IMPLEMENT(PRInt32) PR_Read(PRFileDesc *fd, void *buf, PRInt32 amount)
{
	return((fd->methods->read)(fd,buf,amount));
}

PR_IMPLEMENT(PRInt32) PR_Write(PRFileDesc *fd, const void *buf, PRInt32 amount)
{
	return((fd->methods->write)(fd,buf,amount));
}

PR_IMPLEMENT(PRInt32) PR_Seek(PRFileDesc *fd, PRInt32 offset, PRSeekWhence whence)
{
	return((fd->methods->seek)(fd, offset, whence));
}

PR_IMPLEMENT(PRInt64) PR_Seek64(PRFileDesc *fd, PRInt64 offset, PRSeekWhence whence)
{
	return((fd->methods->seek64)(fd, offset, whence));
}

PR_IMPLEMENT(PRInt32) PR_Available(PRFileDesc *fd)
{
	return((fd->methods->available)(fd));
}

PR_IMPLEMENT(PRInt64) PR_Available64(PRFileDesc *fd)
{
	return((fd->methods->available64)(fd));
}

PR_IMPLEMENT(PRStatus) PR_GetOpenFileInfo(PRFileDesc *fd, PRFileInfo *info)
{
	return((fd->methods->fileInfo)(fd, info));
}

PR_IMPLEMENT(PRStatus) PR_GetOpenFileInfo64(PRFileDesc *fd, PRFileInfo64 *info)
{
	return((fd->methods->fileInfo64)(fd, info));
}

PR_IMPLEMENT(PRStatus) PR_Sync(PRFileDesc *fd)
{
	return((fd->methods->fsync)(fd));
}

PR_IMPLEMENT(PRStatus) PR_Connect(
    PRFileDesc *fd, const PRNetAddr *addr, PRIntervalTime timeout)
{
	return((fd->methods->connect)(fd,addr,timeout));
}

PR_IMPLEMENT(PRFileDesc*) PR_Accept(PRFileDesc *fd, PRNetAddr *addr,
PRIntervalTime timeout)
{
	return((fd->methods->accept)(fd,addr,timeout));
}

PR_IMPLEMENT(PRStatus) PR_Bind(PRFileDesc *fd, const PRNetAddr *addr)
{
	return((fd->methods->bind)(fd,addr));
}

PR_IMPLEMENT(PRStatus) PR_Shutdown(PRFileDesc *fd, PRShutdownHow how)
{
	return((fd->methods->shutdown)(fd,how));
}

PR_IMPLEMENT(PRStatus) PR_Listen(PRFileDesc *fd, PRIntn backlog)
{
	return((fd->methods->listen)(fd,backlog));
}

PR_IMPLEMENT(PRInt32) PR_Recv(PRFileDesc *fd, void *buf, PRInt32 amount,
PRIntn flags, PRIntervalTime timeout)
{
	return((fd->methods->recv)(fd,buf,amount,flags,timeout));
}

PR_IMPLEMENT(PRInt32) PR_Send(PRFileDesc *fd, const void *buf, PRInt32 amount,
PRIntn flags, PRIntervalTime timeout)
{
	return((fd->methods->send)(fd,buf,amount,flags,timeout));
}

PR_IMPLEMENT(PRInt32) PR_Writev(PRFileDesc *fd, PRIOVec *iov,PRInt32 iov_size,
PRIntervalTime timeout)
{
    if (iov_size > PR_MAX_IOVECTOR_SIZE)
    {
        PR_SetError(PR_BUFFER_OVERFLOW_ERROR, 0);
        return -1;
    }
	return((fd->methods->writev)(fd,iov,iov_size,timeout));
}

PR_IMPLEMENT(PRInt32) PR_RecvFrom(PRFileDesc *fd, void *buf, PRInt32 amount,
PRIntn flags, PRNetAddr *addr, PRIntervalTime timeout)
{
	return((fd->methods->recvfrom)(fd,buf,amount,flags,addr,timeout));
}

PR_IMPLEMENT(PRInt32) PR_SendTo(
    PRFileDesc *fd, const void *buf, PRInt32 amount,
    PRIntn flags, const PRNetAddr *addr, PRIntervalTime timeout)
{
	return((fd->methods->sendto)(fd,buf,amount,flags,addr,timeout));
}

PR_IMPLEMENT(PRInt32) PR_TransmitFile(
    PRFileDesc *sd, PRFileDesc *fd, const void *hdr, PRInt32 hlen,
    PRTransmitFileFlags flags, PRIntervalTime timeout)
{
	return((sd->methods->transmitfile)(sd,fd,hdr,hlen,flags,timeout));
}

PR_IMPLEMENT(PRInt32) PR_AcceptRead(
    PRFileDesc *sd, PRFileDesc **nd, PRNetAddr **raddr,
    void *buf, PRInt32 amount, PRIntervalTime timeout)
{
	return((sd->methods->acceptread)(sd, nd, raddr, buf, amount,timeout));
}

PR_IMPLEMENT(PRStatus) PR_GetSockName(PRFileDesc *fd, PRNetAddr *addr)
{
	return((fd->methods->getsockname)(fd,addr));
}

PR_IMPLEMENT(PRStatus) PR_GetPeerName(PRFileDesc *fd, PRNetAddr *addr)
{
	return((fd->methods->getpeername)(fd,addr));
}

PR_IMPLEMENT(PRStatus) PR_GetSockOpt(
    PRFileDesc *fd, PRSockOption optname, void* optval, PRInt32* optlen)
{
#if defined(DEBUG)
    static PRBool warn = PR_TRUE;
    if (warn) warn = _PR_Obsolete("PR_GetSockOpt()", "PR_GetSocketOption()");
#endif
	return((fd->methods->getsockopt)(fd, optname, optval, optlen));
}

PR_IMPLEMENT(PRStatus) PR_SetSockOpt(
    PRFileDesc *fd, PRSockOption optname, const void* optval, PRInt32 optlen)
{
#if defined(DEBUG)
    static PRBool warn = PR_TRUE;
    if (warn) warn = _PR_Obsolete("PR_SetSockOpt()", "PR_SetSocketOption()");
#endif
	return((fd->methods->setsockopt)(fd, optname, optval, optlen));
}

PR_IMPLEMENT(PRStatus) PR_GetSocketOption(
    PRFileDesc *fd, PRSocketOptionData *data)
{
	return((fd->methods->getsocketoption)(fd, data));
}

PR_IMPLEMENT(PRStatus) PR_SetSocketOption(
    PRFileDesc *fd, const PRSocketOptionData *data)
{
	return((fd->methods->setsocketoption)(fd, data));
}

/* priometh.c */
