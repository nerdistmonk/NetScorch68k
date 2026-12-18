/* -*- Mode: C; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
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

/* Decodes the gzip and deflate content codings with zlib. Rewritten for
 * NetScorch; only the stream plumbing follows the 1998 converter.
 *
 * gzip is inflated with zlib's own header handling, and further gzip
 * members are decoded in turn (RFC 1952 allows several). "deflate" should
 * be zlib-wrapped (RFC 9110), but some servers send raw deflate, so the
 * first two bytes decide which. Damaged data aborts the load with an
 * error; data that stops short just ends the page, as an uncompressed page
 * cut off would.
 */
#include "xp.h"
#include "plstr.h"
#include "prmem.h"
#include "netutils.h"
#include "mkselect.h"
#include "mktcp.h"
#include "mkgeturl.h"
#include "mkstream.h"
#include "cvunzip.h"
#include "zlib.h"

#ifdef MOZILLA_CLIENT

extern int MK_OUT_OF_MEMORY;
extern int MK_BAD_GZIP_HEADER;

typedef enum {
	UNZIP_HEAD,	/* collecting the two bytes that say what comes next */
	UNZIP_BODY,	/* inflating */
	UNZIP_DONE	/* finished; anything after is ignored */
} UnZipState;

typedef struct _DataObject {
	NET_StreamClass *next_stream;
	URL_Struct *URL_s;
	z_stream z;
	PRBool z_ready;
	PRBool gzip;
	UnZipState state;
	unsigned char head[2];
	int head_len;
	unsigned char *out_buf;
	uint32 out_buf_size;
} DataObject;

PRIVATE void
net_unzip_free(DataObject *obj)
{
	if(obj->z_ready)
		inflateEnd(&obj->z);
	PR_FREEIF(obj->out_buf);
	PR_FREEIF(obj->next_stream);
	PR_Free(obj);
}

PRIVATE int
net_unzip_error(DataObject *obj, int status)
{
	PR_FREEIF(obj->URL_s->error_msg);
	obj->URL_s->error_msg = NET_ExplainErrorDetails(status);
	return status;
}

/* Inflates the *len bytes at *p and passes the output on, until the input
 * runs out or a stream ends; *p and *len are left at what wasn't used.
 */
PRIVATE int
net_unzip_inflate(DataObject *obj, const unsigned char **p, uint32 *len)
{
	int err, status;
	uint32 n;

	obj->z.next_in = (Bytef *)*p;
	obj->z.avail_in = *len;
	do
	  {
		obj->z.next_out = obj->out_buf;
		obj->z.avail_out = obj->out_buf_size;
		err = inflate(&obj->z, Z_NO_FLUSH);
		n = obj->out_buf_size - obj->z.avail_out;
		if(n > 0)
		  {
			status = (*obj->next_stream->put_block)(obj->next_stream,
						(const char *)obj->out_buf, n);
			if(status < 0)
				return status;
		  }
	  }
	while(err == Z_OK && obj->z.avail_out == 0);

	*p = obj->z.next_in;
	*len = obj->z.avail_in;

	if(err == Z_STREAM_END)
	  {
		obj->state = obj->gzip ? UNZIP_HEAD : UNZIP_DONE;
		obj->head_len = 0;
		return 1;
	  }
	/* Z_BUF_ERROR only means no progress was possible */
	if(err == Z_OK || err == Z_BUF_ERROR)
		return 1;
	if(err == Z_MEM_ERROR)
		return net_unzip_error(obj, MK_OUT_OF_MEMORY);
	TRACEMSG(("UnZip: inflate error %d (%s)", err,
			  obj->z.msg ? obj->z.msg : ""));
	return net_unzip_error(obj, MK_BAD_GZIP_HEADER);
}

/* Starts a stream from the two bytes in head: another gzip member, or the
 * first deflate stream, zlib-wrapped or raw.
 */
PRIVATE int
net_unzip_start(DataObject *obj)
{
	const unsigned char *h = obj->head;
	uint32 len = 2;
	int bits;

	if(obj->gzip)
	  {
		if(h[0] != 0x1f || h[1] != 0x8b)
		  {
			obj->state = UNZIP_DONE;  /* trailing junk */
			return 1;
		  }
		bits = 15 + 16;
	  }
	else if((h[0] & 0x0f) == Z_DEFLATED && (h[0] >> 4) <= 7
			&& ((h[0] << 8) | h[1]) % 31 == 0)
		bits = 15;
	else
		bits = -15;

	if(inflateReset2(&obj->z, bits) != Z_OK)
		return net_unzip_error(obj, MK_BAD_GZIP_HEADER);
	obj->state = UNZIP_BODY;
	return net_unzip_inflate(obj, &h, &len);
}

PRIVATE int
net_UnZipWrite (NET_StreamClass *stream, const char *s, int32 l)
{
	DataObject *obj = stream->data_object;
	const unsigned char *p = (const unsigned char *)s;
	uint32 len = l;
	int status = 1;

	while(len > 0 && status >= 0)
	  {
		switch(obj->state)
		  {
		  case UNZIP_HEAD:
			obj->head[obj->head_len++] = *p++;
			len--;
			if(obj->head_len == 2)
				status = net_unzip_start(obj);
			break;
		  case UNZIP_BODY:
			status = net_unzip_inflate(obj, &p, &len);
			break;
		  case UNZIP_DONE:
			return 1;
		  }
	  }
	return status;
}

PRIVATE unsigned int
net_UnZipWriteReady (NET_StreamClass *stream)
{
	DataObject *obj = stream->data_object;
	return (*obj->next_stream->is_write_ready)(obj->next_stream);
}

PRIVATE void
net_UnZipComplete (NET_StreamClass *stream)
{
	DataObject *obj = stream->data_object;

	(*obj->next_stream->complete)(obj->next_stream);
	net_unzip_free(obj);
}

PRIVATE void
net_UnZipAbort (NET_StreamClass *stream, int status)
{
	DataObject *obj = stream->data_object;

	(*obj->next_stream->abort)(obj->next_stream, status);
	net_unzip_free(obj);
}

PUBLIC NET_StreamClass * 
NET_UnZipConverter (int         format_out,
                         void       *data_obj,
                         URL_Struct *URL_s,
                         MWContext  *window_id)
{
	DataObject *obj;
	NET_StreamClass *stream;
	char *encoding = (char *)data_obj;

	TRACEMSG(("Setting up unzip stream. Have URL: %s\n", URL_s->address));

	stream = PR_NEWZAP(NET_StreamClass);
	if(stream == NULL)
		return NULL;
	obj = PR_NEWZAP(DataObject);
	if(obj == NULL)
	  {
		PR_Free(stream);
		return NULL;
	  }

	obj->URL_s = URL_s;
	obj->gzip = PL_strcasecmp(encoding, ENCODING_DEFLATE)
				&& PL_strcasecmp(encoding, ENCODING_DEFLATE2);
	/* gzip goes straight to inflate, which reads the gzip header itself
	 * (and a zlib one, from servers that mislabel it) */
	obj->state = obj->gzip ? UNZIP_BODY : UNZIP_HEAD;
	obj->out_buf_size = NET_Socket_Buffer_Size;
	obj->out_buf = PR_Malloc(obj->out_buf_size);
	if(obj->out_buf == NULL || inflateInit2(&obj->z, 15 + 32) != Z_OK)
	  {
		net_unzip_free(obj);
		PR_Free(stream);
		return NULL;
	  }
	obj->z_ready = PR_TRUE;

	stream->name           = "UnZip";
	stream->complete       = net_UnZipComplete;
	stream->abort          = net_UnZipAbort;
	stream->put_block      = net_UnZipWrite;
	stream->is_write_ready = net_UnZipWriteReady;
	stream->data_object    = obj;
	stream->window_id      = window_id;

	/* build the next stream for the decoded data */
	PR_FREEIF(URL_s->content_encoding);
	URL_s->content_encoding = NULL;
	obj->next_stream = NET_StreamBuilder(format_out, URL_s, window_id);
	if(obj->next_stream == NULL)
	  {
		net_unzip_free(obj);
		PR_Free(stream);
		return NULL;
	  }

	TRACEMSG(("Returning stream from NET_UnZipConverter\n"));
	return stream;
}

#endif /* MOZILLA_CLIENT */
