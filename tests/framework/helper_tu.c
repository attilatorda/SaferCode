/* Uses the library from a second .c file, to prove that state is shared. */
#include "sc_test.h"
#include "sc_log.h"
#include "sc_raii.h"
#include "helper_classes.h"

void *helper_alloc(size_t size)        { return SC_ALLOC(size); }
void  helper_free(void *ptr)           { SC_FREE(ptr); }
void *helper_ctx_alloc(size_t size)    { return ALLOC(size); }
void  helper_ctx_free(void *ptr)       { FREE(ptr); }
void  helper_log(const char *text)     { sc_log_message(SC_LOG_ERROR, "%s", text); }
void  helper_panic(const char *text)   { SC_PANIC(text); }

int helper_is_dog(void *object) { return SC_ISA(object, dog); }
const char *helper_speak(void *object) {
    speaker s = SC_OBJ_AS(object, speaker);
    return SC_CALL(s, speak);
}
int helper_grow(void *object, int by) {
    grow_t data = { by };
    return SC_MSG_SEND(object, grow, &data);
}
int helper_collar_weight(void *object) {
    collar *c = SC_GET_COMPONENT(object, collar);
    return c ? c->weight : -1;
}
