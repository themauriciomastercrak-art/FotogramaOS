/* Con BZ_NO_STDIO la biblioteca pide esta función; solo se llama ante un error interno suyo. */
#include <stdlib.h>
void bz_internal_error(int code) { (void)code; abort(); }
