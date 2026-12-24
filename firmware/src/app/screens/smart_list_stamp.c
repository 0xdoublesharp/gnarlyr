#include "smart_list_stamp.h"

#include <stddef.h>

uint32_t smart_list_hidden_stamp(const LibraryHidden *hidden)
{
    uint32_t stamp = 0;
    for (uint16_t index = 0; hidden != NULL && index < hidden->count; index++) {
        stamp = stamp * 31 + hidden->tracks[index] + 1;
    }
    return stamp;
}

bool smart_list_same_stamp(SmartListStamp first, SmartListStamp second)
{
    return first.log == second.log && first.keys == second.keys &&
           first.binding == second.binding && first.favorites == second.favorites &&
           first.hidden == second.hidden && first.extra == second.extra;
}
