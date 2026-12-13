/* Link-only stand-ins so the NSPR thread test links. None of these are meant
   to be called: they only satisfy references from NSPR's socket, file and
   dynamic-loading code, which the test never reaches. They are NOT
   implementations (wrong calling convention, always fail).
   No system headers on purpose. */
#define STUB(name) long name(void) { return -1; }

#ifndef REAL_OT
/* Open Transport (needs working SLM dispatch glue, not available here) */
STUB(CLOSEOPENTRANSPORT)
STUB(INITOPENTRANSPORT)
STUB(OTACCEPT)
STUB(OTASYNCOPENENDPOINT)
STUB(OTBIND)
STUB(OTCLOSEPROVIDER)
STUB(OTCONNECT)
STUB(OTCOUNTDATABYTES)
STUB(OTCREATECONFIGURATION)
STUB(OTGETENDPOINTSTATE)
STUB(OTGETPROTADDRESS)
STUB(OTINETGETINTERFACEINFO)
STUB(OTINETHOSTTOSTRING)
STUB(OTINETSTRINGTOADDRESS)
STUB(OTINETSTRINGTOHOST)
STUB(OTINSTALLNOTIFIER)
STUB(OTLISTEN)
STUB(OTLOOK)
STUB(OTOPENINTERNETSERVICES)
STUB(OTOPTIONMANAGEMENT)
STUB(OTRCV)
STUB(OTRCVCONNECT)
STUB(OTRCVDISCONNECT)
STUB(OTRCVORDERLYDISCONNECT)
STUB(OTRCVUDATA)
STUB(OTRCVUDERR)
STUB(OTREMOVENOTIFIER)
STUB(OTSETASYNCHRONOUS)
STUB(OTSETNONBLOCKING)
STUB(OTSND)
STUB(OTSNDORDERLYDISCONNECT)
STUB(OTSNDUDATA)
#endif

/* NSPR's allocator (lib/macmem) is not in this source drop, only its headers,
   so there is nothing to initialise; NSPR falls back to the C library malloc. */
void MacintoshInitializeMemory(void) { }
