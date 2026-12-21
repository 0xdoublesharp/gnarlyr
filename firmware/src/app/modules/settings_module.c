#include "app/app.h"
#include "audio_settings.h"
#include "modules/modules.h"
#include "settings_actions.h"

#include <stddef.h>

#include "core/i18n.h"
#include "core/random.h"
#include "core/string_builder.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "hal/system.h"
#include "language_source.h"
#include "library/library_browse.h"
#include "library/spoken_path.h"

static int music_position(const AppScreens *screens, int row, bool editing)
{
    const Settings *settings = &screens->context.settings->settings;
    int visible = 0;
    for (int index = 0; index < MUSIC_MENU_ITEM_COUNT; index++) {
        int item = settings->music_order[index];
        if (((settings->music_hidden >> item) & 1u) != 0 ||
            (item >= MUSIC_ITEM_COUNT &&
             !screens->shelf_entries[item - MUSIC_ITEM_COUNT].present)) {
            continue;
        }
        if (editing ? row == visible : row == index) {
            return editing ? index : visible;
        }
        visible++;
    }
    return 0;
}

static bool home_changed(void *context, Settings *next)
{
    AppScreens *screens = context;
    SettingsContext *settings = &screens->modules.settings.settings.context;
    settings_capture(next, settings->player);
    if (!settings_action_publish(settings, next)) {
        return false;
    }
    const HomeEditor *editor = &screens->modules.settings.settings.home_editor;
    if (editor->config.music) {
        screens->music.config.item_count = app_screens_arrange_music_items(screens);
        int position = music_position(screens, editor->list.selected, false);
        list_view_select(&screens->music.list, position, 0);
    } else {
        app_screens_arrange_home(screens);
    }
    return true;
}

static ScreenAction open_editor(void *context, bool music)
{
    AppScreens *screens = context;
    SettingsScreens *settings = &screens->modules.settings.settings;
    HomeEditorConfig config = {.settings = &screens->context.settings->settings,
                               .items = music ? APP_MUSIC_ITEMS : APP_HOME_ITEMS,
                               .music = music,
                               .theme = screens->context.theme,
                               .toast = screens->context.toast,
                               .changed = home_changed,
                               .context = screens};
    Screen *screen = home_editor_init(&settings->home_editor, config);
    if (music) {
        int position = music_position(screens, screens->music.list.selected, true);
        list_view_select(&settings->home_editor.list, position, 0);
    }
    return screen_action_push(screen);
}

static ScreenAction open_home_editor(void *context)
{
    return open_editor(context, false);
}

static ScreenAction open_music_editor(void *context)
{
    return open_editor(context, true);
}

static void bind_home_editor(AppScreens *screens)
{
    SettingsModuleScreens *own = &screens->modules.settings;
    own->settings.items[SETTINGS_HOME_ITEM].select = open_home_editor;
    own->settings.items[SETTINGS_HOME_ITEM].context = screens;
    own->settings.items[SETTINGS_MUSIC_ITEM].select = open_music_editor;
    own->settings.items[SETTINGS_MUSIC_ITEM].context = screens;
}

_Static_assert(STR_THEME_INSTRUMENT - STR_THEME_GRAPHITE ==
                   APPEARANCE_INSTRUMENT - APPEARANCE_GRAPHITE,
               "theme names follow the appearance order");

static const char *theme_value(const void *context)
{
    const AppScreens *screens =
        (const AppScreens *)(const void *)((const char *)context -
                                           offsetof(AppScreens, modules.views.themes.screen));
    const ThemeRuntime *runtime = screens->context.themes;
    if (runtime != NULL && runtime->active) {
        return runtime->name;
    }
    int base = runtime != NULL && runtime->stored
                   ? runtime->saved_base
                   : (int)screens->context.settings->settings.appearance;
    return i18n_text((StringId)(STR_THEME_GRAPHITE + base));
}

static void bind(AppScreens *screens)
{
    const AppScreensContext *context = &screens->context;
    SettingsModuleScreens *own = &screens->modules.settings;
    SettingsContext settings = {
        .store = context->settings,
        .equalizer = &screens->modules.equalizer.browser.choice.screen,
        .graphic = &screens->modules.equalizer.graphic.screen,
        .parametric = &screens->modules.equalizer.parametric.screen,
        .card_format = &screens->modules.format.card.screen,
        .format_prepare = app_release_audio,
        .reload = app_reload,
        .headphones = context->headphones,
        .player = context->player,
        .power = context->power,
        .toast = context->toast,
        .rescan_requested = context->rescan_requested,
        .covers_requested = context->covers_requested,
        .language_requested = context->language_requested,
        .library = context->store,
        .bluetooth = &own->bluetooth,
        .theme = context->styled_theme,
    };
    bluetooth_screen_init(&own->bluetooth, context->bluetooth, context->theme);
    own->bluetooth.player = context->player;
    settings_screens_init(&own->settings, settings, context->theme);
    own->settings.about = &app_screens_about(screens)->diagnostics.screen;
    for (int at = 0; at < SETTINGS_ITEM_COUNT; at++) {
        if (own->settings.items[at].label == i18n_text(STR_THEME)) {
            own->settings.items[at] =
                app_screens_open_item(STR_THEME, &screens->modules.views.themes.screen);
            own->settings.items[at].value = theme_value;
        }
    }
    bind_home_editor(screens);
}

static Screen *language_row(AppScreens *screens)
{
    SettingsScreens *settings = &screens->modules.settings.settings;
    list_view_select(&settings->menu.list, SETTINGS_GROUP_LANGUAGE, 0);
    return &settings->menu.screen;
}

static Screen *usb_modes(AppScreens *screens, bool prompt)
{
    return settings_screens_usb_modes(&screens->modules.settings.settings, prompt);
}

static uint32_t pick_below(Random *random, uint32_t bound)
{
    if (bound <= 1) {
        return 0;
    }
    uint32_t threshold = (uint32_t)(0u - bound) % bound;
    uint32_t value = random_next(random);
    while (value < threshold) {
        value = random_next(random);
    }
    return value % bound;
}

static bool is_music_song(const Library *library, BrowseQuery query, uint32_t position)
{
    BrowseItem item;
    LibraryTrack record;
    char path[PLAYER_PATH_CAPACITY];
    return browse_item(library, query, position, &item) && item.kind == BROWSE_ITEM_TRACK &&
           !library_hidden(library, item.index) &&
           library_read_track(library, item.index, &record) &&
           library_read_string(library, record.path, path, sizeof path) &&
           spoken_kind_of(path) == SPOKEN_NONE;
}

static Screen *shuffle_all(AppScreens *screens)
{
    const LibraryStore *store = screens->context.store;
    if (!store->available) {
        return &screens->no_library.screen;
    }
    BrowseQuery query = browse_root_query(BROWSE_ALL_SONGS);
    uint32_t count = browse_count(&store->library, query);
    if (count == 0) {
        return &screens->no_library.screen;
    }
    Player *player = screens->context.player;
    uint32_t seed = hal_clock_microseconds() ^ (hal_clock_milliseconds() * UINT32_C(2654435761)) ^
                    (player->token_counter * UINT32_C(2246822519));
    Random random = random_seeded(seed);
    uint32_t start = pick_below(&random, count);
    uint32_t pick = count;
    for (uint32_t step = 0; step < count; step++) {
        if ((step & 15u) == 0) {
            hal_audio_service();
            hal_system_keep_alive();
        }
        uint32_t candidate = (start + step) % count;
        if (is_music_song(&store->library, query, candidate)) {
            pick = candidate;
            break;
        }
    }
    if (pick == count) {
        return &screens->no_library.screen;
    }
    uint32_t queue_seed = random_next(&random);
    ShuffleMode previous = player->shuffle;
    player->shuffle = SHUFFLE_SONGS;
    PlayerListStart request = {.source = query, .position = pick, .seed = queue_seed};
    if (!player_play_from(player, request)) {
        player->shuffle = previous;
        if (screens->context.toast != NULL) {
            toast_show(screens->context.toast, i18n_text(STR_SONG_FAILED),
                       hal_clock_milliseconds());
        }
        return NULL;
    }
    if (screens->context.settings->settings.shuffle != SHUFFLE_SONGS) {
        Settings next;
        SettingsContext *context = &screens->modules.settings.settings.context;
        settings_action_candidate(context, &next);
        next.shuffle = SHUFFLE_SONGS;
        (void)settings_action_publish(context, &next);
    }
    return &screens->now_playing.screen;
}

static ScreenAction menu_hold(AppScreens *screens, uint8_t action)
{
    SettingsScreens *settings = &screens->modules.settings.settings;
    if (action == 4) {
        SettingsContext *context = &settings->context;
        int next =
            settings_action_current_shuffle(context) == SHUFFLE_OFF ? SHUFFLE_SONGS : SHUFFLE_OFF;
        settings_action_choose_shuffle(context, next);
        if (settings_action_current_shuffle(context) == next) {
            StringBuilder message = string_builder_make(context->message, sizeof context->message);
            string_builder_append(&message, i18n_text(STR_SHUFFLE));
            string_builder_append_char(&message, ':');
            string_builder_append_char(&message, ' ');
            string_builder_append(&message,
                                  i18n_text(next == SHUFFLE_OFF ? STR_OFF : STR_SHUFFLE_SONGS));
            toast_show(context->toast, message.buffer, hal_clock_milliseconds());
        }
        return screen_action_pop_to_root();
    }
    if (action == 5) {
        return settings_screens_sleep(settings);
    }
    Screen *screen = action == 2 ? &screens->modules.playing.up_next.screen
                                 : &screens->modules.equalizer.quick_settings.screen;
    return screen_action_push(screen);
}

#ifdef ECHO_DEVICE_OVERLAYS
static void reload(AppScreens *screens)
{
    SettingsScreens *settings = &screens->modules.settings.settings;
    const ScreenStack *stack = screens->context.stack;
    for (int index = 0; stack != NULL && index < stack->depth; index++) {
        if (stack->screens[index] == &settings->language.screen) {
            settings_screens_restore_languages(settings);
            break;
        }
    }
}
#endif

const SettingsModuleEntry SETTINGS_MODULE_ENTRY = {
#ifdef ECHO_DEVICE_OVERLAYS
    .module = SCREEN_MODULE_RELOADING_ENTRY(SCREEN_MODULE_SETTINGS, bind, reload),
#else
    .module = SCREEN_MODULE_ENTRY(SCREEN_MODULE_SETTINGS, bind),
#endif
    .menu_hold = menu_hold,
    .language_row = language_row,
    .usb_modes = usb_modes,
    .shuffle_all = shuffle_all,
#ifdef ECHO_DEBUG_LOOP
    .choose_tables = &SETTINGS_CHOOSE_TABLES,
#endif
    .dac_headphones = headphone_store_choose_for_dac,
    .file_sound = language_source_file_sound,
    .cycle_gain = audio_settings_cycle_gain,
    .attach_language = language_attach,
};
