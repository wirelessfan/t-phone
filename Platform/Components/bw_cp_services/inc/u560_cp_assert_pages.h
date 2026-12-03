/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_cp_assert_pages.h
Description : Ordering of pages in CP assertion reports.
History:
***************************************************************************/

#ifndef U560_CP_ASSERT_PAGES_H
#define U560_CP_ASSERT_PAGES_H
#include <stdint.h>

/* Copy four complete 8 KiB pages, oldest first. CPLOG PHY uses frame word2
 * for time, PS uses word3. Unknown/empty pages go last, retaining their bytes.
 */
void u560_cp_assert_order_pages(uint8_t *dst, const uint8_t *src, unsigned time_offset);
#endif
