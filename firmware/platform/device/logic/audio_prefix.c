#include "device/audio_prefix.h"

#include <stddef.h>

#include "core/bytes.h"

static uint32_t id3_step(const uint8_t *head, uint32_t available)
{
    uint8_t version = head[3];
    bool footer = (head[5] & 0x10u) != 0;
    if (head[0] != 'I' || head[1] != 'D' || head[2] != '3' || version < 2 || version > 4 ||
        head[4] == 0xFF || (footer && version != 4) ||
        ((head[6] | head[7] | head[8] | head[9]) & 0x80u) != 0) {
        return 0;
    }
    uint32_t step = 10u + bytes_synchsafe(head + 6) + (footer ? 10u : 0u);
    return step <= available ? step : 0;
}

uint32_t audio_prefix_offset(FlacInput input)
{
    uint32_t offset = 0;
    uint8_t head[32];
    for (uint32_t count = 0; count < 8 && offset <= input.size && input.size - offset >= 10u &&
                             input.read(input.context, offset, head, 10u);
         count++) {
        uint32_t step = id3_step(head, input.size - offset);
        if (step == 0) {
            break;
        }
        offset += step;
    }
    if (offset <= input.size && input.size - offset >= sizeof head &&
        input.read(input.context, offset, head, sizeof head) && bytes_le32(head) == 0x54455041u &&
        bytes_le32(head + 4) == 0x58454741u && bytes_le32(head + 8) == 2000u &&
        (bytes_le32(head + 20) & 0x20000000u) != 0) {
        uint32_t size = bytes_le32(head + 12);
        offset += size <= input.size - offset - sizeof head ? (uint32_t)sizeof head + size : 0u;
    }
    return offset;
}
