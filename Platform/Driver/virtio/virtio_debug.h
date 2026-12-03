/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : virtio_debug.h
Description : Virtio driver debugging support.
History:
***************************************************************************/

#ifndef VIRTIO_DEBUG_H
#define VIRTIO_DEBUG_H

#include <stdio.h>

#ifndef VIRTIO_INIT_LOG_ENABLE
#define VIRTIO_INIT_LOG_ENABLE 0
#endif

#if defined(VIRTIO_INIT_LOG_ENABLE) && (VIRTIO_INIT_LOG_ENABLE != 0)
#define VIRTIO_INIT_LOG(fmt, ...) \
    do \
    { \
        printf(fmt "\r\n", ##__VA_ARGS__); \
    } while (0)
#else
#define VIRTIO_INIT_LOG(...) \
    do \
    { \
    } while (0)
#endif

#endif /* VIRTIO_DEBUG_H */
