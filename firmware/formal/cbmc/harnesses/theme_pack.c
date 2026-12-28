#include "theme_pack.h"
#include "formal.h"

void harness(void)
{
    ThemePack pack;
    formal_card_fill();
    if (!theme_pack_open(&pack, formal_card_source(), formal_card_size, THEME_PACK_COMPLETE)) {
        return;
    }
    __CPROVER_assert(pack.asset_count <= THEME_PACK_MAX_ASSETS,
                     "an accepted pack names few assets");
    const ThemeCheck *check = &pack.check;
    __CPROVER_assert(check->offset == check->end &&
                         check->end + check->signature == formal_card_size,
                     "the complete check covers the unsigned bytes and accounts for the signature");
    __CPROVER_assert(check->asset == pack.asset_count && check->row == 0,
                     "all accepted assets have been checked through their last row");
    if (pack.asset_count != 0) {
        __CPROVER_assert(check->current.offset <= check->end &&
                             check->current.bytes <= check->end - check->current.offset,
                         "the final checked asset is inside the payload");
    }
    __CPROVER_assert(pack.name[THEME_PACK_NAME_BYTES - 1] == '\0',
                     "the name ends inside its field");
    __CPROVER_assert(pack.version[31] == '\0', "the version ends inside its field");
}
