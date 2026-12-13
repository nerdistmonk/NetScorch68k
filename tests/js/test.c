#include <stdio.h>
#include <string.h>
#include "jsapi.h"

static JSClass global_class = {
	"global", 0, JS_PropertyStub, JS_PropertyStub, JS_PropertyStub, JS_PropertyStub,
	JS_EnumerateStub, JS_ResolveStub, JS_ConvertStub, JS_FinalizeStub
};

static void run(JSContext *cx, JSObject *glob, const char *src)
{
	jsval rv;
	JSString *s;
	if (JS_EvaluateScript(cx, glob, src, strlen(src), "test", 1, &rv)) {
		s = JS_ValueToString(cx, rv);
		printf("%s => %s\n", src, s ? JS_GetStringBytes(s) : "(null)");
	} else
		printf("%s => ERROR\n", src);
}

int main(void)
{
	JSRuntime *rt;
	JSContext *cx;
	JSObject *glob;

	printf("JS test\n");
	rt = JS_NewRuntime(1024 * 1024);
	cx = rt ? JS_NewContext(rt, 8192) : 0;
	glob = cx ? JS_NewObject(cx, &global_class, 0, 0) : 0;
	if (!glob || !JS_InitStandardClasses(cx, glob)) {
		printf("init FAILED\n");
	} else {
		run(cx, glob, "1 + 2 * 3");
		run(cx, glob, "'Net' + 'Scorch' + (6 * 8)");
		run(cx, glob, "function fib(n){return n<2?n:fib(n-1)+fib(n-2)} fib(15)");
		run(cx, glob, "var a=[3,1,2]; a.sort().join('-')");
		run(cx, glob, "Math.sqrt(2)");
		run(cx, glob, "1/4");
		run(cx, glob, "1/3");
		run(cx, glob, "Math.sqrt(4)");
		run(cx, glob, "Math.sqrt(2) * 1000");
		run(cx, glob, "Math.floor(2.7)");
		run(cx, glob, "parseFloat('2.5') + 1");
		run(cx, glob, "'abcabc'.replace(/b/g, 'X')");
	}
	if (cx) JS_DestroyContext(cx);
	if (rt) JS_DestroyRuntime(rt);
	printf("DONE\npress Return to quit\n");
	getchar();
	return 0;
}
