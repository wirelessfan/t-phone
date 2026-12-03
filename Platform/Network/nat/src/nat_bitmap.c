/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : nat_bitmap.c
Description : Bitmap allocator for NAT resources.
History:
***************************************************************************/

#include "nat_bitmap.h"
#include "atomic_util.h"

/*******************************************
 * @brief  获取数据中最低位的1的位置
 * @param[in] para1:xxx
 * @return 
 * @author   ben
 * @date     2022.2.7
 *******************************************/
static uint32_t Math_get_lsb(uint32_t data)
{
    if (!data)
    {
        return 0;
    }

    return (uint32_t)__builtin_ctz(data);
}

#if defined(CONFIG_NET_NAT) && defined(CONFIG_NET_NAT_HASH)

Bitmap g_nat_bitmap = 
{
  .bitmap = {0},
};

typedef struct nat_entry_buf {
  union {
    ipv4_nat_entry_t ipv4;
    ipv6_nat_entry_t ipv6;
  } nat_entry;
  uint8_t type;
} nat_entry_buf_t;

nat_entry_buf_t g_nat_entry_buf[MAX_ENTRY_NUM];


// 初始化位图
void nat_init_bitmap(uint32_t num_buf) {

    g_nat_bitmap.num_buf = num_buf;
    g_nat_bitmap.uesd_buf = 0;

}

// 分配内存块
void *nat_allocate_block(uint32_t ip_type)
{
    uint32_t i = 0;
    void *block = NULL;

BW_SWVAR_LOCK();
    for (i = 0; i < NUM_BITMAP; i++)
    {
        if (g_nat_bitmap.bitmap[i] != 0xFFFFFFFF)
        {
            uint32_t bit_index = Math_get_lsb(~g_nat_bitmap.bitmap[i]);
            uint32_t buf_index = (i << 5) + bit_index;

            g_nat_bitmap.bitmap[i] |= (1U << bit_index);
            g_nat_bitmap.uesd_buf++;

            // io_printf("buf_idx:%d, blk_idx:%d, bit_idx:%d, uesd_buf:%d, ",buf_index, i, bit_index, g_nat_bitmap.uesd_buf);
            g_nat_entry_buf[buf_index].type = ip_type;
            block = &g_nat_entry_buf[buf_index].nat_entry;
            break;
        }
    }
BW_SWVAR_UNLOCK();

    if (block != NULL)
    {
        return block;
    }

    io_printf("nat_allocate_error\n");
    // COM_ASSERT(0);

    return NULL;
}

// 释放内存块
void nat_free_block(void *buf_addr)
{
  uint32_t i = 0;
  uint32_t buf_index = 0;
  uint32_t block_index = 0;
  uint32_t bit_index = 0;
  uint32_t bit;

BW_SWVAR_LOCK();
  for(i = 0; i < MAX_ENTRY_NUM; i++)
  {
    if (&g_nat_entry_buf[i].nat_entry == buf_addr)
    {
      buf_index = i;
      break;
    }
  }

  if (i >= MAX_ENTRY_NUM)
  {
    BW_SWVAR_UNLOCK();
    return;
  }

  block_index = buf_index >> 5;
  bit_index = buf_index & 0x1F;
  bit = 1u << bit_index;

  if ((g_nat_bitmap.bitmap[block_index] & bit) != 0u)
  {
    g_nat_entry_buf[buf_index].type = 0;
    g_nat_bitmap.bitmap[block_index] &= ~bit;
    g_nat_bitmap.uesd_buf--;
  }
BW_SWVAR_UNLOCK();

  // io_printf("buf_idx:%d, blk_idx:%d, bit_idx:%d, uesd_buf:%d\n", buf_index, block_index, bit_index, g_nat_bitmap.uesd_buf);

}

void nat_free_blocks(uint32_t ip_type)
{
  uint32_t block_index;
  uint32_t freed = 0u;

BW_SWVAR_LOCK();
  for (block_index = 0u; block_index < NUM_BITMAP; block_index++)
  {
    uint32_t allocated = g_nat_bitmap.bitmap[block_index];

    while (allocated != 0u)
    {
      uint32_t bit_index = Math_get_lsb(allocated);
      uint32_t bit = 1u << bit_index;
      uint32_t buf_index =
        (block_index << ENTRY_PER_UINT32_BITS) + bit_index;

      allocated &= ~bit;
      if (g_nat_entry_buf[buf_index].type == (uint8_t)ip_type)
      {
        g_nat_bitmap.bitmap[block_index] &= ~bit;
        g_nat_entry_buf[buf_index].type = 0u;
        freed++;
      }
    }
  }

  if (freed <= g_nat_bitmap.uesd_buf)
  {
    g_nat_bitmap.uesd_buf -= freed;
  }
  else
  {
    g_nat_bitmap.uesd_buf = 0u;
  }
BW_SWVAR_UNLOCK();
}

// 销毁位图
void nat_deinit_bitmap()
{

}

#endif
