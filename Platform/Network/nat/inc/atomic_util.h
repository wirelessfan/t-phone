/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : atomic_util.h
Description : Atomic operations for the NAT module.
History:
***************************************************************************/

/*
 * Atomic utility functions and macros for NAT module
 */

#ifndef ATOMIC_UTIL_H
#define ATOMIC_UTIL_H

#include "arm_pseudo_asm.h"

/**
 * Software variable lock macro - placeholder for atomic operations
 * In a real implementation, this would provide mutual exclusion
 */
#define BW_SWVAR_LOCK()     uint32_t currmask; currmask = mfcpsr();mtcpsr(currmask | 0xC0) // Disable interrupts
#define BW_SWVAR_UNLOCK()   mtcpsr(currmask);

// #define BW_SWVAR_LOCK()     do { /* atomic unlock */ } while(0)
// #define BW_SWVAR_UNLOCK()   do { /* atomic unlock */ } while(0)


#endif /* ATOMIC_UTIL_H */
