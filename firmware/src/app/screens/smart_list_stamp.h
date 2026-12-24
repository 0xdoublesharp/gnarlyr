#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "library/library.h"
#include "screens/smart_list_screen.h"

uint32_t smart_list_hidden_stamp(const LibraryHidden *hidden);
bool smart_list_same_stamp(SmartListStamp first, SmartListStamp second);
