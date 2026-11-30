#include "bzip2/bzlib.h"

void bz_internal_error(int errcode)
{
    (void)errcode;
    for (;;) {
    }
}
