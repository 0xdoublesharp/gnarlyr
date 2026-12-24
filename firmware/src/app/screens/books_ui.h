#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "book_folder.h"
#include "book_store.h"
#include "library/book_text.h"
#include "player.h"
#include "ui/list_view.h"
#include "ui/screen.h"
#include "ui/theme.h"

typedef struct BooksConfig {
    Player *player;
    const Theme *theme;
    const bool *dark;
} BooksConfig;

/* The folder list. */
typedef struct BooksScreen {
    Screen screen;
    ListView list;
    uint32_t now_ms;
} BooksScreen;

/* One open book. `offset` is the first byte of the page shown. */
typedef struct ReaderScreen {
    Screen screen;
    ListView options;
    uint32_t offset;
    uint32_t turned_ms;
    bool choosing;
    bool unsaved;
} ReaderScreen;

/* `path` is the open folder, or the open book while the reader shows it. It stays in resident
   memory because loading another screen module clears `format_work` and the loaded store. */
typedef struct BooksUi {
    BooksConfig config;
    BooksScreen books;
    ReaderScreen reader;
    char path[PLAYER_PATH_CAPACITY];
} BooksUi;

_Static_assert(sizeof(void *) != 4 || sizeof(BooksUi) <= 560, "BooksUi stays in resident memory");

typedef struct ReaderWork {
    BookText text;
    BookPage page;
} ReaderWork;

void books_ui_init(BooksUi *ui, BooksConfig config);
void books_screen_init(BooksUi *ui);
void reader_screen_init(BooksUi *ui);
/* The loaded store. Reads the file after the module was loaded again. */
BookStore *books_store(void);
