/* The Helpers panel of Edit > Preferences: the mime.* table (Netscape's
 * helper applications, macprefsNav.js) of what to do with each type of
 * file downloaded: save it, or save it and open it with an application.
 * The table is read into memory when the panel is first shown, edited
 * there and written to the prefs on OK. */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <Quickdraw.h>
#include <Fonts.h>
#include <MacWindows.h>
#include <Controls.h>
#include <Dialogs.h>
#include <Lists.h>
#include <LowMem.h>
#include <OSUtils.h>
#include <TextUtils.h>
#include <StandardFile.h>
#include <Files.h>
#include <Sound.h>
#include "structs.h"
#include "proto.h"
#include "net.h"
#include "prefapi.h"
#include "dlname.h"
#include "download.h"
#include "prefsdlg.h"
#include "helpersdlg.h"

enum { DLOG_HELPER = 150 };
enum { E_OK = 1, E_CANCEL, E_TYPE = 4, E_EXT = 6, E_FTYPE = 9, E_SAVE,
       E_OPEN, E_APP, E_CHOOSE, E_NOTE };

/* The list's columns. */
enum { COL_TYPE = 196 };

typedef struct {
	char *key;		/* the pref branch, or NULL if new */
	char type[128];
	char ext[128];
	char app[64];
	char sig[5];
	char ftype[5];
	int32 action;
	XP_Bool has_default;	/* the branch is in the default prefs */
	XP_Bool changed, gone;
} helper;

static helper *tab;
static int ntab, loaded;
static ListHandle list;
static Handle ldef_stub, ldef_old;
static DialogPtr panel_d;
static short base_n;

static void c2p(const char *s, Str255 p)
{
	size_t n = 0;

	while (n < 255 && s[n]) {
		p[n + 1] = (unsigned char)s[n];
		n++;
	}
	p[0] = (unsigned char)n;
}

static void p2c(ConstStr255Param p, char *s, size_t size)
{
	size_t n = p[0];

	if (n > size - 1)
		n = size - 1;
	memcpy(s, p + 1, n);
	s[n] = '\0';
}

/* Copies at most size - 1 characters and zero-fills the rest of to. */
static void copy(char *to, const char *from, size_t size)
{
	size_t n = 0;

	if (from)
		for (; n < size - 1 && from[n]; n++)
			to[n] = from[n];
	memset(to + n, 0, size - n);
}

static char *leaf_key(const char *key, const char *leaf)
{
	return PR_smprintf("%s.%s", key, leaf);
}

static void get_leaf(const char *key, const char *leaf, char *s, size_t size)
{
	char *name = leaf_key(key, leaf), *v = NULL;

	*s = '\0';
	if (!name)
		return;
	if (PREF_CopyCharPref(name, &v) == PREF_NOERROR)
		copy(s, v, size);
	XP_FREEIF(v);
	XP_FREE(name);
}

static int by_type(const void *a, const void *b)
{
	return strcasecomp(((const helper *)a)->type,
			   ((const helper *)b)->type);
}

static helper *add_helper(void)
{
	helper *t = (helper *)XP_REALLOC(tab, (ntab + 1) * sizeof *tab);

	if (!t)
		return NULL;
	tab = t;
	memset(&tab[ntab], 0, sizeof *tab);
	return &tab[ntab++];
}

/* Reads the table, leaving out Netscape's own entries (View Source and
 * the like) and ones deleted. The child list is walked by hand:
 * PREF_NextChild uses strtok. */
static void load_table(void)
{
	char *children = NULL, *p, *name;
	char buf[128];
	int len;
	helper *h;

	loaded = 1;
	if (PREF_CreateChildList("mime", &children) != PREF_NOERROR ||
	    !children)
		return;
	for (p = children; *p; ) {
		size_t n = strcspn(p, ";");
		char *key = PR_smprintf("%.*s", (int)n, p);

		p += n;
		if (*p == ';')
			p++;
		if (!key)
			continue;
		get_leaf(key, "mimetype", buf, sizeof buf);
		if (!*buf || !strncasecomp(buf, "Netscape/", 9) ||
		    !(h = add_helper())) {
			XP_FREE(key);
			continue;
		}
		h->key = key;
		copy(h->type, buf, sizeof h->type);
		get_leaf(key, "extension", h->ext, sizeof h->ext);
		get_leaf(key, "mac_appname", h->app, sizeof h->app);
		get_leaf(key, "mac_appsig", h->sig, sizeof h->sig);
		get_leaf(key, "mac_filetype", h->ftype, sizeof h->ftype);
		name = leaf_key(key, "load_action");
		if (name) {
			PREF_GetIntPref(name, &h->action);
			XP_FREE(name);
		}
		name = leaf_key(key, "mimetype");
		len = sizeof buf;
		h->has_default = name && PREF_GetDefaultCharPref(name, buf,
						&len) == PREF_NOERROR;
		XP_FREEIF(name);
	}
	XP_FREE(children);
	if (ntab > 1)
		qsort(tab, (size_t)ntab, sizeof *tab, by_type);
}

/* What the list says is done with h's type. */
static void action_text(const helper *h, char *s, size_t size)
{
	char type[128];

	copy(type, h->type, sizeof type);
	if (NET_HaveConverterForMimeType(type))
		copy(s, "Shown by NetScorch", size);
	else if (h->action == DL_ACTION_OPEN && strlen(h->sig) == 4)
		snprintf(s, size, "Open with %s", *h->app ? h->app : h->sig);
	else
		copy(s, "Save to disk", size);
}

static void draw_text(const char *s, short width)
{
	Str255 p;

	c2p(s, p);
	TruncString(width, p, truncEnd);
	DrawString(p);
}

static void invert_cell(const Rect *r)
{
	LMSetHiliteMode((UInt8)(LMGetHiliteMode() & 0x7F));
	InvertRect(r);
}

/* The list definition: each cell's data is the index of its helper,
 * drawn as two columns. */
static pascal void helper_ldef(short msg, Boolean sel, Rect *r, Cell c,
			       short off, short len, ListHandle lh)
{
	char action[96];
	FontInfo fi;
	short idx;

	(void)c;
	if (msg == lHiliteMsg) {
		invert_cell(r);
		return;
	}
	if (msg != lDrawMsg)
		return;
	EraseRect(r);
	if (len != sizeof idx)
		return;
	memcpy(&idx, *(**lh).cells + off, sizeof idx);
	if (idx < 0 || idx >= ntab)
		return;
	GetFontInfo(&fi);
	MoveTo((short)(r->left + 4), (short)(r->top + fi.ascent));
	draw_text(tab[idx].type, COL_TYPE - 8);
	MoveTo((short)(r->left + COL_TYPE), (short)(r->top + fi.ascent));
	action_text(&tab[idx], action, sizeof action);
	draw_text(action, (short)(r->right - r->left - COL_TYPE - 4));
	if (sel)
		invert_cell(r);
}

static Handle item(DialogPtr d, short i, Rect *r)
{
	short type;
	Handle h;
	Rect box;

	GetDialogItem(d, i, &type, &h, r ? r : &box);
	return h;
}

static int selected(void)
{
	Cell c = { 0, 0 };
	short idx, len = sizeof idx;

	if (!list || !LGetSelect(true, &c, list))
		return -1;
	LGetCell(&idx, &len, c, list);
	return len == sizeof idx && idx >= 0 && idx < ntab ? idx : -1;
}

static void update_buttons(DialogPtr d)
{
	short hl = selected() >= 0 ? 0 : 255;

	HiliteControl((ControlHandle)item(d, (short)(base_n + HELP_EDIT),
					  NULL), hl);
	HiliteControl((ControlHandle)item(d, (short)(base_n + HELP_DELETE),
					  NULL), hl);
}

/* Fills the list from the table, with helper sel (or none) selected. */
static void fill_list(DialogPtr d, int sel)
{
	Cell c = { 0, 0 };
	short i, rows = 0, row = -1, top, vis;
	Rect r;

	LSetDrawingMode(false, list);
	LDelRow(0, 0, list);
	for (i = 0; i < ntab; i++)
		if (!tab[i].gone)
			rows++;
	if (rows)
		LAddRow(rows, 0, list);
	for (i = 0; i < ntab; i++) {
		if (tab[i].gone)
			continue;
		LSetCell(&i, sizeof i, c, list);
		if (i == sel) {
			LSetSelect(true, c, list);
			row = c.v;
		}
		c.v++;
	}
	LSetDrawingMode(true, list);
	/* LAutoScroll leaves a row added with drawing off out of view. */
	top = (**list).visible.top;
	vis = (short)(((**list).rView.bottom - (**list).rView.top) /
		      (**list).cellSize.v);
	if (row >= 0 && row < top)
		LScroll(0, (short)(row - top), list);
	else if (row >= 0 && row >= top + vis)
		LScroll(0, (short)(row - top - vis + 1), list);
	SetPort(d);
	item(d, (short)(base_n + HELP_LIST), &r);
	InvalRect(&r);
	update_buttons(d);
}

static pascal void draw_list(DialogPtr d, short i)
{
	Rect r;

	item(d, i, &r);
	PenNormal();
	FrameRect(&r);
	if (list)
		LUpdate(d->visRgn, list);
}

static UserItemUPP list_upp;

void Helpers_Show(DialogPtr d, short base)
{
	Rect r, view, bounds = { 0, 0, 0, 1 };
	Point cell = { 0, 0 };
	short type;
	Handle h;

	Helpers_Hide();
	if (!loaded)
		load_table();
	panel_d = d;
	base_n = base;
	if (!list_upp)
		list_upp = NewUserItemUPP(draw_list);
	GetDialogItem(d, (short)(base + HELP_LIST), &type, &h, &r);
	SetDialogItem(d, (short)(base + HELP_LIST), type, (Handle)list_upp,
		      &r);
	if (!ldef_stub) {
		/* A JMP to helper_ldef, standing in for an LDEF resource */
		ldef_stub = NewHandleSys(6);
		if (!ldef_stub)
			return;
		HLock(ldef_stub);
		*(short *)*ldef_stub = 0x4EF9;
		*(long *)(*ldef_stub + 2) = (long)helper_ldef;
		FlushInstructionCache();
	}
	SetPort(d);
	view = r;
	InsetRect(&view, 1, 1);
	view.right -= 15;
	list = LNew(&view, &bounds, cell, 0, d, false, false, false, true);
	if (!list)
		return;
	ldef_old = (**list).listDefProc;
	(**list).listDefProc = ldef_stub;
	(**list).selFlags = lOnlyOne;
	fill_list(d, -1);
}

void Helpers_Hide(void)
{
	if (!list)
		return;
	(**list).listDefProc = ldef_old;
	LDispose(list);
	list = NULL;
	panel_d = NULL;
}

Boolean Helpers_Click(DialogPtr d, EventRecord *ev, short *hit)
{
	WindowPtr w;
	Point pt;
	Rect r;

	if (!list || d != panel_d || ev->what != mouseDown ||
	    FindWindow(ev->where, &w) != inContent || w != d)
		return false;
	SetPort(d);
	pt = ev->where;
	GlobalToLocal(&pt);
	item(d, (short)(base_n + HELP_LIST), &r);
	if (!PtInRect(pt, &r))
		return false;
	ev->what = nullEvent;
	if (LClick(pt, ev->modifiers, list) && selected() >= 0) {
		*hit = (short)(base_n + HELP_EDIT);
		return true;
	}
	update_buttons(d);
	return false;
}

/* The edit dialog */

static void set_text(DialogPtr d, short i, const char *s)
{
	Str255 p;

	c2p(s, p);
	SetDialogItemText(item(d, i, NULL), p);
}

static void get_text(DialogPtr d, short i, char *s, size_t size)
{
	Str255 p;

	GetDialogItemText(item(d, i, NULL), p);
	p2c(p, s, size);
}

static void set_open(DialogPtr d, int open)
{
	SetControlValue((ControlHandle)item(d, E_SAVE, NULL), !open);
	SetControlValue((ControlHandle)item(d, E_OPEN, NULL), open != 0);
}

static void show_app(DialogPtr d, const char *app, const char *sig)
{
	set_text(d, E_APP, *app ? app : *sig ? sig : "None chosen");
}

static pascal Boolean app_filter(DialogPtr d, EventRecord *ev, short *hit,
				 void *data)
{
	(void)hit;
	(void)data;
	PrefsDlg_Update(d, ev);
	return false;
}

/* Asks for an application: its name and creator into app and sig. */
static int choose_app(char *app, size_t size, char *sig)
{
	static const SFTypeList types = { 'APPL', 0, 0, 0 };
	StandardFileReply reply;
	ModalFilterYDUPP filter;
	Point where = { -1, -1 };
	FInfo fi;
	uint32 c;

	filter = NewModalFilterYDUPP(app_filter);
	CustomGetFile(NULL, 1, types, &reply, sfGetDialogID, where, NULL,
		      filter, NULL, NULL, NULL);
	DisposeModalFilterYDUPP(filter);
	if (!reply.sfGood || FSpGetFInfo(&reply.sfFile, &fi) != noErr)
		return 0;
	p2c(reply.sfFile.name, app, size);
	c = (uint32)fi.fdCreator;
	sig[0] = (char)(c >> 24);
	sig[1] = (char)(c >> 16);
	sig[2] = (char)(c >> 8);
	sig[3] = (char)c;
	sig[4] = '\0';
	return 1;
}

/* Whether s is a MIME type: type/subtype, without spaces. */
static int is_mime_type(const char *s)
{
	const char *slash = strchr(s, '/');

	return slash && slash != s && slash[1] && !strchr(slash + 1, '/') &&
	       !strpbrk(s, " \t;,");
}

/* Edits h in the helper dialog: 1 if changed. */
static int edit_helper(helper *h)
{
	DialogPtr d;
	helper v = *h;
	char type[128];
	short hit, bad;
	int open;

	d = GetNewDialog(DLOG_HELPER, NULL, (WindowPtr)-1);
	if (!d) {
		SysBeep(10);
		return 0;
	}
	set_text(d, E_TYPE, v.type);
	set_text(d, E_EXT, v.ext);
	set_text(d, E_FTYPE, *v.ftype ? v.ftype : "????");
	open = v.action == DL_ACTION_OPEN;
	set_open(d, open);
	show_app(d, v.app, v.sig);
	copy(type, v.type, sizeof type);
	if (!*type || !NET_HaveConverterForMimeType(type))
		HideDialogItem(d, E_NOTE);
	SetDialogDefaultItem(d, E_OK);
	SetDialogCancelItem(d, E_CANCEL);
	SelectDialogItemText(d, E_TYPE, 0, 32767);
	ShowWindow(d);
	for (;;) {
		ModalDialog((ModalFilterUPP)PrefsDlg_Filter, &hit);
		if (hit == E_CANCEL)
			break;
		if (hit == E_SAVE || hit == E_OPEN) {
			open = hit == E_OPEN;
			set_open(d, open);
		} else if (hit == E_CHOOSE) {
			if (choose_app(v.app, sizeof v.app, v.sig)) {
				open = 1;
				set_open(d, open);
				show_app(d, v.app, v.sig);
			}
		} else if (hit == E_OK) {
			get_text(d, E_TYPE, v.type, sizeof v.type);
			get_text(d, E_EXT, v.ext, sizeof v.ext);
			get_text(d, E_FTYPE, v.ftype, sizeof v.ftype);
			bad = 0;
			if (!is_mime_type(v.type))
				bad = E_TYPE;
			else if (*v.ftype && strlen(v.ftype) != 4)
				bad = E_FTYPE;
			else if (open && strlen(v.sig) != 4)
				bad = E_CHOOSE;
			if (!bad)
				break;
			SysBeep(10);
			if (bad != E_CHOOSE)
				SelectDialogItemText(d, bad, 0, 32767);
		}
	}
	DisposeDialog(d);
	if (hit != E_OK)
		return 0;
	if (!*v.ftype)
		copy(v.ftype, "????", sizeof v.ftype);
	/* Netscape's Internal and Unknown actions are kept unless changed:
	 * downloads save both. */
	if (open)
		v.action = DL_ACTION_OPEN;
	else if (v.action == DL_ACTION_OPEN)
		v.action = DL_ACTION_SAVE;
	v.changed = TRUE;
	*h = v;
	return 1;
}

/* Puts v in the table in type order, in place of tab[from] if from is
 * not -1; returns its index, or -1 if there is no memory for it. */
static int place(const helper *v, int from)
{
	int to;

	if (from < 0) {
		if (!add_helper())
			return -1;
		from = ntab - 1;
	}
	memmove(&tab[from], &tab[from + 1], (ntab - from - 1) * sizeof *tab);
	for (to = 0; to < ntab - 1 && by_type(&tab[to], v) <= 0; to++)
		;
	memmove(&tab[to + 1], &tab[to], (ntab - to - 1) * sizeof *tab);
	tab[to] = *v;
	return to;
}

void Helpers_Hit(DialogPtr d, short i)
{
	helper v;
	int sel = selected(), n;

	switch (i) {
	case HELP_NEW:
		memset(&v, 0, sizeof v);
		copy(v.ftype, "????", sizeof v.ftype);
		if (edit_helper(&v))
			fill_list(d, place(&v, -1));
		break;
	case HELP_EDIT:
		if (sel < 0)
			break;
		v = tab[sel];
		if (edit_helper(&v))
			fill_list(d, place(&v, sel));
		break;
	case HELP_DELETE:
		if (sel < 0)
			break;
		/* The next helper takes its place in the selection. */
		tab[sel].gone = TRUE;
		for (n = sel + 1; n < ntab && tab[n].gone; n++)
			;
		if (n == ntab)
			for (n = sel - 1; n >= 0 && tab[n].gone; n--)
				;
		fill_list(d, n);
		break;
	default:
		break;
	}
}

static void set_leaf(const char *key, const char *leaf, const char *v)
{
	char *name = leaf_key(key, leaf);

	if (name) {
		PREF_SetCharPref(name, v);
		XP_FREE(name);
	}
}

/* A new branch for type: mime.type_subtype, numbered if taken. */
static char *new_key(const char *type)
{
	char base[128], *key, *name;
	int i;

	snprintf(base, sizeof base, "mime.%s", type);
	for (key = base + 5; *key; key++)
		if (!isalnum((unsigned char)*key))
			*key = '_';
	for (i = 1; i < 100; i++) {
		key = i == 1 ? PR_smprintf("%s", base)
			     : PR_smprintf("%s_%d", base, i);
		if (!key)
			return NULL;
		name = leaf_key(key, "mimetype");
		if (name && PREF_GetPrefType(name) == PREF_ERROR) {
			XP_FREE(name);
			return key;
		}
		XP_FREEIF(name);
		XP_FREE(key);
	}
	return NULL;
}

void Helpers_Save(void)
{
	char *name;
	helper *h;
	int i;

	for (i = 0; i < ntab; i++) {
		h = &tab[i];
		if (h->gone) {
			if (!h->key)
				continue;
			/* A default entry comes back from the defaults at
			 * every launch: it is blanked instead. */
			if (h->has_default) {
				set_leaf(h->key, "mimetype", "");
				set_leaf(h->key, "extension", "");
			} else
				PREF_DeleteBranch(h->key);
			continue;
		}
		if (!h->changed)
			continue;
		if (!h->key && !(h->key = new_key(h->type)))
			continue;
		set_leaf(h->key, "mimetype", h->type);
		set_leaf(h->key, "extension", h->ext);
		set_leaf(h->key, "mac_appname", h->app);
		set_leaf(h->key, "mac_appsig", h->sig);
		set_leaf(h->key, "mac_filetype", h->ftype);
		name = leaf_key(h->key, "load_action");
		if (name) {
			PREF_SetIntPref(name, h->action);
			XP_FREE(name);
		}
	}
}

void Helpers_Free(void)
{
	int i;

	Helpers_Hide();
	for (i = 0; i < ntab; i++)
		XP_FREEIF(tab[i].key);
	XP_FREEIF(tab);
	tab = NULL;
	ntab = 0;
	loaded = 0;
}
