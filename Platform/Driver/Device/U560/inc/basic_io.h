#ifndef BASIC_IO_H
#define BASIC_IO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

static inline uint32_t io_in32(uint32_t addr)
{
    return *(volatile uint32_t *)addr;
}

static inline void io_out32(uint32_t addr, uint32_t value)
{
    *(volatile uint32_t *)addr = value;
}

int io_printf(const char *fmt, ...);
void io_output_set_enabled(uint32_t enabled);
uint32_t io_output_enabled(void);
void usleep(uint32_t usec);

#ifdef __cplusplus
}
#endif

#endif /* BASIC_IO_H */
