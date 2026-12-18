/* Handlers missing from cmd/stubfe's context function table. */
int STUBFE_MeasureText(void * /*context*/, void * /*text*/, short * /*charLocs*/) { return 0; }
void STUBFE_CreateEmbedWindow(void * /*context*/, void * /*app*/) {}
void STUBFE_SaveEmbedWindow(void * /*context*/, void * /*app*/) {}
void STUBFE_RestoreEmbedWindow(void * /*context*/, void * /*app*/) {}
void STUBFE_DestroyEmbedWindow(void * /*context*/, void * /*app*/) {}
void STUBFE_InvalidateEntireTableOrCell(void * /*context*/, void * /*element*/) {}
void STUBFE_DisplayAddRowOrColBorder(void * /*context*/, void * /*r*/, char /*bErase*/) {}
void STUBFE_UpdateEnableStates(void * /*context*/) {}
void STUBFE_GetDefaultBackgroundColor(void * /*context*/, void * /*color*/) {}
