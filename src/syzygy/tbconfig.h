/*
 * tbconfig.h
 * (C) 2015 basil, all rights reserved,
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 * DEALINGS IN THE SOFTWARE.
 */

#ifndef TBCONFIG_H
#define TBCONFIG_H

/****************************************************************************/
/* BUILD CONFIG:                                                            */
/****************************************************************************/

// Disable threading; the engine probes at root in a single thread.
#define TB_NO_THREADS

#ifdef _MSC_VER
#include <intrin.h>
#include <stdint.h>
static __forceinline unsigned tb_custom_lsb(uint64_t v) {
    unsigned long idx;
    _BitScanForward64(&idx, v);
    return (unsigned)idx;
}
#define TB_CUSTOM_POP_COUNT(x)   __popcnt64(x)
#define TB_CUSTOM_LSB(x)         tb_custom_lsb(x)
#define TB_CUSTOM_BSWAP32(x)     _byteswap_ulong(x)
#define TB_CUSTOM_BSWAP64(x)     _byteswap_uint64(x)
#endif

#endif
