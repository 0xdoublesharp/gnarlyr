#include "screens/books_ui.h"

#include "core/i18n.h"
#include "screens/format_work.h"
#include "ui/header.h"
#include "ui/message_screen.h"
#include "ui/navigation.h"

static BookStore store;
static bool store_loaded;

BookStore *books_store(void)
{
    if (!store_loaded) {
        store_loaded = true;
        book_store_load(&store);
    }
    return &store;
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    BooksUi *ui = context;
    ui->books.now_ms = now_ms;
    return navigation_exit_action(event);
}

static void enter(void *context, uint32_t now_ms)
{
    BooksUi *ui = context;
    ui->books.now_ms = now_ms;
    format_work_owner = &ui->books;
    (void)books_store();
    (void)book_folder_read(&format_work.folder, BOOKS_FOLDER);
}

static void draw(void *context, Canvas *canvas)
{
    const BooksUi *ui = context;
    const Theme *theme = ui->config.theme;
    header_draw(canvas, theme, ui->books.screen.title);
    message_draw(canvas, theme, theme_content_area(theme), i18n_text(STR_BOOKS_EMPTY));
}

void books_screen_init(BooksUi *ui)
{
    ui->books.screen = (Screen){.title = i18n_text(STR_BOOKS),
                                .context = ui,
                                .rests = true,
                                .enter = enter,
                                .handle_key = handle_key,
                                .draw = draw};
}

void books_ui_init(BooksUi *ui, BooksConfig config)
{
    ui->config = config;
    books_screen_init(ui);
    reader_screen_init(ui);
}
