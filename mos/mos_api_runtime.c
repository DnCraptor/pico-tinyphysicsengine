/*
 * Minimal native runtime for murmulator-os2 (RP2350 / Cortex-M33).
 *
 * murmulator-os2 has no m-os-api-sdtfn.h/m-os-api-math.h headers; instead its
 * API ships m-os-api-math.c and m-os-api-sdtfn.c. The stock sdtfn.c reports
 * the header API version, which is newer than some M-OS2 firmwares accept.
 * This file provides the same small runtime surface and requests API v30,
 * which is supported by M-OS2 2.5.x and 2.6.x. m-os-api-math.c is still
 * compiled from MOS_ROOT/api for the 64-bit/soft-float compiler helpers.
 */
#include "m-os-api.h"

#ifndef MOS_REQUIRED_API_VERSION
#define MOS_REQUIRED_API_VERSION 30
#endif

#ifndef UF2_MODE
volatile bool marked_to_exit;

int __required_m_api_verion(void)
{
    return MOS_REQUIRED_API_VERSION;
}

int signal(void)
{
    marked_to_exit = true;
    return 0;
}
#endif

void *memset(void *p, int v, size_t sz)
{
    return __memset(p, v, sz);
}

void *memcpy(void *__restrict dst, const void *__restrict src, size_t sz)
{
    typedef void *(*fn_ptr_t)(void *, const void *, size_t);

    return ((fn_ptr_t)_sys_table_ptrs[167])(dst, src, sz);
}

void *memmove(void *dst, const void *src, size_t sz)
{
    typedef void *(*fn_ptr_t)(void *, const void *, size_t);

    return ((fn_ptr_t)_sys_table_ptrs[232])(dst, src, sz);
}

char *strcpy(char *dst, const char *src)
{
    typedef char *(*fn_ptr_t)(char *, const char *);

    return ((fn_ptr_t)_sys_table_ptrs[60])(dst, src);
}

char *strcat(char *dst, const char *src)
{
    typedef char *(*fn_ptr_t)(char *, const char *);

    return ((fn_ptr_t)_sys_table_ptrs[252])(dst, src);
}
