#include "screens/books_ui.h"

#include "core/i18n.h"
#include "screens/format_work.h"
#include "ui/message_screen.h"
#include "ui/navigation.h"

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    BooksUi *ui = context;
    ui->reader.turned_ms = now_ms;
    return navigation_exit_action(event);
}

static void draw(void *context, Canvas *canvas)
{
    const BooksUi *ui = context;
    const Theme *theme = ui->config.theme;
    message_draw(canvas, theme, theme_content_area(theme), i18n_text(STR_BOOK_UNREADABLE));
}

void reader_screen_init(BooksUi *ui)
{
    ui->reader.screen = (Screen){.title = i18n_text(STR_BOOKS),
                                 .context = ui,
                                 .rests = true,
                                 .stays_on_wake = true,
                                 .handle_key = handle_key,
                                 .draw = draw};
}
