/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : recovery_bzip2_port.c
Description : bzip2 platform support for Recovery.
History:
***************************************************************************/

#include "bzip2/bzlib.h"

void bz_internal_error(int errcode)
{
    (void)errcode;
    for (;;) {
    }
}
