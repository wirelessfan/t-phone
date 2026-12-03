/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bw_mini_printf.c
Description : Lightweight formatted output for AP and Recovery.
History:
***************************************************************************/

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Keep this implementation freestanding:
 * - no libc dependencies
 * - provide weak hooks for output + optional locking
 */

__attribute__((weak)) void rtos_putchar(int ch)
{
    (void)ch;
}

__attribute__((weak)) void rtos_printf_init(void) {}
__attribute__((weak)) void rtos_printf_lock(void) {}
__attribute__((weak)) void rtos_printf_unlock(void) {}

static int out_ch(int ch)
{
    static int previous;

    if ((ch == '\n') && (previous != '\r'))
    {
        rtos_putchar('\r');
    }
    rtos_putchar(ch);
    previous = ch;
    return 1;
}

static int out_str(const char *s)
{
    int n = 0;
    if (!s)
    {
        s = "(null)";
    }
    while (*s)
    {
        n += out_ch((unsigned char)*s++);
    }
    return n;
}

static int out_repeat(char ch, unsigned count)
{
    int n = 0;
    while (count--)
    {
        n += out_ch((unsigned char)ch);
    }
    return n;
}

static unsigned u64_to_str(uint64_t v, unsigned base, int uppercase, char *buf, unsigned buf_len)
{
    const char *digits_l = "0123456789abcdef";
    const char *digits_u = "0123456789ABCDEF";
    const char *digits = uppercase ? digits_u : digits_l;

    unsigned idx = 0;
    if (buf_len == 0)
    {
        return 0;
    }

    if (v == 0)
    {
        buf[idx++] = '0';
        return idx;
    }

    while (v && idx < buf_len)
    {
        buf[idx++] = digits[(unsigned)(v % base)];
        v /= base;
    }

    return idx;
}

static int out_u64(uint64_t v, unsigned base, int uppercase, unsigned width, char pad)
{
    char tmp[32];
    unsigned len = u64_to_str(v, base, uppercase, tmp, (unsigned)sizeof(tmp));
    int n = 0;

    if (width > len)
    {
        n += out_repeat(pad, width - len);
    }

    while (len--)
    {
        n += out_ch((unsigned char)tmp[len]);
    }

    return n;
}

static int out_i64(int64_t v, unsigned width, char pad)
{
    int n = 0;
    uint64_t mag;

    if (v < 0)
    {
        n += out_ch('-');
        mag = (uint64_t)(-(v + 1)) + 1u;
        if (width)
        {
            width--;
        }
    }
    else
    {
        mag = (uint64_t)v;
    }

    n += out_u64(mag, 10u, 0, width, pad);
    return n;
}

int printf_impl(const char *fmt, va_list ap)
{
    int n = 0;

    for (const char *p = fmt; *p; ++p)
    {
        if (*p != '%')
        {
            n += out_ch((unsigned char)*p);
            continue;
        }

        ++p;
        if (!*p)
        {
            break;
        }

        char pad = ' ';
        unsigned width = 0;
        int left_align = 0;
        int alt_form = 0;

        /* Parse flags: '-', '#', '0' (in any order) */
        for (;;)
        {
            if (*p == '-') { left_align = 1; ++p; }
            else if (*p == '#') { alt_form = 1; ++p; }
            else if (*p == '0') { pad = '0'; ++p; }
            else { break; }
        }
        if (left_align) { pad = ' '; } /* '-' overrides '0' */

        while (*p >= '0' && *p <= '9')
        {
            width = (width * 10u) + (unsigned)(*p - '0');
            ++p;
        }

        int long1 = 0;
        int long2 = 0;
        if (*p == 'l')
        {
            long1 = 1;
            ++p;
            if (*p == 'l')
            {
                long2 = 1;
                ++p;
            }
        }

        if (!*p)
        {
            break;
        }

        switch (*p)
        {
        case '%':
            n += out_ch('%');
            break;
        case 'c':
            n += out_ch(va_arg(ap, int));
            break;
        case 's':
        {
            const char *sv = va_arg(ap, const char *);
            if (left_align && width > 0)
            {
                unsigned slen = 0;
                const char *tp = sv ? sv : "(null)";
                while (*tp) { slen++; tp++; }
                n += out_str(sv);
                if (slen < width) { n += out_repeat(' ', width - slen); }
            }
            else
            {
                n += out_str(sv);
            }
            break;
        }
        case 'd':
        case 'i':
            if (long2)
            {
                n += out_i64(va_arg(ap, long long), width, pad);
            }
            else if (long1)
            {
                n += out_i64(va_arg(ap, long), width, pad);
            }
            else
            {
                n += out_i64(va_arg(ap, int), width, pad);
            }
            break;
        case 'u':
            if (long2)
            {
                n += out_u64((uint64_t)va_arg(ap, unsigned long long), 10u, 0, width, pad);
            }
            else if (long1)
            {
                n += out_u64((uint64_t)va_arg(ap, unsigned long), 10u, 0, width, pad);
            }
            else
            {
                n += out_u64((uint64_t)va_arg(ap, unsigned int), 10u, 0, width, pad);
            }
            break;
        case 'x':
        case 'X':
        {
            int uppercase = (*p == 'X') ? 1 : 0;
            uint64_t uv;
            if (long2)
                uv = (uint64_t)va_arg(ap, unsigned long long);
            else if (long1)
                uv = (uint64_t)va_arg(ap, unsigned long);
            else
                uv = (uint64_t)va_arg(ap, unsigned int);
            if (alt_form)
            {
                /* '0x'/'0X' prefix: for zero-pad, prefix comes first */
                n += out_ch('0');
                n += out_ch(uppercase ? 'X' : 'x');
                n += out_u64(uv, 16u, uppercase, (width >= 2u) ? width - 2u : 0u, pad);
            }
            else
            {
                n += out_u64(uv, 16u, uppercase, width, pad);
            }
            break;
        }
        case 'p':
        {
            uintptr_t v = (uintptr_t)va_arg(ap, void *);
            n += out_str("0x");
            n += out_u64((uint64_t)v, 16u, 0, (unsigned)(sizeof(void *) * 2u), '0');
            break;
        }
        default:
            n += out_ch('%');
            n += out_ch((unsigned char)*p);
            break;
        }
    }

    return n;
}

__attribute__((weak)) int rtos_vprintf(const char *fmt, va_list ap)
{
    int n;

    rtos_printf_lock();
    n = printf_impl(fmt, ap);
    rtos_printf_unlock();
    return n;
}

int vprintf(const char *fmt, va_list ap)
{
    return rtos_vprintf(fmt, ap);
}

int printf(const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = rtos_vprintf(fmt, ap);
    va_end(ap);
    return n;
}
