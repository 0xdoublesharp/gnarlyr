#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "book_folder.h"
#include "book_store.h"
#include "gfx/text.h"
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

enum {
    READER_NAME_BYTES = 80
};

/* One open book. `offset` is the first byte of the page shown, and `key` the book it belongs to.
   `read_ms` is the time of the last key, and `lit_ms` the time the reader moved it on to, so that
   the screen stays lit. The app shows `name` in the header while other modules are loaded, so it
   stays here. */
typedef struct ReaderScreen {
    Screen screen;
    ListView options;
    uint32_t offset;
    uint32_t turned_ms;
    uint32_t now_ms;
    uint32_t read_ms;
    uint32_t lit_ms;
    uint32_t key;
    uint8_t percent;
    bool choosing;
    bool unsaved;
    bool save_failed;
    bool warned;
    char name[READER_NAME_BYTES];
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

typedef enum ReaderState {
    READER_CLOSED,
    READER_READY,
    READER_EMPTY,
    READER_UNREADABLE
} ReaderState;

typedef struct ReaderLayout {
    const Font *font;
    int width;
    int lines;
} ReaderLayout;

/* `layout` is the one `page` was laid out for. */
typedef struct ReaderWork {
    BookText text;
    BookPage page;
    ReaderLayout layout;
    uint32_t tried_ms;
    uint8_t state;
} ReaderWork;

void books_ui_init(BooksUi *ui, BooksConfig config);
void books_screen_init(BooksUi *ui);
void reader_screen_init(BooksUi *ui);
/* The bytes of `text` for one line of the ReaderLayout in `context`. */
size_t reader_fit_line(void *context, const char *text);
/* Draws a line of the page in the work area. */
void reader_draw_line(Canvas *canvas, TextStyle style, Rect area, int line);
/* The loaded store. Reads the file after the module was loaded again. */
BookStore *books_store(void);
