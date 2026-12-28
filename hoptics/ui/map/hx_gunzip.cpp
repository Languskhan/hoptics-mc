// gzip member -> raw bytes. See hx_gunzip.h. MIT licence; the inflate itself is puff/ (zlib licence).
#include "hx_gunzip.h"

#include <string.h>

extern "C" {
#include "puff/puff.h"
}

namespace hoptics
{
namespace
{
// gzip (RFC 1952) header flags
constexpr uint8_t kFhcrc = 1 << 1, kFextra = 1 << 2, kFname = 1 << 3, kFcomment = 1 << 4, kReserved = 0xe0;
constexpr size_t kMinMember = 18; // 10-byte header + at least one deflate byte + 8-byte trailer

uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

// Skips a NUL-terminated field, returning false if it runs off the end.
bool skipString(const uint8_t *in, size_t inLen, size_t *pos)
{
    while (*pos < inLen)
        if (in[(*pos)++] == 0)
            return true;
    return false;
}
} // namespace

uint32_t crc32z(const uint8_t *data, size_t len)
{
    // bitwise, no table: a few KB of index per map view does not need the 1 KB table
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < len; i++) {
        c ^= data[i];
        for (int k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xedb88320u & (uint32_t)(-(int32_t)(c & 1)));
    }
    return ~c;
}

bool gunzip(const uint8_t *in, size_t inLen, uint8_t *out, size_t *outLen)
{
    const size_t room = outLen ? *outLen : 0;
    if (outLen)
        *outLen = 0;
    if (!in || !out || !outLen || room == 0 || inLen < kMinMember)
        return false;
    if (in[0] != 0x1f || in[1] != 0x8b || in[2] != 8) // magic, and deflate is the only method gzip defines
        return false;
    const uint8_t flg = in[3];
    if (flg & kReserved) // reserved bits set: a member this does not understand
        return false;

    size_t pos = 10; // fixed header: magic, method, flags, mtime, extra flags, OS
    if (flg & kFextra) {
        if (pos + 2 > inLen)
            return false;
        const size_t xlen = (size_t)in[pos] | ((size_t)in[pos + 1] << 8);
        pos += 2;
        if (xlen > inLen - pos)
            return false;
        pos += xlen;
    }
    if ((flg & kFname) && !skipString(in, inLen, &pos))
        return false;
    if ((flg & kFcomment) && !skipString(in, inLen, &pos))
        return false;
    if (flg & kFhcrc) {
        if (pos + 2 > inLen)
            return false;
        pos += 2; // a header CRC16 we do not check: the whole payload's CRC32 below covers what matters
    }
    if (pos + 8 >= inLen) // nothing left for both a deflate stream and the trailer
        return false;

    const uint8_t *deflated = in + pos;
    const size_t deflatedLen = inLen - pos - 8; // the last 8 bytes are CRC32 then ISIZE
    const uint8_t *trailer = in + inLen - 8;

    unsigned long destLen = (unsigned long)room;
    unsigned long srcLen = (unsigned long)deflatedLen;
    // puff writes at most destLen bytes and tells us how many it used of each side
    if (puff(out, &destLen, deflated, &srcLen) != 0)
        return false;
    if (srcLen != deflatedLen)
        return false; // bytes left over after the deflate stream: not a plain single member

    const size_t got = (size_t)destLen;
    if (got > room)
        return false; // puff should never do this; refuse rather than trust it
    if ((uint32_t)got != le32(trailer + 4))
        return false; // ISIZE disagrees with what came out
    if (crc32z(out, got) != le32(trailer))
        return false; // the bytes are not the bytes it was packed from

    *outLen = got;
    return true;
}

} // namespace hoptics
