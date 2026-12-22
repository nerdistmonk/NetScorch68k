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
/*	csnametb.c	*/

#include "intlpriv.h"

/* Charset names and aliases from RFC 1700. Also encloded equivelend Java encoding names. Names are case
 * insenstive. Currently searches table linearly, so keep commonly used names at the beginning.
 */
MODULE_PRIVATE csname2id_t csname2id_tbl[] = {
											/* default if not specified */
			{"x-default", "", CS_DEFAULT, {0}},			/* or unknown charset		*/

			{"us-ascii", "8859_1", CS_ASCII, {0}},
			{"iso-8859-1", "8859_1", CS_LATIN1, {0}},
			{"iso-2022-jp", "JIS", CS_JIS, {0}},
			{"iso-2022-jp-2", "JIS", CS_JIS, {0}},		/* treat same as iso-2022-jp*/
			{"Shift_JIS", "SJIS", CS_SJIS, {0}},
			{"euc-jp", "EUC", CS_EUCJP, {0}},
			{"jis_x0208-1983", "JIS0208", CS_JISX0208, {0}},
			{"x-jisx0208-11", "JIS0208", CS_JISX0208_11, {0}},
			{"jis_x0201", "JIS0208", CS_JISX0201, {0}},
			{"jis_x0212-1990", "JIS0208", CS_JISX0212, {0}},
			{"x-mac-roman", "MacRoman", CS_MAC_ROMAN, {0}}, 
			{"iso-8859-2", "8859_2", CS_LATIN2, {0}},
			{"iso-8859-3", "8859_3", CS_8859_3, {0}},
			{"iso-8859-4", "8859_4", CS_8859_4, {0}},
			{"iso-8859-5", "8859_5", CS_8859_5, {0}},
			{"iso-8859-6", "8859_6", CS_8859_6, {0}},
			{"iso-8859-7", "8859_7", CS_8859_7, {0}},
			{"iso-8859-8", "8859_8", CS_8859_8, {0}},
			{"iso-8859-9", "8859_9", CS_8859_9, {0}},
			{"x-mac-ce", "MacCentralEurope", CS_MAC_CE, {0}},
			{"EUC-KR", "KSC5601", CS_KSC_8BIT, {0}},	/* change to UPPER case per Jungshik Shin <jshin@pantheon.yale.edu> request to work around Korean SendMail Decode bug */
			{"ks_c_5601-1987", "KSC5601", CS_KSC5601, {0}},
			{"x-ksc5601-11", "KSC5601", CS_KSC5601_11, {0}},
			{"gb2312", "GB2312", CS_GB_8BIT, {0}},
			{"gb_2312-80", "GB2312", CS_GB2312, {0}},
			{"x-gb2312-11", "GB2312", CS_GB2312_11, {0}},
			{"x-euc-tw", "", CS_CNS_8BIT, {0}},
			{"x-cns11643-1", "CNS11643", CS_CNS11643_1, {0}},
			{"x-cns11643-2", "CNS11643", CS_CNS11643_2, {0}},
			{"x-cns11643-1110", "CNS11643", CS_CNS11643_1110, {0}},
			{"iso-2022-kr", "KR2022", CS_2022_KR, {0}},
			{"big5", "Big5", CS_BIG5, {0}},
			{"x-x-big5", "Big5", CS_X_BIG5, {0}},
			{"x-tis620", "TIS620", CS_TIS620, {0}},
			{"adobe-symbol-encoding", "Symbol", CS_SYMBOL, {0}},
			{"x-dingbats", "DingBats", CS_DINGBATS, {0}},
			{"x-dectech", "DECTECH", CS_DECTECH, {0}},
			{"koi8-r", "KOI8", CS_KOI8_R, {0}},
			{"x-mac-cyrillic", "MacCyrillic", CS_MAC_CYRILLIC, {0}}, 
			{"x-mac-greek", "MacGreek", CS_MAC_GREEK, {0}}, 
			{"x-mac-turkish", "MacTurkish", CS_MAC_TURKISH, {0}}, 
			{"windows-1250", "Cp1250", CS_CP_1250, {0}},
			{"windows-1251", "Cp1251", CS_CP_1251, {0}}, /* cyrillic */
			{"windows-1253", "Cp1253", CS_CP_1253, {0}},  /* greek */
			{"UTF-8", "UTF8", CS_UTF8, {0}},
			{"UTF-7", "UTF7", CS_UTF7, {0}},
			{"ISO-10646-UCS-2", "UCS2", CS_UCS2, {0}},
			{"ISO-10646-UCS-4", "UCS4", CS_UCS4, {0}},
			{"x-imap4-modified-utf7", "", CS_IMAP4_UTF7, {0}},
			{"armscii-8", "", CS_ARMSCII8, {0}},
			{"HZ-GB-2312", "", CS_HZ, {0}},
			{"ISO-2022-CN", "", CS_ISO_2022_CN, {0}},
			{"x-gb13000", "", CS_GB13000, {0}},
			{"x-big5-plus", "", CS_BIG5_PLUS, {0}},
			{"x-UHC", "", CS_UHC, {0} }, /* cp 949 */
			{"x-cns11643-3", "", CS_CNS11643_3, {0}},
			{"x-cns11643-4", "", CS_CNS11643_4, {0}},
			{"x-cns11643-5", "", CS_CNS11643_5, {0}},
			{"x-cns11643-6", "", CS_CNS11643_6, {0}},
			{"x-cns11643-7", "", CS_CNS11643_7, {0}},
			{"x-cns11643-8", "", CS_CNS11643_8, {0}},
			{"x-cns11643-9", "", CS_CNS11643_9, {0}},
			{"x-cns11643-10", "", CS_CNS11643_10, {0}},
			{"x-cns11643-11", "", CS_CNS11643_11, {0}},
			{"x-cns11643-12", "", CS_CNS11643_12, {0}},
			{"x-cns11643-13", "", CS_CNS11643_13, {0}},
			{"x-cns11643-14", "", CS_CNS11643_14, {0}},
			{"x-cns11643-15", "", CS_CNS11643_15, {0}},
			{"x-cns11643-16", "", CS_CNS11643_16, {0}},
			{"VISCII", "", CS_VISCII, {0}},
			{"VIQR", "", CS_VIQR, {0}},
			{"KOI8-U", "", CS_KOI8_U, {0}},
			{"iso-ir-111", "", CS_ISO_IR_111, {0}},
			{"iso_8859-6-e", "", CS_8859_6_E, {0}},
			{"iso_8859-6-i", "", CS_8859_6_I, {0}},
			{"iso_8859-8-e", "", CS_8859_8_E, {0}},
			{"iso_8859-8-i", "", CS_8859_8_I, {0}},
			{"x-johab", "", CS_JOHAB, {0}}, /* CP 1361 */
			{"x-johabfont", "", CS_JOHABFONT, {0}}, /* hangterm johab font */

	/* Additional OS/2 codepages. These are IANA primary names */
			{"ibm850", "Cp850", CS_CP_850, {0}},         /* PC Latin 1 */
			{"ibm852", "Cp852", CS_CP_852, {0}},         /* PC Latin 2 */
			{"ibm855", "Cp855", CS_CP_855, {0}},         /* PC Cyrillic */
			{"ibm857", "Cp857", CS_CP_857, {0}},         /* PC Turkish */
			{"ibm862", "Cp862", CS_CP_862, {0}},         /* PC Hebrew */
			{"ibm864", "Cp864", CS_CP_864, {0}},         /* PC Arabic */
			{"ibm866", "Cp866", CS_CP_866, {0}},         /* PC Russian */
			{"ibm874", "Cp874", CS_CP_874, {0}},         /* PC Thai */
			{"windows-1257", "Cp1257", CS_CP_1257, {0}}, /* Windows Baltic */

	/* OS/2 IANA alias entries */
			{"cp850", "", CS_CP_850, {0}},               /* PC Latin 1 */
			{"cp852", "", CS_CP_852, {0}},               /* PC Latin 2 */
			{"cp857", "", CS_CP_857, {0}},               /* PC Turkish */
			{"cp862", "", CS_CP_862, {0}},               /* PC Hebrew */
			{"cp864", "", CS_CP_864, {0}},               /* PC Arabic */
			{"cp874", "", CS_CP_874, {0}},               /* PC Thai */

	/* aliases for us-ascii: */
			{"ansi_x3.4-1968", "", CS_ASCII, {0}},
			{"iso-ir-6", "", CS_ASCII, {0}},
			{"ansi_x3.4-1986", "", CS_ASCII, {0}},
			{"iso_646.irv:1991", "", CS_ASCII, {0}},
			{"ascii", "", CS_ASCII, {0}},
			{"iso646-us", "", CS_ASCII, {0}},
			{"us", "", CS_ASCII, {0}},
			{"ibm367", "", CS_ASCII, {0}},
			{"cp367", "", CS_ASCII, {0}},
			{"csASCII", "", CS_ASCII, {0}},

	/* aliases for iso_8859-1:	*/
			{"latin1", "", CS_LATIN1, {0}},
			{"iso_8859-1", "", CS_LATIN1, {0}},
			{"iso_8859-1:1987", "", CS_LATIN1, {0}},
			{"iso-ir-100", "", CS_LATIN1, {0}},
			{"l1", "", CS_LATIN1, {0}},
			{"ibm819", "", CS_LATIN1, {0}},
			{"cp819", "", CS_LATIN1, {0}},
			{"ISO-8859-1-Windows-3.0-Latin-1", "", CS_LATIN1, {0}},
			{"ISO-8859-1-Windows-3.1-Latin-1", "", CS_LATIN1, {0}},
			{"windows-1252", "Cp1252", CS_LATIN1, {0}},
			{"cp1252", "", CS_LATIN1, {0}},	/* WHATWG labels */
			{"x-cp1252", "", CS_LATIN1, {0}},
			{"iso8859-1", "", CS_LATIN1, {0}},
			{"iso88591", "", CS_LATIN1, {0}},
			{"csisolatin1", "", CS_LATIN1, {0}},
			
	/* aliases for ISO_8859-2:	*/
			{"latin2", "", CS_LATIN2, {0}},			
			{"iso_8859-2", "", CS_LATIN2, {0}},
			{"iso_8859-2:1987", "", CS_LATIN2, {0}},
			{"iso-ir-101", "", CS_LATIN2, {0}},
			{"l2", "", CS_LATIN2, {0}},											
			{"ISO-8859-2-Windows-Latin-2", "", CS_LATIN2, {0}},

	/* aliases for KS_C_5601-1987:	*/
			{"ks_c_5601-1987", "", CS_KSC5601, {0}},
			{"iso-ir-149", "", CS_KSC5601, {0}},
			{"ks_c_5601-1989", "", CS_KSC5601, {0}},
			{"ksc_5601", "", CS_KSC5601, {0}},
			{"ks_c_5601", "", CS_KSC5601, {0}},
			{"korean", "", CS_KSC5601, {0}},
			{"csKSC56011987", "", CS_KSC5601, {0}},

	/* aliases for iso-2022-kr:	*/
			{"csISO2022KR", "", CS_2022_KR, {0}},

	/* aliases for euc-kr:	*/
			{"csEUCKR", "", CS_KSC_8BIT, {0}},

	/* aliases for iso-2022-jp:	*/
			{"csISO2022JP", "", CS_JIS, {0}},

	/* aliases for iso-2022-jp-2:	*/
			{"csISO2022JP2", "", CS_JIS, {0}},

	/* aliases for GB_2312-80:	*/
			{"iso-ir-58", "", CS_GB2312, {0}},
			{"chinese", "", CS_GB2312, {0}},
			{"csISO58GB231280", "", CS_GB2312, {0}},

	/* aliases for gb2312:	*/
			{"csGB2312", "", CS_GB_8BIT, {0}},
			{"CN-GB", "", CS_GB_8BIT, {0}},  /* Simplified Chinese */
			{"CN-GB-ISOIR165", "", CS_GB_8BIT, {0}},  /* Simplified Chinese */

	/* aliases for big5:	*/
			{"csBig5", "", CS_BIG5, {0}},
			{"CN-Big5", "", CS_BIG5, {0}},  /* Traditional Chinese */

	/* aliases for iso-8859-7:	*/
			{"iso-ir-126", "", CS_8859_7, {0}},
			{"iso_8859-7", "", CS_8859_7, {0}},
			{"iso_8859-7:1987", "", CS_8859_7, {0}},
			{"elot_928", "", CS_8859_7, {0}},
			{"ecma-118", "", CS_8859_7, {0}},
			{"greek", "", CS_8859_7, {0}},
			{"greek8", "", CS_8859_7, {0}},
			{"csISOLatinGreek", "", CS_8859_7, {0}},

	/* aliases for iso-8859-5:	*/
			{"iso-ir-144", "", CS_8859_5, {0}},
			{"iso_8859-5", "", CS_8859_5, {0}},
			{"iso_8859-5:1988", "", CS_8859_5, {0}},
			{"cyrillic", "", CS_8859_5, {0}},
			{"csISOLatinCyrillic", "", CS_8859_5, {0}},

	/* aliases for jis_x0212-1990:	*/
			{"x0212", "", CS_JISX0212, {0}},
			{"iso-ir-159", "", CS_JISX0212, {0}},
			{"csISO159JISX02121990", "", CS_JISX0212, {0}},

	/* aliases for jis_x0201:	*/
			{"x0201", "", CS_JISX0201, {0}},
			{"csHalfWidthKatakana", "", CS_JISX0201, {0}},

	/* aliases for koi8-r:	*/
			{"csKOI8R", "", CS_KOI8_R, {0}},

	/* aliases for Shift_JIS:	*/
			{"x-sjis", "", CS_SJIS, {0}},
			{"ms_Kanji", "", CS_SJIS, {0}},
			{"csShiftJIS", "", CS_SJIS, {0}},
			{"Windows-31J", "", CS_SJIS, {0}},

	/* aliases for x-euc-jp:	*/
			{"Extended_UNIX_Code_Packed_Format_for_Japanese", "", CS_EUCJP, {0}},
			{"csEUCPkdFmtJapanese", "", CS_EUCJP, {0}},
			{"x-euc-jp", "", CS_EUCJP, {0}},

	/* aliases for adobe-symbol-encoding:	*/
			{"csHPPSMath", "", CS_SYMBOL, {0}},

	/* aliases for iso-8859-5-windows-latin-5:	*/
			{"csWindows31Latin5", "", CS_CP_1251, {0}},
			{"iso-8859-5-windows-latin-5", "", CS_CP_1251, {0}},
			{"x-cp1251", "", CS_CP_1251, {0}},

	/* aliases for windows-1250:	*/
			{"x-cp1250", "", CS_CP_1250, {0}},
			{"cp1250", "", CS_CP_1250, {0}},

	/* aliases for windows-1253:	*/
			{"x-cp1253", "", CS_CP_1253, {0}}, 
			{"cp1253", "", CS_CP_1253, {0}},

	/* aliases for windows-1254:	*/
			{"windows-1254", "", CS_8859_9, {0}},  /* turkish */
			{"cp1254", "", CS_8859_9, {0}},
			{"x-cp1254", "", CS_8859_9, {0}},

	/* more WHATWG labels; iso-8859-13 is windows-1257 but for a few
	 * punctuation marks */
			{"cp1251", "", CS_CP_1251, {0}},
			{"cp1257", "", CS_CP_1257, {0}},
			{"x-cp1257", "", CS_CP_1257, {0}},
			{"iso-8859-13", "", CS_CP_1257, {0}},
			{"koi8", "", CS_KOI8_R, {0}},
			{"koi", "", CS_KOI8_R, {0}},
			{"koi8_r", "", CS_KOI8_R, {0}},
			{"cp866", "", CS_CP_866, {0}},

	/* aliases for UNICODE-1-1:	*/
			{"csUnicode", "", CS_UCS2, {0}},
			{"csUnicode11", "", CS_UCS2, {0}},
			{"ISO-10646-UCS-BASIC", "", CS_UCS2, {0}},
			{"csUnicodeASCII", "", CS_UCS2, {0}},
			{"ISO-10646-Unicode-Latin1", "", CS_UCS2, {0}},
			{"csUnicodeLatin1", "", CS_UCS2, {0}},
			{"ISO-10646", "", CS_UCS2, {0}},
			{"ISO-10646-J-1", "", CS_UCS2, {0}},

	/* aliases for UNICODE-1-1-UTF-7:	*/
			{"x-UNICODE-2-0-UTF-7", "", CS_UTF7, {0}},			/* This is not in INAN */
			{"UNICODE-1-1-UTF-7", "", CS_UTF7, {0}},
			{"UNICODE-2-0-UTF-7", "", CS_UTF7, {0}},	/* Appeared in UTF-7 RFC Draft */
			{"csUnicode11UTF7", "", CS_UTF7, {0}},

	/* aliases for UNICODE-1-1-UTF-8:	*/
			{"UNICODE-1-1-UTF-8", "", CS_UTF8, {0}},
			{"utf8", "", CS_UTF8, {0}},	/* WHATWG labels */
			{"unicode11utf8", "", CS_UTF8, {0}},
			{"unicode20utf8", "", CS_UTF8, {0}},
			{"x-unicode20utf8", "", CS_UTF8, {0}},

			{"x-user-defined", "", CS_USER_DEFINED_ENCODING, {0}},											
			{"x-user-defined", "", CS_USRDEF2, {0}},											

			{"RESERVED", "", CS_DEFAULT, {0}},			/* or unknown charset		*/

	/* aliases for VISCII:	*/
			{"csVISCII", "", CS_VISCII, {0}},

	/* aliases for VIQR:	*/
			{"csVIQR", "", CS_VIQR, {0}},

	/* aliases for ISO-8859-4:	*/
			{"ISO_8859-4:1988", "", CS_8859_4, {0}},
			{"iso-ir-110", "", CS_8859_4, {0}},
			{"ISO_8859-4", "", CS_8859_4, {0}},
			{"latin4", "", CS_8859_4, {0}},
			{"l4", "", CS_8859_4, {0}},
			{"csISOLatin4", "", CS_8859_4, {0}},

	/* aliases for ISO-8859-9:	*/
			{"ISO_8859-9:1989", "", CS_8859_9, {0}},
			{"iso-ir-148", "", CS_8859_9, {0}},
			{"ISO_8859-9", "", CS_8859_9, {0}},
			{"latin5", "", CS_8859_9, {0}},
			{"l5", "", CS_8859_9, {0}},
			{"csISOLatin5", "", CS_8859_9, {0}},

	/* aliases for ISO-8859-6:	*/
			{"ISO_8859-6:1987", "", CS_8859_6, {0}},
			{"iso-ir-127", "", CS_8859_6, {0}},
			{"ISO_8859-6", "", CS_8859_6, {0}},
			{"ECMA-114", "", CS_8859_6, {0}},
			{"ASMO-708", "", CS_8859_6, {0}},
			{"arabic", "", CS_8859_6, {0}},
			{"csISOLatinArabic", "", CS_8859_6, {0}},

	/* aliases for ISO_8859-6-i:	*/
			{"csISO88596I", "", CS_8859_6_I, {0}},

	/* aliases for ISO_8859-6-e:	*/
			{"csISO88596E", "", CS_8859_6_E, {0}},

	/* aliases for ISO-8859-8:	*/
			{"iso-ir-138", "", CS_8859_8, {0}},
			{"ISO_8859-8", "", CS_8859_8, {0}},
			{"hebrew", "", CS_8859_8, {0}},
			{"csISOLatinHebrew", "", CS_8859_8, {0}},

	/* aliases for ISO_8859-8-i:	*/
			{"csISO88598I", "", CS_8859_8_I, {0}},

	/* aliases for ISO_8859-8-e:	*/
			{"csISO88598E", "", CS_8859_8_E, {0}},

	/* aliases for ISO-IR-111:	*/
			{"ECMA-cyrillic", "", CS_ISO_IR_111, {0}},
			{"csISO111ECMACyrillic", "", CS_ISO_IR_111, {0}},

			{"", 	"", CS_UNKNOWN, {0}}
};



