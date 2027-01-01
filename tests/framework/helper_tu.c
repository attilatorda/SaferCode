/* Uses the library from a second .c file, to prove that state is shared. */
#include "sc_test.h"
#include "sc_log.h"
#include "sc_raii.h"

void *helper_alloc(size_t size)        { return SC_ALLOC(size); }
void  helper_free(void *ptr)           { SC_FREE(ptr); }
void *helper_ctx_alloc(size_t size)    { return ALLOC(size); }
void  helper_ctx_free(void *ptr)       { FREE(ptr); }
void  helper_log(const char *text)     { sc_log_message(SC_LOG_ERROR, "%s", text); }
void  helper_panic(const char *text)   { SC_PANIC(text); }
