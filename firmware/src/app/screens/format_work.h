#pragma once

#include "book_folder.h"
#include "listening_work.h"
#include "screens/books_ui.h"

/* One work area for the screens of this module, which never show at the same time. A screen
   claims it by writing its own address to `owner`, and reads its work again when it is not. */
typedef union FormatWork {
    LyricsWork lyrics;
    BookFolder folder;
    ReaderWork reader;
} FormatWork;

extern FormatWork format_work;
extern const void *format_work_owner;
