/* NetScorch has no JavaScript, so there are no proxy auto-config (PAC)
 * files and no cookie filter scripts: mkautocf.c, jsautocf.c and
 * jscookie.c aren't built. These stand in for them: a PAC URL is never
 * loaded, so connections use the manual proxy settings or go direct,
 * and a cookie filter script is ignored. */

#include "mkutils.h"
#include "mkgeturl.h"
#include "mkautocf.h"
#include "mkpadpac.h"
#include "../protocol/http/jscookie.h"

void NET_SetNoProxyFailover(void)
{
}

MODULE_PRIVATE Bool NET_GetNoProxyFailover(void)
{
	return FALSE;
}

PUBLIC PRBool NET_LoadingPac(void)
{
	return PR_FALSE;
}

/* -1: nothing is being loaded, so NET_GetURL carries on with the URL. */
MODULE_PRIVATE int NET_LoadProxyConfig(char *autoconf_url, URL_Struct *URL_s,
				       FO_Present_Types output_format,
				       MWContext *window_id,
				       Net_GetUrlExitFunc *exit_routine)
{
	(void)autoconf_url; (void)URL_s; (void)output_format; (void)window_id;
	(void)exit_routine;
	return -1;
}

MODULE_PRIVATE char *pacf_find_proxies_for_url(MWContext *context,
					       URL_Struct *URL_s)
{
	(void)context; (void)URL_s;
	return NULL;
}

MODULE_PRIVATE Bool pacf_get_proxy_addr(MWContext *context, char *list,
					char **ret_proxy_addr,
					u_long *ret_socks_addr,
					short *ret_socks_port)
{
	(void)context; (void)list; (void)ret_socks_addr; (void)ret_socks_port;
	if (ret_proxy_addr)
		*ret_proxy_addr = NULL;
	return FALSE;
}

/* "Whatever": the cookie is treated as if there were no filter. */
JSCFResult JSCF_Execute(MWContext *mwcontext, const char *script_name,
			JSCFCookieData *data, Bool *data_changed)
{
	(void)mwcontext; (void)script_name; (void)data;
	if (data_changed)
		*data_changed = FALSE;
	return JSCF_whatever;
}

void JSCF_Cleanup(void)
{
}
