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
/*	net_junk.c	*/

/*#include "intlpriv.h"*/
#include "xp.h"
#include "intl_csi.h"
#include "libi18n.h"
#include "net_junk.h"
#include "libmocha.h"
#ifdef XP_MAC
#include "macroman.h"
#endif


MODULE_PRIVATE int16	PeekMetaCharsetTag (char *, uint32);
MODULE_PRIVATE int16	DetectUCS2 (CCCDataObject, unsigned char *, int32);

typedef struct {
	Stream *current_stream;
	Stream *next_stream;
	CCCDataObject obj;
	char *held;		/* the page's start, until its encoding is known */
	int32 heldlen;
} NetStreamData;

/* How much of a page is looked at for its encoding, as in WHATWG's
 * prescan. */
#define NET_PRESCAN 1024

extern int MK_OUT_OF_MEMORY;

extern unsigned char *One2OneCCC(CCCDataObject,unsigned char *,int32);
PRIVATE int net_AutoCharCodeConv (NET_StreamClass *stream, const char *s, int32 l);
PRIVATE int net_1to1CCC (NET_StreamClass *stream, const unsigned char *s, int32 l);
PRIVATE int net_FlushHeld(NetStreamData *nsd);
PRIVATE int net_CharCodeConv(NET_StreamClass *stream,
	const unsigned char *buf, int32 bufsz);
PRIVATE int net_NoCharCodeConv(NET_StreamClass *stream, const char *s,
	int32 l);

PRIVATE void net_CvtCharCodeComplete (NET_StreamClass *stream)
{
	NetStreamData *nsd=stream->data_object;
	unsigned char *uncvtbuf;	

	(void) net_FlushHeld(nsd);
	uncvtbuf = INTL_GetCCCUncvtbuf(nsd->obj);

	/* pass downstream any uncoverted characters; UTF-8 cut short at
	 * the end is one U+FFFD, which Mac Roman shows as '?' */
	if (uncvtbuf[0] != '\0')
	{
		if (INTL_GetCCCFromCSID(nsd->obj) == CS_UTF8 &&
		    INTL_GetCCCToCSID(nsd->obj) == CS_MAC_ROMAN)
			(*nsd->next_stream->put_block)(nsd->next_stream, "?", 1);
		else
			(*nsd->next_stream->put_block)(nsd->next_stream,
			(const char *)uncvtbuf, strlen((char *)uncvtbuf));
	}

	(*nsd->next_stream->complete)(nsd->next_stream);

	XP_FREE(nsd->next_stream);
    XP_FREE(nsd->obj);
    XP_FREE(nsd);
    return;
}

PRIVATE void net_CvtCharCodeAbort (NET_StreamClass *stream, int status)
{
	NetStreamData *nsd=stream->data_object;	
	XP_FREEIF(nsd->held);
	(*nsd->next_stream->abort)(nsd->next_stream, status);

	XP_FREE(nsd->next_stream);
    XP_FREE(nsd->obj);
    XP_FREE(nsd);

    return;
}

PRIVATE int
net_CharCodeConv(	NET_StreamClass *stream,
					const unsigned char	*buf,	/* buffer for conversion	*/
					int32				bufsz)	/* buffer size in bytes		*/
{
	NetStreamData *nsd=stream->data_object;
	unsigned char	*tobuf;
	int				rv;
	CCCFunc cvtfunc;	

	cvtfunc = INTL_GetCCCCvtfunc(nsd->obj);

	tobuf = (unsigned char *)cvtfunc(nsd->obj, buf, bufsz);

	if (tobuf) {
		rv = (*nsd->next_stream->put_block) (nsd->next_stream,
						(const char *)tobuf, INTL_GetCCCLen(nsd->obj));
		if (tobuf != buf)
			XP_FREE(tobuf);
	    return(rv);
	} else {
		return(INTL_GetCCCRetval(nsd->obj));
	}
}

	/* Null Char Code Conversion module -- pass unconverted data downstream	*/
/* PRIVATE */ int
net_NoCharCodeConv (NET_StreamClass *stream, const char *s, int32 l)
{
	NetStreamData*nsd=stream->data_object;	
	return((*nsd->next_stream->put_block)(nsd->next_stream,s,l));
}

/* Converts a block with the converter installed in nsd->obj. */
PRIVATE int
net_ConvertBlock(NetStreamData *nsd, const char *s, int32 l)
{
	CCCFunc cvtfunc = INTL_GetCCCCvtfunc(nsd->obj);
	unsigned char *tobuf;
	int rv;

	if (cvtfunc == NULL)
		return((*nsd->next_stream->put_block)(nsd->next_stream,s,l));
	tobuf = (unsigned char *)cvtfunc(nsd->obj, (unsigned char *)s, l);
	if (!tobuf)
		return(INTL_GetCCCRetval(nsd->obj));
	rv = (*nsd->next_stream->put_block) (nsd->next_stream,
		(const char *)tobuf, INTL_GetCCCLen(nsd->obj));
	if (tobuf != (unsigned char*)s)
		XP_FREE(tobuf);
	return(rv);
}

/*
 * Picks the page's encoding from its start (a byte order mark, a META
 * charset, or UTF-8 that looks like it), installs the converter, and
 * sends the held bytes on through it.
 */
PRIVATE int
net_DecideCharset(NetStreamData *nsd, const char *s, int32 l)
{
	int16 doc_csid;

	doc_csid = DetectUCS2(nsd->obj, (unsigned char *)s, l);
	/* us-ascii is read as windows-1252, as WHATWG says, so it is
	 * converted like any other. */
	if (doc_csid == CS_DEFAULT)
		doc_csid = PeekMetaCharsetTag((char *)s, l);
#ifdef XP_MAC
	/* Unlabelled, but valid UTF-8 with some non-ASCII: most of
	 * today's web is UTF-8, and the default would garble it. */
	if (doc_csid == CS_DEFAULT &&
	    intl_looks_utf8((const unsigned char *)s, l))
		doc_csid = CS_UTF8;
#endif

	if (doc_csid != CS_DEFAULT)
	{
		(void) INTL_GetCharCodeConverter(doc_csid, 0, nsd->obj);
		INTL_CallCCCReportAutoDetect(nsd->obj, doc_csid);
	}
	else
		(void) INTL_GetCharCodeConverter(INTL_GetCCCDefaultCSID(nsd->obj),0,nsd->obj);

	nsd->current_stream->put_block = INTL_GetCCCCvtfunc(nsd->obj) ?
		(MKStreamWriteFunc) net_CharCodeConv :
		(MKStreamWriteFunc) net_NoCharCodeConv;
	return(net_ConvertBlock(nsd, s, l));
}

/* Sends on what net_AutoCharCodeConv still holds, if anything. */
PRIVATE int
net_FlushHeld(NetStreamData *nsd)
{
	char *held = nsd->held;
	int rv;

	if (!held)
		return(0);
	nsd->held = NULL;
	rv = net_DecideCharset(nsd, held, nsd->heldlen);
	XP_FREE(held);
	return(rv);
}

/*
 * The first put_block for a page whose encoding isn't known yet. As
 * WHATWG's prescan does, it holds the first NET_PRESCAN bytes (or all
 * of a shorter page) before deciding, so that a META charset further
 * than the first network read still counts.
 */
PRIVATE int
net_AutoCharCodeConv (NET_StreamClass *stream, const char *s, int32 l)
{
	NetStreamData*nsd=stream->data_object;
	char *grown;

	/*  Somehow NET_PlainTextConverter() put a "<plaintext>" in the
		first block. Try to bypass that block
		We need this so we can detect UCS2 for the NT UCS2 plantext
	*/
	if(!nsd->held && (l == 11) && (strncmp(s, "<plaintext>", 11)==0))
		return((*nsd->next_stream->put_block)(nsd->next_stream,s,l));

	if (l <= 0)
		return(1);
	grown = (char *)XP_REALLOC(nsd->held, nsd->heldlen + l);
	if (!grown)
		return(MK_OUT_OF_MEMORY);
	memcpy(grown + nsd->heldlen, s, l);
	nsd->held = grown;
	nsd->heldlen += l;
	if (nsd->heldlen < NET_PRESCAN)
		return(1);
	return(net_FlushHeld(nsd));
}

	/* One-byte-to-one-byte Char Code Conversion module.
	 * Table driven.  Table provided by FE.
	 */
PRIVATE int
net_1to1CCC (NET_StreamClass *stream, const unsigned char *s, int32 l)
{
	NetStreamData *nsd=stream->data_object;	
	(void) One2OneCCC (nsd->obj, (unsigned char *)s, l);
	return((*nsd->next_stream->put_block)(nsd->next_stream,
								(const char *)s, INTL_GetCCCLen(nsd->obj)));
}


/*
 * We are always ready for writing, but the next stream might not
 *   be so, since we aren't willing to buffer, tell netlib the
 *   next stream's buffer size
 */
PRIVATE unsigned int net_CvtCharCodeWriteReady (NET_StreamClass *stream)
{
	NetStreamData *nsd=stream->data_object;	
    return ((*nsd->next_stream->is_write_ready)(nsd->next_stream));
}

PRIVATE void
net_report_autodetect(void *closure, CCCDataObject obj, uint16 doc_csid)
{
	NetStreamData *nsd = (NetStreamData *)closure;
	iDocumentContext  doc_context = nsd->current_stream->window_id;
	CCCFunc cvtfunc = INTL_GetCCCCvtfunc(obj);
	INTL_CharSetInfo c = LO_GetDocumentCharacterSetInfo(doc_context);

	INTL_SetCSIDocCSID(c, doc_csid);
	/* I hope it is okay, to set the win_csid */
	INTL_SetCSIWinCSID(c, INTL_GetCCCToCSID(obj));
	if (cvtfunc == NULL)
		nsd->current_stream->put_block = (MKStreamWriteFunc) net_NoCharCodeConv;
}

PUBLIC Stream *
INTL_ConvCharCode (int         format_out,
                         void       *data_obj,
                         URL_Struct *URL_s,
                         MWContext  *mwcontext)
{
	NetStreamData *nsd;
    CCCDataObject	obj;
    Stream *stream;
	iDocumentContext doc_context = (iDocumentContext)mwcontext;
	INTL_CharSetInfo c = LO_GetDocumentCharacterSetInfo(doc_context);
	XP_Bool is_metacharset_reload;
	uint16 default_doc_csid = INTL_DefaultDocCharSetID(mwcontext);
	(void)data_obj;
/*
    Should this be ?
	uint16 default_doc_csid = FE_DefaultDocCharSetID(mwcontext);
*/


    TRACEMSG(("Setting up display stream. Have URL: %s\n", URL_s->address));

    stream = XP_NEW_ZAP(Stream);
    if(stream == NULL)
        return(NULL);

    stream->name           = "CharCodeConverter";
    stream->complete       = (MKStreamCompleteFunc) net_CvtCharCodeComplete;
    stream->abort          = (MKStreamAbortFunc) net_CvtCharCodeAbort;

    stream->is_write_ready = (MKStreamWriteReadyFunc) net_CvtCharCodeWriteReady;
    stream->window_id      = doc_context;

	/* initialize the doc_csid (etc.) unless if this is a reload caused by meta charset */
	if ((NET_RESIZE_RELOAD == URL_s->resize_reload) 
		&& (METACHARSET_FORCERELAYOUT == INTL_GetCSIRelayoutFlag(c)))
		is_metacharset_reload = TRUE;
	else
		is_metacharset_reload = FALSE;

	INTL_CSIInitialize(c, is_metacharset_reload, URL_s->charset,
						mwcontext->type, default_doc_csid);

	obj = INTL_CreateDocumentCCC(c, default_doc_csid);
    if (obj == NULL) {
		XP_FREE(stream);
		return(NULL);
	}

    nsd = XP_NEW_ZAP(NetStreamData);
    if(nsd == NULL) {
		XP_FREE(stream);
		XP_FREE(obj);
		return(NULL);
	}
	nsd->current_stream = stream;
	nsd->obj = obj;
    stream->data_object = nsd;  /* document info object */
	INTL_SetCCCReportAutoDetect(obj, net_report_autodetect, nsd);


	if (INTL_GetCSIDocCSID(c) == CS_DEFAULT || INTL_GetCSIDocCSID(c) == CS_UNKNOWN)
	{
		/* we know the default converter but do not install it yet. 
		 * Instead wait until the first block and see if we can determine
		 * what the actual charset is from http/meta tags or from the 
		 * first block. By delaying we can avoid a reload if
		 * we get a different charset from http/meta tag or the first block.
		 */
		stream->put_block	= (MKStreamWriteFunc) net_AutoCharCodeConv;
	}
	else
	{
		if (INTL_GetCCCCvtfunc(obj) == NULL)
			stream->put_block	= (MKStreamWriteFunc) net_NoCharCodeConv;
    	else if (INTL_GetCCCCvtfunc(obj) == (CCCFunc)One2OneCCC)
    		stream->put_block	= (MKStreamWriteFunc) net_1to1CCC;
    	else
    		stream->put_block	= (MKStreamWriteFunc) net_CharCodeConv;
	}

    TRACEMSG(("Returning stream from NET_CvtCharCodeConverter\n"));
	
	/* remap content type to be to INTERNAL_PARSER; the parser still
	 * needs to know a page was XHTML (pa_parse.c).
 	 */
	URL_s->xhtml = (URL_s->content_type &&
			!XP_STRCASECMP(URL_s->content_type, APPLICATION_XHTML));
	StrAllocCopy(URL_s->content_type, INTERNAL_PARSER);

#ifdef JSDEBUGGER
	nsd->next_stream = LM_StreamBuilder(format_out, NULL, URL_s, mwcontext);
#else
	nsd->next_stream = NET_StreamBuilder(format_out, URL_s, doc_context);
#endif /* JSDEBUGGER */

    if(!nsd->next_stream)
	  {
		XP_FREE(obj);
		XP_FREE(stream);
		XP_FREE(nsd);
		return(NULL);
	  }

    return stream;
}

