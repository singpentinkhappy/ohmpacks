/* Not part of libbzip2: with BZ_NO_STDIO the program using it supplies this
   function, called only when the library finds a bug in itself. */
#include <stdlib.h>

void bz_internal_error(int errcode);
void bz_internal_error(int errcode)
{
    (void) errcode;
    abort();
}
