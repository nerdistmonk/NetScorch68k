/* The Open Transport 68k client libraries (libOpenTransport.a) pull in C++
   internals (TNativeProvider) that call Shared Library Manager dispatchers
   Retro68 does not ship. Applications never reach them: the plain C entry
   points (OTBind, OTSnd, ...) use __SLM11FuncDispatch, which does exist.
   These only satisfy the linker; if one is ever called, stop loudly. */
#include <Debugging.h>
#include <Processes.h>

/* the OT libraries reference these as plain globals */
#ifndef OT_NO_ERRNO /* nsprglue.c already defines these */
int errno;
int t_errno;
#endif

static void never(void) { DebugStr((ConstStr255Param)"\pOT SLM dispatcher called"); ExitToShell(); }

void __SLM11VTableDispatch(void) { never(); }
void __SLM11ExtblDispatch(void) { never(); }
void __SLM11ConstructorDispatch(void) { never(); }
void __SLM11DestructorDispatch(void) { never(); }
void __dl__FPv(void * /*p*/) { never(); }
