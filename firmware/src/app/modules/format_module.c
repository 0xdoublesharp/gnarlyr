#include "app/app.h"
#include "modules/modules.h"

static void bind(AppScreens *screens)
{
    const AppScreensContext *context = &screens->context;
    lyrics_screen_init(&screens->modules.format.lyrics,
                       (LyricsScreenConfig){context->player, &context->store->library,
                                            context->theme, &context->covers->dark});
    books_ui_init(&screens->modules.format.books,
                  (BooksConfig){context->player, context->theme, &context->covers->dark});
    CardFormatConfig config = {.player = screens->context.player,
                               .theme = screens->context.theme,
                               .notice = app_show_progress,
                               .prepare = app_release_audio,
                               .finished = app_reload};
    card_format_screen_bind(&screens->modules.format.card, config);
    set_clock_screen_init(
        &screens->modules.format.set_clock,
        (SetClockConfig){context->theme, &context->settings->settings, context->toast});
#ifdef ECHO_DEBUG_LOOP
    key_test_screen_init(&screens->modules.format.key_test, screens->context.theme);
#endif
    diagnostics_menu_build(screens, screens->context.options, screens->context.theme);
}

const ScreenModuleEntry FORMAT_MODULE_ENTRY = SCREEN_MODULE_ENTRY(SCREEN_MODULE_FORMAT, bind);
