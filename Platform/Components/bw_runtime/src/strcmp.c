/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : strcmp.c
Description : C library string comparison.
History:
***************************************************************************/

#include <string.h>

/* The bundled newlib-nano strcmp uses ARM instructions in its Thumb library. */
int strcmp( const char * left, const char * right )
{
    while( ( *left != '\0' ) && ( *left == *right ) )
    {
        left++;
        right++;
    }
    return ( unsigned char ) *left - ( unsigned char ) *right;
}
