#pragma once
/**
 * gzip member -> raw bytes, for the index inside a PMTiles map pack (hx_pmtiles.h). Nothing else in Hoptics needs
 * to decompress anything, so this is deliberately the smallest thing that does the job.
 *
 * The inflating itself is puff (hoptics/ui/map/puff/, Mark Adler's reference implementation, zlib licence):
 * it allocates nothing, keeps under 2 KB of stack, and is written to be read and checked rather than to be fast,
 * which suits a few KB of index per map view. The gzip wrapper around the deflate stream is parsed here.
 *
 * SECURITY: the map pack comes off a card someone else may have written, so the header fields, the stored length
 * and the CRC are all treated as claims. Output never passes the caller's buffer, the trailer's CRC32 and length
 * are both checked before the bytes are handed back, and a member that is truncated, uses a method or flag this
 * does not implement, or carries padding after it is refused rather than half-accepted. MIT licence.
 */
#include <stddef.h>
#include <stdint.h>

namespace hoptics
{

// Unpacks one gzip member. *outLen is the room available going in, and the byte count coming out.
// False (with *outLen 0) if it is not a gzip member this understands, does not fit, or fails its CRC.
bool gunzip(const uint8_t *in, size_t inLen, uint8_t *out, size_t *outLen);

// CRC32 as gzip uses it, exposed for the tests.
uint32_t crc32z(const uint8_t *data, size_t len);

} // namespace hoptics
