/* download: saving a document to disk, with a progress window for each
 * file while browsing goes on. The design follows the 1998 Mac front
 * end's CNewFilePipe (cmd/macfe/central/msv2dsk.cp): ask where to save,
 * create the file with its Finder type, move the load to a context of its
 * own (NET_SetNewContext) so the page window's Stop leaves it alone, and
 * write the body to the file. */
#include <stdio.h>
#include <string.h>
#include <Quickdraw.h>
#include <Fonts.h>
#include <MacWindows.h>
#include <Controls.h>
#include <ControlDefinitions.h>
#include <Dialogs.h>
#include <StandardFile.h>
#include <Files.h>
#include <ToolUtils.h>
#include <Events.h>
#include <Processes.h>
#include <AppleEvents.h>
#include <Aliases.h>
#include "structs.h"
#include "proto.h"
#include "net.h"
#include "libi18n.h"
#include "xp_thrmo.h"
#include "dlname.h"
#include "download.h"
#include "mkhotline.h"

extern MWContext *STUBFE_CreateMWContext(void);

#define DL_W 340
#define DL_H 96
#define DL_MAX_NAME 31 /* an HFS file name */

typedef struct download {
	struct download *next;
	WindowPtr win;
	ControlHandle cancel;
	MWContext *cx;
	short ref; /* the file's data fork; 0 once closed */
	short rref; /* its resource fork, if one is being written */
	FSSpec spec;
	unsigned long total, got, start;
	unsigned long drawn; /* TickCount of the last progress drawn */
	int finished; /* netlib has called the exit routine */
	int alerted; /* an error has been shown for it */
	int saved; /* the whole file was written and kept */
	uint32 open_with; /* the creator of the app to open it with, or 0 */
	Str255 status;
} download;

static download *downloads;
static ContextFuncs dl_funcs;

/* The parts of the progress window, at origin 0. */
static const Rect name_r = { 8, 12, 26, DL_W - 12 };
static const Rect status_r = { 28, 12, 46, DL_W - 12 };
static const Rect bar_r = { 50, 12, 62, DL_W - 12 };
static const Rect cancel_r = { DL_H - 28, DL_W - 82, DL_H - 8, DL_W - 12 };

static void c2pstr_n(const char *s, StringPtr p)
{
	size_t n = strlen(s);

	if (n > 255)
		n = 255;
	p[0] = (unsigned char)n;
	memcpy(p + 1, s, n);
}

static download *find_by_window(WindowPtr w)
{
	download *d;

	for (d = downloads; d; d = d->next)
		if (d->win == w)
			return d;
	return NULL;
}

static download *find_by_context(MWContext *cx)
{
	download *d;

	for (d = downloads; d; d = d->next)
		if (d->cx == cx)
			return d;
	return NULL;
}

int DL_IsWindow(WindowPtr w)
{
	return w && find_by_window(w) != NULL;
}

int DL_Count(void)
{
	download *d;
	int n = 0;

	for (d = downloads; d; d = d->next)
		if (!d->finished)
			n++;
	return n;
}

/* The name line, the progress line and the bar. */
static void draw_progress(download *d)
{
	GrafPtr old;
	Rect r;
	Str255 p;
	const char *msg;

	GetPort(&old);
	SetPort(d->win);
	TextFont(systemFont);
	TextSize(12);
	r = status_r;
	EraseRect(&r);
	msg = d->got ? XP_ProgressText(d->total, d->got, d->start,
				       TickCount() / 60) : NULL;
	if (msg) {
		c2pstr_n(msg, p);
		MoveTo(r.left, r.bottom - 5);
		DrawString(p);
	} else if (d->status[0]) {
		MoveTo(r.left, r.bottom - 5);
		DrawString(d->status);
	}
	r = bar_r;
	FrameRect(&r);
	InsetRect(&r, 1, 1);
	if (d->total > 0) {
		Rect done = r;
		unsigned long got = d->got > d->total ? d->total : d->got;

		/* in 1/256ths, to stay within 32 bits for files of 16 MB */
		done.right = (short)(r.left + (long)(r.right - r.left) *
				     (long)(got / (d->total / 256 + 1)) / 256);
		if (done.right > r.right)
			done.right = r.right;
		PaintRect(&done);
		r.left = done.right;
	}
	EraseRect(&r);
	d->drawn = TickCount();
	SetPort(old);
}

static void draw_window(download *d)
{
	GrafPtr old;
	Rect r = name_r;
	Str255 p;
	Str63 name;

	GetPort(&old);
	SetPort(d->win);
	TextFont(systemFont);
	TextSize(12);
	EraseRect(&r);
	/* "Saving <name>" with curly quotes, in MacRoman */
	memcpy(name, d->spec.name, (size_t)d->spec.name[0] + 1);
	memcpy(p + 1, "Saving \322", 8);
	memcpy(p + 9, name + 1, name[0]);
	p[9 + name[0]] = '\323';
	p[0] = (unsigned char)(9 + name[0]);
	MoveTo(r.left, r.bottom - 5);
	DrawString(p);
	draw_progress(d);
	DrawControls(d->win);
	SetPort(old);
}

int DL_Update(WindowPtr w)
{
	download *d = w ? find_by_window(w) : NULL;

	if (!d)
		return 0;
	BeginUpdate(w);
	draw_window(d);
	EndUpdate(w);
	return 1;
}

int DL_Activate(WindowPtr w, int on)
{
	download *d = w ? find_by_window(w) : NULL;

	if (!d)
		return 0;
	HiliteControl(d->cancel, on ? 0 : 255);
	return 1;
}

void DL_Cancel(WindowPtr w)
{
	download *d = w ? find_by_window(w) : NULL;

	if (d && !d->finished)
		NET_InterruptWindow(d->cx);
}

int DL_Click(EventRecord *ev, short part, WindowPtr w)
{
	download *d = w ? find_by_window(w) : NULL;
	ControlHandle c;
	GrafPtr old;
	Point pt;

	if (!d)
		return 0;
	if (part == inDrag) {
		DragWindow(w, ev->where, &qd.screenBits.bounds);
	} else if (part == inGoAway) {
		if (TrackGoAway(w, ev->where))
			DL_Cancel(w);
	} else if (part == inContent) {
		if (w != FrontWindow()) {
			SelectWindow(w);
			return 1;
		}
		GetPort(&old);
		SetPort(w);
		pt = ev->where;
		GlobalToLocal(&pt);
		if (FindControl(pt, w, &c) && c == d->cancel &&
		    TrackControl(c, pt, NULL))
			DL_Cancel(w);
		SetPort(old);
	}
	return 1;
}

/* The file */

static void close_file(download *d, int keep)
{
	if (!d->ref)
		return;
	FSClose(d->ref);
	d->ref = 0;
	if (d->rref)
		FSClose(d->rref);
	d->rref = 0;
	d->saved = keep;
	if (keep)
		FlushVol(NULL, d->spec.vRefNum);
	else
		FSpDelete(&d->spec);
}

static void file_alert(const StringPtr name, const char *what, OSErr err)
{
	char msg[160];
	char cname[64];

	memcpy(cname, name + 1, name[0]);
	cname[name[0]] = '\0';
	if (err == dskFulErr)
		sprintf(msg, "Couldn't save \322%s\323: the disk is full.", cname);
	else if (err == vLckdErr || err == wPrErr)
		sprintf(msg, "Couldn't save \322%s\323: the disk is locked.",
			cname);
	else if (err == fLckdErr || err == permErr || err == fBsyErr)
		sprintf(msg, "Couldn't %s \322%s\323: it is locked or in use.",
			what, cname);
	else
		sprintf(msg, "Couldn't %s \322%s\323 (error %d).", what, cname,
			(int)err);
	fe_note(msg);
}

int FE_SaveResourceFork(MWContext *cx, const char *buf, int32 len)
{
	download *d = find_by_context(cx);
	long count = len;
	OSErr err = noErr;

	/* a picture or text shown in a window has nowhere to keep one */
	if (!d || !d->ref)
		return 0;
	if (!d->rref) {
		err = FSpOpenRF(&d->spec, fsRdWrPerm, &d->rref);
		if (err != noErr)
			d->rref = 0;
	}
	if (err == noErr)
		err = FSWrite(d->rref, &count, buf);
	if (err != noErr) {
		d->alerted = 1;
		close_file(d, 0);
		file_alert(d->spec.name, "save", err);
		return MK_FILE_WRITE_ERROR;
	}
	return 0;
}

void FE_SetFinderFlags(MWContext *cx, uint16 flags)
{
	download *d = find_by_context(cx);
	FInfo info;

	if (!d || !d->ref || FSpGetFInfo(&d->spec, &info) != noErr)
		return;
	/* The label, custom icon, stationery and bundle bits; the rest are
	 * the Finder's own business on this disk. */
	info.fdFlags = flags & (0x000E | kHasCustomIcon | kIsStationery |
				kHasBundle);
	FSpSetFInfo(&d->spec, &info);
}

/* Opening a downloaded file with its helper app (a load action of
 * Launch), as the Finder would: an odoc event to the app if it is
 * running, else the app launched with the event. */

static OSErr find_running(OSType sig, ProcessSerialNumber *psn)
{
	ProcessInfoRec info;

	psn->highLongOfPSN = 0;
	psn->lowLongOfPSN = kNoProcess;
	while (GetNextProcess(psn) == noErr) {
		memset(&info, 0, sizeof info);
		info.processInfoLength = sizeof info;
		if (GetProcessInformation(psn, &info) == noErr &&
		    info.processSignature == sig)
			return noErr;
	}
	return procNotFound;
}

/* The app with creator sig, from the desktop database of each volume. */
static OSErr find_app(OSType sig, FSSpec *app)
{
	HParamBlockRec vol;
	DTPBRec dt;
	Str255 name;
	short i;

	for (i = 1;; i++) {
		memset(&vol, 0, sizeof vol);
		vol.volumeParam.ioVolIndex = i;
		if (PBHGetVInfoSync(&vol) != noErr)
			return fnfErr;
		memset(&dt, 0, sizeof dt);
		dt.ioVRefNum = vol.volumeParam.ioVRefNum;
		if (PBDTGetPath(&dt) != noErr)
			continue;
		dt.ioIndex = 0;
		dt.ioFileCreator = sig;
		dt.ioNamePtr = name;
		if (PBDTGetAPPLSync(&dt) == noErr &&
		    FSMakeFSSpec(vol.volumeParam.ioVRefNum, dt.ioAPPLParID,
				 name, app) == noErr)
			return noErr;
	}
}

static OSErr make_odoc(OSType sig, const FSSpec *file, AppleEvent *ev)
{
	AEAddressDesc target;
	AEDescList list;
	AliasHandle alias;
	OSErr err;

	err = AECreateDesc(typeApplSignature, &sig, sizeof sig, &target);
	if (err != noErr)
		return err;
	err = AECreateAppleEvent(kCoreEventClass, kAEOpenDocuments, &target,
				 kAutoGenerateReturnID, kAnyTransactionID,
				 ev);
	AEDisposeDesc(&target);
	if (err != noErr)
		return err;
	err = NewAlias(NULL, file, &alias);
	if (err == noErr) {
		err = AECreateList(NULL, 0, false, &list);
		if (err == noErr) {
			HLock((Handle)alias);
			err = AEPutPtr(&list, 1, typeAlias, *alias,
				       GetHandleSize((Handle)alias));
			if (err == noErr)
				err = AEPutParamDesc(ev, keyDirectObject,
						     &list);
			AEDisposeDesc(&list);
		}
		DisposeHandle((Handle)alias);
	}
	if (err != noErr)
		AEDisposeDesc(ev);
	return err;
}

static OSErr open_with_app(OSType sig, const FSSpec *file)
{
	ProcessSerialNumber psn;
	LaunchParamBlockRec launch;
	AppleEvent ev, reply;
	AEDesc params;
	FSSpec app;
	OSErr err;

	if (find_running(sig, &psn) == noErr) {
		err = make_odoc(sig, file, &ev);
		if (err != noErr)
			return err;
		reply.descriptorType = typeNull;
		reply.dataHandle = NULL;
		err = AESend(&ev, &reply, kAENoReply, kAENormalPriority,
			     kAEDefaultTimeout, NULL, NULL);
		AEDisposeDesc(&ev);
		if (err == noErr)
			SetFrontProcess(&psn);
		return err;
	}
	err = find_app(sig, &app);
	if (err != noErr)
		return err;
	err = make_odoc(sig, file, &ev);
	if (err != noErr)
		return err;
	err = AECoerceDesc(&ev, typeAppParameters, &params);
	AEDisposeDesc(&ev);
	if (err != noErr)
		return err;
	memset(&launch, 0, sizeof launch);
	HLock(params.dataHandle);
	launch.launchBlockID = extendedBlock;
	launch.launchEPBLength = extendedBlockLen;
	launch.launchControlFlags = launchContinue | launchNoFileFlags;
	launch.launchAppSpec = &app;
	launch.launchAppParameters = (AppParametersPtr)*params.dataHandle;
	err = LaunchApplication(&launch);
	AEDisposeDesc(&params);
	return err;
}

static void open_download(download *d, OSType sig)
{
	char msg[160];
	char cname[64];
	OSErr err;

	err = open_with_app(sig, &d->spec);
	if (err == noErr)
		return;
	memcpy(cname, d->spec.name + 1, d->spec.name[0]);
	cname[d->spec.name[0]] = '\0';
	if (err == fnfErr)
		sprintf(msg, "\322%s\323 was saved, but the application to "
			"open it with couldn't be found.", cname);
	else if (err == memFullErr || err == memFragErr)
		sprintf(msg, "\322%s\323 was saved, but there isn't enough "
			"memory to open the application for it.", cname);
	else
		sprintf(msg, "\322%s\323 was saved, but couldn't be opened "
			"(error %d).", cname, (int)err);
	fe_note(msg);
}

/* The download's stream */

static int dl_write(NET_StreamClass *s, const char *buf, int32 len)
{
	download *d = s->data_object;
	long count = len;
	OSErr err;

	if (!d->ref)
		return MK_INTERRUPTED;
	err = FSWrite(d->ref, &count, buf);
	if (err != noErr) {
		d->alerted = 1;
		close_file(d, 0);
		file_alert(d->spec.name, "save", err);
		return MK_FILE_WRITE_ERROR;
	}
	return 0;
}

static unsigned int dl_ready(NET_StreamClass *s)
{
	(void)s;
	return MAX_WRITE_READY;
}

static void dl_complete(NET_StreamClass *s)
{
	close_file(s->data_object, 1);
}

static void dl_abort(NET_StreamClass *s, int status)
{
	(void)status;
	close_file(s->data_object, 0);
}

static void dl_exit(URL_Struct *url, int status, MWContext *cx)
{
	download *d = find_by_context(cx);

	if (d) {
		/* complete or abort has closed the file, unless the load ended
		 * some other way */
		close_file(d, status >= 0);
		if (status < 0 && status != MK_INTERRUPTED && !d->alerted &&
		    url->error_msg) {
			d->alerted = 1;
			fe_note(url->error_msg);
		}
		d->finished = 1;
		if (d->saved && status >= 0 && !d->alerted && d->open_with) {
			uint32 sig = d->open_with;

			d->open_with = 0;
			open_download(d, (OSType)sig);
		}
	}
	NET_FreeURLStruct(url);
}

/* The download context's callbacks. Netlib only reports on the load; the
 * rest are the stubs'. */

static void dl_fe_alert(MWContext *cx, const char *msg)
{
	download *d = find_by_context(cx);

	if (d)
		d->alerted = 1;
	fe_note(msg);
}

static void dl_fe_progress(MWContext *cx, const char *msg)
{
	(void)cx;
	(void)msg;
}

static void dl_fe_graph_init(MWContext *cx, URL_Struct *url, int32 len)
{
	(void)cx;
	(void)url;
	(void)len;
}

static void dl_fe_graph_destroy(MWContext *cx, URL_Struct *url, int32 len,
				int32 got)
{
	(void)cx;
	(void)url;
	(void)len;
	(void)got;
}

static void dl_fe_graph(MWContext *cx, URL_Struct *url, int32 got,
			int32 since, int32 len)
{
	download *d = find_by_context(cx);

	(void)url;
	(void)since;
	if (!d)
		return;
	d->got = got > 0 ? (unsigned long)got : 0;
	d->total = len > 0 ? (unsigned long)len : 0;
	if (TickCount() - d->drawn >= 30)
		draw_progress(d);
}

static void dl_fe_all_complete(MWContext *cx)
{
	(void)cx;
}

/* Stopping the load when the Save dialog is cancelled or the file can't be
 * made: the first block of the body ends it. */

static int stop_write(NET_StreamClass *s, const char *buf, int32 len)
{
	(void)s;
	(void)buf;
	(void)len;
	return MK_INTERRUPTED;
}

static void stop_complete(NET_StreamClass *s)
{
	(void)s;
}

static void stop_abort(NET_StreamClass *s, int status)
{
	(void)s;
	(void)status;
}

static NET_StreamClass *stop_stream(MWContext *cx)
{
	return NET_NewStream("Not saved", stop_write, stop_complete,
			     stop_abort, dl_ready, NULL, cx);
}

/* Updates during the Save dialog: progress windows draw themselves, browser
 * windows keep theirs for later (see browser.c's modal_filter). */
static pascal Boolean put_filter(DialogPtr dlg, EventRecord *ev, short *item,
				 void *data)
{
	WindowPtr w;

	(void)item;
	(void)data;
	if (ev->what == updateEvt && (w = (WindowPtr)ev->message) != dlg &&
	    ((WindowPeek)w)->windowKind != dialogKind) {
		if (!DL_Update(w))
			fe_hold_update(w);
		ev->what = nullEvent;
	}
	return false;
}

/* The name for the Save dialog: MacRoman, at most 31 bytes. */
static void suggest_name(URL_Struct *url, char *utf8, Str63 out)
{
	unsigned char *conv = NULL;
	char *name = utf8;
	const unsigned char *p;
	size_t n;
	int ascii = 1;

	for (p = (const unsigned char *)utf8; *p; p++)
		if (*p >= 0x80)
			ascii = 0;
	if (!ascii) {
		/* NULL if it converted in place (or couldn't convert) */
		conv = INTL_ConvertLineWithoutAutoDetect(CS_UTF8, CS_MAC_ROMAN,
			(unsigned char *)utf8, (uint32)strlen(utf8));
		if (conv)
			name = (char *)conv;
	}
	(void)url;
	DL_FitName(name, DL_MAX_NAME, FALSE);
	n = strlen(name);
	out[0] = (unsigned char)n;
	memcpy(out + 1, name, n);
	/* the converter may have made a colon of something */
	for (n = 1; n <= out[0]; n++)
		if (out[n] == ':')
			out[n] = '-';
	if (conv)
		XP_FREE(conv);
}

static WindowPtr make_window(download *d)
{
	Rect r;
	short n = 0, left, top;
	download *o;
	Str255 title;

	for (o = downloads; o; o = o->next)
		n++;
	left = (short)((qd.screenBits.bounds.right - DL_W) / 2);
	top = (short)(GetMBarHeight() + 40 + 24 * (n % 8));
	SetRect(&r, left, top, (short)(left + DL_W), (short)(top + DL_H));
	c2pstr_n("Saving File", title);
	d->win = NewWindow(NULL, &r, title, true, noGrowDocProc,
			   (WindowPtr)-1, true, 0);
	if (!d->win)
		return NULL;
	SetPort(d->win);
	r = cancel_r;
	d->cancel = NewControl(d->win, &r, (ConstStr255Param)"\pCancel", true, 0, 0, 1,
			       pushButProc, 0);
	return d->win;
}

NET_StreamClass *DL_NewStream(URL_Struct *url, MWContext *cx)
{
	StandardFileReply reply;
	ModalFilterYDUPP filter;
	download *d;
	char *utf8;
	Str63 name;
	uint32 type, creator, helper;
	int32 action;
	Point where;
	OSErr err;
	GrafPtr old;
	NET_StreamClass *s;

	utf8 = DL_SuggestName(url);
	if (!utf8)
		return NULL;
	action = DL_FileTypes(url, utf8, &type, &creator);
	helper = creator;
	DL_ServerTypes(url, &type, &creator);
	suggest_name(url, utf8, name);
	XP_FREE(utf8);

	if (!fe_wait_front())
		return stop_stream(cx);
	GetPort(&old);
	where.h = where.v = -1;
	filter = NewModalFilterYDUPP(put_filter);
	InitCursor();
	CustomPutFile((ConstStr255Param)"\pSave file as:", name, &reply, sfPutDialogID, where,
		      NULL, filter, NULL, NULL, NULL);
	DisposeModalFilterYDUPP(filter);
	fe_modal_done();
	SetPort(old);
	if (!reply.sfGood)
		return stop_stream(cx);

	d = XP_NEW_ZAP(download);
	if (!d)
		return NULL;
	d->spec = reply.sfFile;
	if (action == DL_ACTION_OPEN && helper != 0x3F3F3F3FUL)
		d->open_with = helper;
	/* Replacing: delete the old file, so the new one has none of its
	 * resource fork or Finder information. */
	if (reply.sfReplacing && (err = FSpDelete(&d->spec)) != noErr) {
		file_alert(d->spec.name, "replace", err);
		XP_FREE(d);
		return stop_stream(cx);
	}
	err = FSpCreate(&d->spec, (OSType)creator, (OSType)type,
			reply.sfScript);
	if (err == noErr) {
		err = FSpOpenDF(&d->spec, fsRdWrPerm, &d->ref);
		if (err != noErr)
			FSpDelete(&d->spec);
	}
	if (err != noErr) {
		file_alert(d->spec.name, "save", err);
		XP_FREE(d);
		return stop_stream(cx);
	}

	d->cx = STUBFE_CreateMWContext();
	if (d->cx) {
		if (!dl_funcs.Alert) {
			memcpy(&dl_funcs, d->cx->funcs, sizeof dl_funcs);
			dl_funcs.Alert = dl_fe_alert;
			dl_funcs.Progress = dl_fe_progress;
			dl_funcs.GraphProgressInit = dl_fe_graph_init;
			dl_funcs.GraphProgressDestroy = dl_fe_graph_destroy;
			dl_funcs.GraphProgress = dl_fe_graph;
			dl_funcs.AllConnectionsComplete = dl_fe_all_complete;
		}
		d->cx->funcs = &dl_funcs;
		d->cx->type = MWContextSaveToDisk;
	}
	if (!d->cx || !make_window(d)) {
		close_file(d, 0);
		if (d->cx)
			XP_DeleteContext(d->cx);
		XP_FREE(d);
		SetPort(old);
		return NULL;
	}
	SetPort(old);
	d->start = TickCount() / 60;
	d->total = url->content_length > 0 ? (unsigned long)url->content_length
					   : 0;
	c2pstr_n("Waiting for data\311", d->status);
	d->next = downloads;
	downloads = d;
	s = NET_NewStream("Save to disk", dl_write, dl_complete, dl_abort,
			  dl_ready, d, d->cx);
	/* Calls the page's exit routine with MK_CHANGING_CONTEXT. */
	if (!s || NET_SetNewContext(url, d->cx, dl_exit) != 0) {
		XP_FREEIF(s);
		close_file(d, 0);
		d->finished = 1;
		DL_Idle();
		return s ? stop_stream(cx) : NULL;
	}
	return s;
}

void DL_Idle(void)
{
	download **p = &downloads, *d;
	GrafPtr wm;

	while ((d = *p) != NULL) {
		if (!d->finished) {
			p = &d->next;
			continue;
		}
		*p = d->next;
		if (d->win) {
			GetWMgrPort(&wm);
			SetPort(wm);
			DisposeWindow(d->win);
		}
		if (d->cx)
			XP_DeleteContext(d->cx);
		XP_FREE(d);
	}
}

void DL_CancelAll(void)
{
	download *d;

	for (d = downloads; d; d = d->next)
		if (!d->finished)
			NET_InterruptWindow(d->cx);
	DL_Idle();
}
