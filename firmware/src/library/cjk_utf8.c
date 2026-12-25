#include "library/cjk_tables.h"

static const uint32_t SHORTEST[4] = {0, 0x80, 0x800, 0x10000};

bool cjk_utf8_valid(const uint8_t *text, uint32_t length)
{
    for (uint32_t index = 0; index < length;) {
        uint32_t lead = text[index++];
        uint32_t extra = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : lead >= 0xC0 ? 1 : 0;
        uint32_t code_point = lead & (0x7Fu >> extra);
        if ((lead & 0xC0) == 0x80 || extra > length - index) {
            return false;
        }
        for (uint32_t count = 0; count < extra; count++) {
            uint32_t next = text[index++];
            if ((next & 0xC0) != 0x80) {
                return false;
            }
            code_point = code_point << 6 | (next & 0x3F);
        }
        if (code_point < SHORTEST[extra] || code_point > 0x10FFFF || code_point >> 11 == 0x1B) {
            return false;
        }
    }
    return true;
}
