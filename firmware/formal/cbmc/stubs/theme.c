#include "formal.h"
#include "gfx/art_codec.h"
#include "theme_signature.h"

bool theme_signature_inspect(ByteSource source, uint32_t end, uint32_t length, bool *verified)
{
    (void)source;
    (void)end;
    (void)length;
    __CPROVER_assert(__CPROVER_w_ok(verified, sizeof *verified), "the verdict is writable");
    *verified = nondet_bool();
    return nondet_bool();
}

// Model the external row decoder at the reader boundary.
bool art_row_check(ArtRow row, uint8_t codec, uint32_t entries, bool alpha)
{
    (void)codec;
    (void)alpha;
    __CPROVER_assert(__CPROVER_same_object(row.at, row.end) && row.end > row.at &&
                         row.end - row.at <= ART_ROW_MAX_BYTES &&
                         __CPROVER_r_ok(row.at, (size_t)(row.end - row.at)),
                     "the decoder receives a bounded readable row");
    __CPROVER_assert(row.width > 0 && row.width <= 480 && entries <= ART_PALETTE_MAX,
                     "row dimensions and palette fit the decoder");
    return nondet_bool();
}
