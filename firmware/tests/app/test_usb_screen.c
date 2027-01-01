#include <math.h>
#include <stdio.h>
#include <string.h>

#include "check.h"
#include "core/bytes.h"
#include "core/hash.h"
#include "core/i18n.h"
#include "core/utf8.h"
#include "default_theme.h"
#include "extra_font.h"
#include "fake_hal.h"
#include "fonts/fonts.h"
#include "gfx/font_pack.h"
#include "hal/display.h"
#include "screen_modules.h"
#include "screen_snapshot.h"
#include "screens/charge_screen.h"
#include "screens/usb_dac_looks.h"
#include "screens/usb_dac_menu.h"
#include "screens/usb_scene.h"
#include "screens/usb_screen_parts.h"
#include "test_glyph_face.h"
#include "test_pack.h"
#include "text_spy.h"
#include "theme_runtime.h"
#include "ui/brand_mark.h"
#include "ui/footer_hints.h"
#include "ui/label.h"
#include "ui/wire_motion.h"
#ifdef ECHO_TEST_GLYPHS
#include "sim_glyphs.h"
#endif

#define SHOWS_TOTALS (USB_SCREEN_FOCUS || !BOARD_COMPACT_DISPLAY)

enum {
    THEMES = APPEARANCE_THEME_COUNT,
    GIB_SECTORS = 2097152,
    DAC_RATE = 44100,
    STORAGE_DETAIL_PAGES = 2,
    DAC_DETAIL_PAGES = 2,
    VARIANTS = 29,
    CARD_256_GB_SECTORS = 500000000,
    CARD_LONG_FREE_SECTORS = 461718750,
    CARD_SHORT_FREE_SECTORS = 2343750
};

typedef struct Variant {
    AppUsbStatus status;
    UsbScene scene;
    const char *name;
} Variant;

static const FooterHint MENU_HINTS[] = {{FOOTER_KEY_PLAY, STR_HINT_CHANGE},
                                        {FOOTER_KEY_BACK, STR_HINT_CLOSE}};
static const FooterHint STORAGE_PAGES[][3] = {
    {{FOOTER_KEY_PLAY, STR_HINT_EJECT_CARD}, {USB_STORAGE_LEAVE_KEY, STR_HINT_DISCONNECT}},
    {{FOOTER_KEY_PLAY, STR_HINT_EJECT_CARD},
     {USB_STORAGE_STATS_KEY, STR_HINT_VIEW_STATS},
     {USB_STORAGE_LEAVE_KEY, STR_HINT_DISCONNECT}},
    {{USB_STORAGE_STATS_KEY, STR_HINT_MORE_STATS}, {USB_STORAGE_BACK_KEY, STR_HINT_RETURN}},
    {{USB_STORAGE_BACK_KEY, STR_HINT_RETURN}}};
#if BOARD_INPUT_HAS_WHEEL
static const FooterHint DAC_PAGES[][3] = {
    {{FOOTER_KEY_VOL, STR_SETTINGS}, {FOOTER_KEY_PLAY, STR_BUTTON_PLAY_PAUSE}},
    {{FOOTER_KEY_VOL, STR_HINT_VIEW_STATS}, {FOOTER_KEY_PLAY, STR_BUTTON_PLAY_PAUSE}},
    {{FOOTER_KEY_VOL, STR_HINT_MORE_STATS}, {FOOTER_KEY_PLAY, STR_BUTTON_PLAY_PAUSE}},
    {{FOOTER_KEY_VOL, STR_SETTINGS}, {FOOTER_KEY_PLAY, STR_BUTTON_PLAY_PAUSE}}};
#else
static const FooterHint DAC_PAGES[][3] = {
    {{FOOTER_KEY_MENU, STR_SETTINGS}, {FOOTER_KEY_HOLD_BACK, STR_HINT_LEAVE}},
    {{FOOTER_KEY_MENU, STR_SETTINGS},
     {FOOTER_KEY_BACK, STR_HINT_VIEW_STATS},
     {FOOTER_KEY_HOLD_BACK, STR_HINT_LEAVE}},
    {{FOOTER_KEY_MENU, STR_SETTINGS},
     {FOOTER_KEY_BACK, STR_HINT_MORE_STATS},
     {FOOTER_KEY_HOLD_BACK, STR_HINT_LEAVE}},
    {{FOOTER_KEY_MENU, STR_SETTINGS},
     {FOOTER_KEY_BACK, STR_HINT_OVERVIEW},
     {FOOTER_KEY_HOLD_BACK, STR_HINT_LEAVE}}};
#endif
static const uint8_t STORAGE_COUNTS[] = {2, 3, 2, 1};

static void use_page_hints(UsbScene *scene, bool dac, int pages)
{
    int kind = usb_screen_page_kind(scene, pages);
    int skip =
        !dac && kind <= USB_PAGE_OVERVIEW && scene->drives[1].state == USB_SCENE_DRIVE_ABSENT;
    scene->hints = dac ? DAC_PAGES[kind] : STORAGE_PAGES[kind] + skip;
    scene->hint_count = dac ? (kind == USB_PAGE_ONLY || BOARD_INPUT_HAS_WHEEL ? 2 : 3)
                            : (uint8_t)(STORAGE_COUNTS[kind] - skip);
}

static AppUsbStatus with_page_hint(const Theme *theme, AppUsbStatus status, UsbScene *scene)
{
    status.scene = scene;
    if (scene->menu != NULL) {
        scene->hints = MENU_HINTS;
        scene->hint_count = 2;
        return status;
    }
    bool dac = status.view == APP_USB_DAC;
    bool storage = status.view == APP_USB_STORAGE && usb_screen_shows_traffic(scene);
    if (!dac && !storage) {
        return status;
    }
    use_page_hints(scene, dac, 2);
    use_page_hints(scene, dac, usb_screen_pages(theme, status));
    return status;
}

static Color pixels[HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE];
static Color before[HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE];
static UsbDacMenu menu;
static int registered_draws;

static bool saw(const char *text)
{
    for (int index = 0; index < text_spy_count(); index++) {
        if (strcmp(text_spy_entry(index)->shown, text) == 0) {
            return true;
        }
    }
    return false;
}

static bool saw_start(const char *text)
{
    for (int index = 0; index < text_spy_count(); index++) {
        const TextSpyEntry *entry = text_spy_entry(index);
        if (strcmp(entry->rest, text) == 0 && strncmp(entry->shown, text, 1) == 0) {
            return true;
        }
    }
    return false;
}

static Theme theme_for(int appearance, int orientation, int size)
{
    Theme theme = BOARD_THEME;
    default_theme_set_appearance(&theme, (AppearanceTheme)appearance);
    default_theme_set_text_size(&theme, (TextSize)size);
    default_theme_set_orientation(&theme, (Orientation)orientation);
    return theme;
}

static Canvas canvas_for(const Theme *theme)
{
    return canvas_make(pixels,
                       (Rect){0, 0, theme->metrics.screen_width, theme->metrics.screen_height});
}

static const uint16_t WRITE_RATES[USB_METER_SAMPLES] = {
    0,     0,     1200,  8500,  21000, 30500, 34800, 36100, 35200, 36900,
    37400, 36000, 35800, 37200, 36500, 38200, 37000, 36400, 37900, 38400};
static const uint16_t READ_RATES[USB_METER_SAMPLES] = {0, 0, 2600, 900, 0, 0, 0, 300, 0,   0,
                                                       0, 0, 0,    450, 0, 0, 0, 0,   120, 0};

static void fill_meter(UsbMeter *meter, bool busy, bool reading)
{
    uint32_t totals[USB_METER_DIRECTIONS] = {0, 0};
    const uint16_t *read = reading ? WRITE_RATES : READ_RATES;
    const uint16_t *written = reading ? READ_RATES : WRITE_RATES;
    usb_meter_start(meter, 0);
    for (uint32_t index = 0; index < USB_METER_SAMPLES; index++) {
        bool quiet = !busy && index + 1 == USB_METER_SAMPLES;
        totals[USB_METER_READ] += quiet ? 0 : read[index] * 1000u / 1024u;
        totals[USB_METER_WRITE] += quiet ? 0 : written[index] * 1000u / 1024u;
        usb_meter_sample(meter, totals, (index + 1) * USB_METER_PERIOD_MS);
    }
}

static UsbScene storage_scene(uint8_t state)
{
    UsbScene scene = {
        .state = state,
        .high_speed = true,
        .written_kib = 12700,
        .link = {.seconds = 754, .packet = 512, .busy_percent = 62},
        .drives = {{4 * GIB_SECTORS, USB_SCENE_DRIVE_MOUNTED},
                   {60 * GIB_SECTORS, USB_SCENE_DRIVE_MOUNTED}},
        .usage = {
            {.free_sectors = GIB_SECTORS + GIB_SECTORS / 8,
             .read_sectors = 4750,
             .written_sectors = 25400,
             .reads = 812,
             .writes = 164,
             .active = true},
            {.free_sectors = 38 * GIB_SECTORS + GIB_SECTORS / 3, .read_sectors = 96, .reads = 12}}};
    bool busy = state == USB_SCENE_WRITING || state == USB_SCENE_READING;
    fill_meter(&scene.meter, busy, state == USB_SCENE_READING);
    scene.busy = busy;
    scene.lit[USB_METER_READ] = state == USB_SCENE_READING;
    scene.lit[USB_METER_WRITE] = state == USB_SCENE_WRITING;
    scene.rate = busy ? usb_meter_total(&scene.meter, 0) : 0;
    scene.usage[0].write_glow = state == USB_SCENE_WRITING ? 255 : 0;
    scene.usage[0].read_glow = state == USB_SCENE_READING ? 255 : 40;
    return scene;
}

static UsbScene dac_scene(uint8_t state)
{
    UsbScene scene = {.state = state};
    if (state != USB_SCENE_DAC_CHOOSE) {
        scene.dac = (UsbSceneDac){.headphones = "Studio",
                                  .rate = DAC_RATE,
                                  .bits = 24,
                                  .volume = 35,
                                  .host_volume = -12 * 256,
                                  .host_volume_known = true,
                                  .jack = HAL_AUDIO_JACK_SINGLE_ENDED,
                                  .buffer_ms = 20,
                                  .drift_ppm = 12,
                                  .seconds = 754,
                                  .level = {200, 150},
                                  .channels = 2,
                                  .alt = 2,
                                  .gain_register = 0x10,
                                  .asynchronous = true,
                                  .buffer_low_ms = 17,
                                  .buffer_high_ms = 23,
                                  .buffer_average_ms = 20,
                                  .feedback = 362005,
                                  .data_rate = 265};
    }
    return scene;
}

static AppUsbStatus storage_status(StringId detail)
{
    return (AppUsbStatus){.view = APP_USB_STORAGE,
                          .information = i18n_text(STR_POWER_INTERNAL_CARD),
                          .detail = i18n_text(detail)};
}

static int variants(Variant *list)
{
    static const struct {
        uint8_t state;
        StringId detail;
        const char *name;
    } STORAGE[] = {
        {USB_SCENE_CONNECTED, STR_USB_EJECT_DRIVES, "storage-connected"},
        {USB_SCENE_READING, STR_USB_EJECT_DRIVES, "storage-reading"},
        {USB_SCENE_WRITING, STR_USB_EJECT_DRIVES, "storage-copying"},
        {USB_SCENE_WAITING, STR_USB_KEEP_HOLDING, "storage-waiting"},
        {USB_SCENE_LEAVING, STR_USB_LEAVING_HINT, "storage-disconnecting"},
        {USB_SCENE_UNPLUGGED, STR_USB_UNPLUGGED_HINT, "storage-unplugged"},
        {USB_SCENE_STOPPED, STR_USB_STOPPED_HINT, "storage-stopped"},
    };
    int count = 0;
    list[count++] = (Variant){
        .status = {.view = APP_USB_CONNECTING, .detail = i18n_text(STR_PLUG_COMPUTER_LINE)},
        .scene = {.state = USB_SCENE_STARTING},
        .name = "connecting"};
    for (size_t index = 0; index < sizeof STORAGE / sizeof STORAGE[0]; index++) {
        list[count++] = (Variant){storage_status(STORAGE[index].detail),
                                  storage_scene(STORAGE[index].state), STORAGE[index].name};
    }
    UsbScene waiting = storage_scene(USB_SCENE_WAITING);
    waiting.waiting_for_eject = true;
    waiting.drives[0].state = USB_SCENE_DRIVE_EJECTED;
    list[count++] = (Variant){storage_status(STR_USB_KEEP_HOLDING), waiting, "storage-eject-first"};
    list[count] = (Variant){storage_status(STR_USB_KEEP_HOLDING), storage_scene(USB_SCENE_WAITING),
                            "storage-let-go"};
    list[count++].status.detail = usb_screen_nudge_text(USB_NUDGE_NONE);
    list[count] = list[1];
    list[count].scene.drives[1].state = USB_SCENE_DRIVE_EJECTED;
    list[count++].name = "storage-card-ejected";
    list[count] = list[1];
    list[count].scene.drives[1] = (UsbSceneDrive){.state = USB_SCENE_DRIVE_ABSENT};
    list[count].scene.usage[1] = (UsbSceneUsage){0};
    list[count++].name = "storage-no-card";
    list[count] = list[1];
    usb_meter_start(&list[count].scene.meter, 0);
    list[count].scene.usage[0].active = false;
    list[count++].name = "storage-resting";
    for (uint8_t page = 1; page <= STORAGE_DETAIL_PAGES; page++) {
        list[count] = list[3];
        list[count].scene.page = page;
        list[count++].name = page == 1 ? "storage-details" : "storage-details-2";
    }
    list[count] = list[1];
    list[count].scene.nudge = USB_NUDGE_LEAVE;
    list[count++].name = "storage-hold-hint";
    list[count] = list[3];
    list[count].scene.lit[USB_METER_READ] = true;
    list[count].scene.usage[0].read_glow = 255;
    list[count++].name = "storage-both";
    static const struct {
        uint8_t state;
        const char *name;
    } DAC[] = {{USB_SCENE_DAC_CHOOSE, "dac-choose"},
               {USB_SCENE_DAC_READY, "dac-idle"},
               {USB_SCENE_DAC_PLAYING, "dac-playing"},
               {USB_SCENE_DAC_FAILED, "dac-failed"}};
    for (size_t index = 0; index < sizeof DAC / sizeof DAC[0]; index++) {
        list[count++] = (Variant){
            {.view = APP_USB_DAC, .detail = NULL}, dac_scene(DAC[index].state), DAC[index].name};
    }
    list[count] = list[count - 2];
    list[count].scene.menu = &menu.view;
    list[count++].name = "dac-menu";
    for (uint8_t page = 1; page <= DAC_DETAIL_PAGES; page++) {
        list[count] = list[count - 3 - (page - 1)];
        list[count].scene.page = page;
        list[count++].name = page == 1 ? "dac-details" : "dac-details-2";
    }
    list[count] = list[1];
    list[count].scene.nudge = USB_NUDGE_EJECT;
    list[count++].name = "storage-eject-hint";
    return count;
}

static void rect_fits(Rect area, const Theme *theme)
{
    CHECK(area.width >= 0);
    CHECK(area.height >= 0);
    CHECK(area.x >= 0);
    CHECK(area.y >= 0);
    CHECK(area.x + area.width <= theme->metrics.screen_width);
    CHECK(area.y + area.height <= theme->metrics.screen_height);
}

static bool apart(Rect first, Rect second)
{
    return rect_is_empty(rect_intersection(first, second));
}

static void layout_holds_together(const Theme *theme, AppUsbStatus status)
{
    UsbScreenLayout layout = usb_screen_layout(theme, status);
    rect_fits(layout.header, theme);
    rect_fits(layout.art, theme);
    rect_fits(layout.figure, theme);
    CHECK(rect_is_empty(rect_intersection(layout.figure, layout.state)));
    rect_fits(layout.state, theme);
    rect_fits(layout.lines, theme);
    rect_fits(layout.detail, theme);
    if (BOARD_COMPACT_DISPLAY && status.view == APP_USB_STORAGE &&
        usb_screen_shows_traffic(usb_screen_scene(status))) {
        CHECK(rect_is_empty(layout.art));
        CHECK(layout.header.y + layout.header.height <= layout.lines.y);
        CHECK(apart(layout.lines, layout.detail));
        return;
    }
    if (status.view == APP_USB_DAC) {
        CHECK(layout.header.y + layout.header.height <= layout.detail.y);
        return;
    }
    CHECK(layout.art.width >= WIRE_MOTION_MIN_SIDE);
    CHECK(apart(layout.art, layout.state));
    CHECK(apart(layout.art, layout.lines));
    CHECK(apart(layout.state, layout.detail));
    CHECK(apart(layout.lines, layout.detail));
    CHECK(layout.header.y + layout.header.height <= layout.art.y);
    CHECK(layout.lines.height >= font_line_height(theme->fonts.small));
}

static void check_texts(const Variant *variant, AppUsbStatus status)
{
    AppUsbView view = variant->status.view;
    bool titled = view == APP_USB_STORAGE || view == APP_USB_CONNECTING;
    CHECK(saw(titled                ? i18n_text(BOARD_COMPACT_DISPLAY ? STR_USB : STR_USB_STORAGE)
              : view == APP_USB_DAC ? i18n_text(STR_PLUG_DAC_SHORT)
                                    : charge_screen_usb_title(view)));
    bool nudged = variant->scene.nudge != USB_NUDGE_NONE;
#if USB_SCREEN_FOCUS
    nudged = nudged && !usb_screen_focus(status);
#endif
    const char *detail = nudged ? usb_screen_nudge_text(variant->scene.nudge) : status.detail;
    const UsbScene *scene = usb_screen_scene(status);
    int first = 0;
#if USB_SCREEN_FOCUS
    first = usb_screen_focus(status) && scene->nudge
                ? scene->hint_count - (scene->nudge != USB_NUDGE_EJECT)
                : 0;
#endif
#if USB_SCREEN_FOCUS
    CHECK(scene->nudge != USB_NUDGE_EJECT || saw(footer_hints_key_name(FOOTER_KEY_HOLD_PLAY)));
    if (usb_screen_focus(status) && scene->busy) {
        CHECK(saw(i18n_text(STR_USB_RATE_UNIT)));
        CHECK(detail == NULL || !saw_start(detail));
        detail = NULL;
    }
#endif
    CHECK(detail == NULL || saw_start(detail));
    for (int hint = first; hint < scene->hint_count; hint++) {
        FooterKey key = (FooterKey)scene->hints[hint].key;
        bool turn = BOARD_INPUT_HAS_WHEEL && (key == FOOTER_KEY_BACK || key == FOOTER_KEY_MENU);
        CHECK(saw(turn ? i18n_text(STR_SIDE_KEY) : footer_hints_key_name(key)));
        CHECK(saw_start(i18n_text((StringId)scene->hints[hint].verb)));
    }
    bool overview = variant->scene.page == USB_SCENE_OVERVIEW;
    bool storage = variant->status.view == APP_USB_STORAGE;
    if (storage && variant->scene.state <= USB_SCENE_LEAVING && variant->scene.state > 0) {
        bool traffic = usb_screen_shows_traffic(&variant->scene);
        if (overview || !traffic) {
            CHECK(saw(i18n_text(traffic || BOARD_COMPACT_DISPLAY ? STR_USB_STAT_INTERNAL
                                                                 : STR_POWER_INTERNAL)));
        }
    }
    if (scene->waiting_for_eject) {
        CHECK(saw_start(i18n_text(STR_USB_EJECT_FIRST)));
        CHECK(saw(i18n_text(BOARD_COMPACT_DISPLAY ? STR_USB_STAT_CARD : STR_USB_CARD)));
    } else if (scene->state == USB_SCENE_WAITING) {
        CHECK(saw_start(i18n_text(STR_USB_STATE_LEAVING)));
        CHECK(!saw_start(i18n_text(STR_USB_EJECT_FIRST)));
    }
    if (variant->scene.state == USB_SCENE_DAC_PLAYING && variant->scene.menu == NULL && overview) {
        CHECK(saw("24-bit · Playing"));
        CHECK(saw(i18n_text(STR_VOLUME)));
    }
}

static void the_landscape_storage_footer_fits_all_three_hints(void)
{
    UsbScene scene = storage_scene(USB_SCENE_CONNECTED);
    scene.hints = STORAGE_PAGES[USB_PAGE_OVERVIEW];
    scene.hint_count = 3;
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        Theme theme = theme_for(APPEARANCE_GRAPHITE, ORIENTATION_LANDSCAPE, size);
        int width = theme.metrics.screen_width - 2 * theme.metrics.padding;
        FooterHints hints = {.items = scene.hints, .count = scene.hint_count};
        CHECK_EQUAL(BOARD_COMPACT_DISPLAY ? 2 : 1, footer_hints_lines(&theme, hints, width));
    }
}

static void the_usb_header_leads_the_title_with_the_mark_in_all_six_layouts(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(APPEARANCE_GRAPHITE, orientation, size);
            UsbScene scene = storage_scene(USB_SCENE_WRITING);
            AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVES);
            status.scene = &scene;
            Canvas canvas = canvas_for(&theme);
            text_spy_reset();
            usb_screen_draw(&canvas, &theme, (HalBattery){.known = true, .percent = 64}, status);
            UsbScreenLayout layout = usb_screen_layout(&theme, status);
            Rect row = layout.header;
            row.height =
                theme_is_portrait(&theme) ? font_line_height(theme.fonts.header) : row.height - 1;
            Rect mark = brand_mark_lead_area(row, theme.fonts.header);
            int middle = mark.width / 2;
            CHECK_EQUAL(theme.colors.header_text,
                        canvas_pixel_at(&canvas, mark.x + middle, mark.y + middle));
            CHECK(saw(i18n_text(BOARD_COMPACT_DISPLAY ? STR_USB : STR_USB_STORAGE)));
        }
    }
}

static Color reference_pixels[HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE];

static int times_seen(const char *text)
{
    int seen = 0;
    for (int index = 0; index < text_spy_count(); index++) {
        seen += strcmp(text_spy_entry(index)->shown, text) == 0 ? 1 : 0;
    }
    return seen;
}

static bool says_charging_is_off(bool charging, AppUsbView view)
{
    if (charging) {
        return saw(i18n_text(STR_CHARGE_DISABLED));
    }
    if (!BOARD_COMPACT_DISPLAY) {
        return saw(i18n_text(STR_USB));
    }
    return times_seen(i18n_text(STR_USB)) == (view == APP_USB_STORAGE ? 1 : 0);
}

static void usb_power_views_hide_the_rail_level(void)
{
    static const AppUsbView views[] = {APP_USB_STORAGE, APP_USB_DAC, APP_USB_POWER};
    UsbScene storage = storage_scene(USB_SCENE_CONNECTED);
    UsbScene dac = dac_scene(USB_SCENE_DAC_PLAYING);
    const UsbScene *scenes[] = {&storage, &dac, NULL};
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(0, orientation, size);
            Canvas canvas = canvas_for(&theme);
            size_t bytes =
                (size_t)canvas.bounds.width * (size_t)canvas.bounds.height * sizeof *pixels;
            for (int view = 0; view < 3; view++) {
                AppUsbStatus status = {.view = views[view], .scene = scenes[view]};
                HalBattery battery = {
                    .known = true, .percent = 77, .usb_power = true, .charge_disabled = true};
                bool charging = status.view == APP_USB_POWER;
                status.detail = charging ? i18n_text(STR_CHARGE_MODE_HINT) : NULL;
                AppUsbRenderer draw = charging ? usb_screen_draw_fallback : usb_screen_draw;
                draw(&canvas, &theme, battery, status);
                memcpy(reference_pixels, pixels, bytes);
                battery.percent = 85;
                text_spy_reset();
                draw(&canvas, &theme, battery, status);
                CHECK(says_charging_is_off(charging, status.view));
                CHECK(!saw("85%"));
                CHECK(memcmp(reference_pixels, pixels, bytes) == 0);
                screen_snapshot_write(&canvas, "usb-only",
                                      (orientation * TEXT_SIZE_COUNT + size) * 3 + view);
            }
        }
    }
}

static void the_landscape_battery_level_sits_on_the_title_baseline(void)
{
    HalBattery battery = {.known = true, .percent = 64};
    for (int compact = 0; compact < 2; compact++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(APPEARANCE_GRAPHITE, ORIENTATION_LANDSCAPE, size);
            default_theme_set_status_bar(&theme, compact != 0);
            UsbScene scene = storage_scene(USB_SCENE_CONNECTED);
            AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVES);
            status.scene = &scene;
            Canvas canvas = canvas_for(&theme);
            text_spy_reset();
            usb_screen_draw(&canvas, &theme, battery, status);
            Rect row = usb_screen_layout(&theme, status).header;
            row.height -= 1;
            char text[16];
            charge_screen_level_text(battery, text, sizeof text);
            int width = text_width(theme.fonts.small, text);
            Rect band = {row.x + row.width - 26 - theme.metrics.padding / 2 - width, 0, width,
                         row.height};
            Canvas reference = canvas_make(reference_pixels, canvas.bounds);
            canvas_fill_rect(&reference, band, theme.colors.header_background);
            text_draw(&reference, (TextStyle){theme.fonts.small, theme.colors.header_text, false},
                      (Point){band.x, label_baseline(theme.fonts.header, row)}, text);
            int differences = 0;
            for (int y = band.y; y < band.y + band.height; y++) {
                for (int x = band.x; x < band.x + band.width; x++) {
                    Color background = theme.colors.header_background;
                    differences += (canvas_pixel_at(&canvas, x, y) != background) !=
                                   (canvas_pixel_at(&reference, x, y) != background);
                }
            }
            CHECK_EQUAL(0, differences);
            Color state = usb_screen_tint(theme.colors.accent, theme.colors.header_text);
            int lowest = -1;
            for (int y = 0; y < row.height; y++) {
                for (int x = theme.metrics.screen_width / 2; x < band.x; x++) {
                    lowest = canvas_pixel_at(&canvas, x, y) == state ? y : lowest;
                }
            }
            CHECK(saw(i18n_text(STR_USB_STATE_CONNECTED)));
            CHECK_EQUAL(label_baseline(theme.fonts.header, row) - 1, lowest);
        }
    }
}

static void check_usb_variants(const Theme *theme, const Variant *list, int count, int shot)
{
    Canvas canvas = canvas_for(theme);
    usb_dac_menu_open(
        &menu,
        (UsbDacMenuConfig){
            theme, (AppDacSettings){.volume = 35, .headphones = HEADPHONE_PROFILE_NONE}, NULL},
        0);
    for (int index = 0; index < count; index++) {
        Variant variant = list[index];
        AppUsbStatus status = variant.status;
        status.scene = &variant.scene;
        if (variant.scene.page >= usb_screen_pages(theme, status)) {
            continue;
        }
        status = with_page_hint(theme, status, &variant.scene);
        layout_holds_together(theme, status);
        text_spy_reset();
        usb_screen_draw(
            &canvas, theme,
            (HalBattery){.known = true, .percent = 64, .usb_power = true, .charging = true},
            status);
        check_texts(&variant, status);
        screen_snapshot_write(&canvas, variant.name, shot + index);
    }
}

static void every_usb_state_fits_every_theme_size_and_orientation(void)
{
#ifdef ECHO_TEST_GLYPHS
    sim_glyphs_attach();
#endif
    Variant list[VARIANTS];
    int count = variants(list);
    CHECK(count <= VARIANTS);
    int shot = 0;
    for (int compact = 0; compact < 2; compact++) {
        for (int appearance = 0; appearance < (compact != 0 ? 1 : THEMES); appearance++) {
            for (int orientation = 0; orientation < 2; orientation++) {
                for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
                    Theme theme = theme_for(compact != 0 ? APPEARANCE_GRAPHITE : appearance,
                                            orientation, size);
                    default_theme_set_status_bar(&theme, compact != 0);
                    check_usb_variants(&theme, list, count, shot);
                    shot += 100;
                }
            }
        }
    }
}

static void registered_usb_draw(Canvas *canvas, const Theme *theme, HalBattery battery,
                                AppUsbStatus status)
{
    registered_draws++;
    usb_screen_draw(canvas, theme, battery, status);
}

static void connecting_uses_the_overlay_and_a_cleared_renderer_the_resident_fallback(void)
{
    fake_hal_reset();
    app_start();
    registered_draws = 0;
    app_set_usb_renderer(registered_usb_draw);
    AppUsbStatus status = {.view = APP_USB_CONNECTING, .detail = i18n_text(STR_PLUG_COMPUTER_LINE)};
    int loads = fake_hal_module_loads();
    app_show_usb_status(status);
    CHECK_EQUAL(1, registered_draws > 0);
    int called = registered_draws;
    app_set_usb_renderer(NULL);
    fake_hal_break_module(SCREEN_MODULE_SETTINGS, true);
    app_show_usb_status(status);
    CHECK_EQUAL(called, registered_draws);
    CHECK_EQUAL(loads, fake_hal_module_loads());
    fake_hal_break_module(SCREEN_MODULE_SETTINGS, false);
    app_stop();
}

static void partial_redraws_are_split_into_bounded_horizontal_bands(void)
{
    fake_hal_reset();
    app_start();
    registered_draws = 0;
    app_set_usb_renderer(registered_usb_draw);
    AppUsbStatus status = {.view = APP_USB_CONNECTING, .detail = i18n_text(STR_PLUG_COMPUTER)};
    usb_screen_show_in_bands(status, (Rect){0, 0, 20, 0});
    CHECK_EQUAL(0, registered_draws);
    usb_screen_show_in_bands(status, (Rect){0, 0, 20, 1});
    CHECK_EQUAL(1, registered_draws);
    usb_screen_show_in_bands(status, (Rect){0, 0, 20, 100});
    CHECK(registered_draws > 2);
    app_set_usb_renderer(NULL);
    app_stop();
}

static int closing_draw;
static int widest_after_close;

static void closing_usb_draw(Canvas *canvas, const Theme *theme, HalBattery battery,
                             AppUsbStatus status)
{
    ThemeRuntime *runtime = theme->art_context;
    registered_draws++;
    if (registered_draws == closing_draw) {
        runtime->active = false;
    } else if (registered_draws > closing_draw && canvas->bounds.width > widest_after_close) {
        widest_after_close = canvas->bounds.width;
    }
    usb_screen_draw(canvas, theme, battery, status);
}

static void a_pack_closed_while_bands_draw_repaints_the_whole_screen_at_once(void)
{
    fake_hal_reset();
    app_start();
    ThemeRuntime *runtime = app_theme()->art_context;
    AppUsbStatus status = {.view = APP_USB_CONNECTING, .detail = i18n_text(STR_PLUG_COMPUTER)};
    app_set_usb_renderer(closing_usb_draw);
    runtime->active = true;
    registered_draws = 0;
    closing_draw = 2;
    widest_after_close = 0;
    usb_screen_show_in_bands(status, (Rect){0, 0, 20, 100});
    CHECK(!app_theme_pack_active());
    CHECK_EQUAL(app_theme()->metrics.screen_width, widest_after_close);
    registered_draws = 0;
    widest_after_close = 0;
    usb_screen_show_in_bands(status, (Rect){0, 0, 20, 100});
    CHECK(widest_after_close <= 20);
    app_set_usb_renderer(NULL);
    app_stop();
}

static Theme medium(int orientation)
{
    return theme_for(APPEARANCE_NEON_NOIR, orientation, TEXT_SIZE_MEDIUM);
}

static bool changes_stay_inside(const Theme *theme, Rect area)
{
    for (int y = 0; y < theme->metrics.screen_height; y++) {
        for (int x = 0; x < theme->metrics.screen_width; x++) {
            int index = y * theme->metrics.screen_width + x;
            if (pixels[index] != before[index] &&
                rect_is_empty(rect_intersection(area, (Rect){x, y, 1, 1}))) {
                return false;
            }
        }
    }
    return true;
}

static bool changed(const Theme *theme)
{
    int count = theme->metrics.screen_width * theme->metrics.screen_height;
    return memcmp(pixels, before, (size_t)count * sizeof pixels[0]) != 0;
}

static void draw_twice(const Theme *theme, AppUsbStatus status, UsbScene *scene,
                       void (*change)(UsbScene *scene))
{
    Canvas canvas = canvas_for(theme);
    HalBattery battery = {.known = true, .percent = 64, .usb_power = true};
    status.scene = scene;
    usb_screen_draw(&canvas, theme, battery, status);
    memcpy(before, pixels, sizeof pixels);
    change(scene);
    usb_screen_draw(&canvas, theme, battery, status);
}

static void turn_reels(UsbScene *scene)
{
    scene->turn = (uint8_t)(scene->turn + 9);
}

static void storage_motion_redraws_only_the_cassette_square(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        Theme theme = medium(orientation);
        UsbScene scene = storage_scene(USB_SCENE_WAITING);
        AppUsbStatus status = storage_status(STR_USB_WAITING_HINT);
        draw_twice(&theme, status, &scene, turn_reels);
        CHECK(changed(&theme));
        CHECK(changes_stay_inside(&theme, usb_screen_layout(&theme, status).figure));
    }
}

static void keep_still(UsbScene *scene)
{
    (void)scene;
}

static void a_still_scene_does_not_follow_the_clock(void)
{
    Theme theme = medium(ORIENTATION_LANDSCAPE);
    UsbScene scene = storage_scene(USB_SCENE_CONNECTED);
    fake_hal_set_milliseconds(0);
    Canvas canvas = canvas_for(&theme);
    AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVE);
    status.scene = &scene;
    usb_screen_draw(&canvas, &theme, (HalBattery){.known = true, .percent = 50}, status);
    memcpy(before, pixels, sizeof pixels);
    fake_hal_set_milliseconds(5000);
    draw_twice(&theme, status, &scene, keep_still);
    CHECK(!changed(&theme));
}

static void rates_read_in_tenths_of_a_megabyte(void)
{
    char text[USB_SCREEN_NUMBER_CAPACITY];
    usb_screen_rate_text(text, 38400);
    CHECK(strcmp(text, "38.4") == 0);
    usb_screen_rate_text(text, 49);
    CHECK(strcmp(text, "0.0") == 0);
    usb_screen_rate_text(text, 950);
    CHECK(strcmp(text, "1.0") == 0);
}

static void draw_text_of(const Theme *theme, AppUsbStatus status, UsbScene *scene)
{
    status.scene = scene;
    Canvas canvas = canvas_for(theme);
    text_spy_reset();
    usb_screen_draw(&canvas, theme, (HalBattery){.known = true, .percent = 64}, status);
}

static void the_overview_shows_the_rate_drives_and_their_free_space(void)
{
    Theme theme = medium(ORIENTATION_LANDSCAPE);
    UsbScene scene = storage_scene(USB_SCENE_WRITING);
    scene.drives[1].state = USB_SCENE_DRIVE_EJECTED;
    draw_text_of(&theme, storage_status(STR_USB_EJECT_DRIVES), &scene);
    CHECK(saw(i18n_text(STR_USB_RATE_UNIT)));
    CHECK(saw(i18n_text(STR_USB_STATE_WRITING)) == USB_SCREEN_FOCUS);
    CHECK_EQUAL(!BOARD_COMPACT_DISPLAY, saw("Read 2.1 MB · Written 287 MB"));
    CHECK(saw(i18n_text(STR_USB_STAT_INTERNAL)));
    CHECK(saw("1.2 GB free"));
    CHECK(saw(i18n_text(STR_USB_EJECTED)));
    CHECK(saw("64%"));
}

static void an_idle_overview_shows_the_session_totals(void)
{
    Theme theme = medium(ORIENTATION_PORTRAIT);
    UsbScene scene = storage_scene(USB_SCENE_CONNECTED);
    scene.drives[1] = (UsbSceneDrive){.state = USB_SCENE_DRIVE_ABSENT};
    scene.usage[1] = (UsbSceneUsage){0};
    scene.usage[0].free_sectors = USB_SCENE_FREE_UNKNOWN;
    draw_text_of(&theme, storage_status(STR_USB_EJECT_DRIVE), &scene);
    CHECK(saw(i18n_text(STR_USB_RATE_UNIT)) != USB_SCREEN_FOCUS);
    CHECK_EQUAL(SHOWS_TOTALS, saw(i18n_text(STR_USB_STAT_READ)));
    CHECK_EQUAL(SHOWS_TOTALS, saw("2.1 MB"));
    CHECK_EQUAL(SHOWS_TOTALS, saw("268 MB"));
    CHECK(saw(i18n_text(STR_USB_NO_CARD)));
    CHECK(saw(BOARD_COMPACT_DISPLAY && BOARD_DISPLAY_HEIGHT < 200 ? "4.2 GB" : "4.2 GB total"));
}

static bool details_show(const Theme *theme, AppUsbStatus status, UsbScene *scene, const char *text)
{
    status.scene = scene;
    int pages = usb_screen_pages(theme, status);
    for (int page = 1; page < pages; page++) {
        scene->page = (uint8_t)page;
        draw_text_of(theme, status, scene);
        if (saw(text)) {
            return true;
        }
    }
    return false;
}

static void storage_details_show_each_drive_and_the_link(void)
{
    UsbScene scene = storage_scene(USB_SCENE_WRITING);
    scene.link.errors = 2;
    scene.link.sense_key = 0x05;
    scene.link.sense_code = 0x20;
    Theme theme = medium(ORIENTATION_PORTRAIT);
    AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVES);
    status.scene = &scene;
    if (BOARD_COMPACT_DISPLAY) {
        static const char *const texts[] = {"13.0 MB", "812 / 164",      "16 KB",
                                            "1.2 GB",  "41.1 GB",        "38.4 MB/s",
                                            "62%",     "2 · last 05/20", "480 Mbit/s · 512 B",
                                            "12:34"};
        for (size_t index = 0; index < sizeof texts / sizeof texts[0]; index++) {
            CHECK(details_show(&theme, status, &scene, texts[index]));
        }
        return;
    }
    CHECK_EQUAL(1 + STORAGE_DETAIL_PAGES, usb_screen_pages(&theme, status));
    scene.page = 1;
    draw_text_of(&theme, status, &scene);
    CHECK(saw("13.0 MB"));
    CHECK(saw("812 / 164"));
    CHECK(saw("16 KB"));
    CHECK(saw("1.2 GB"));
    CHECK(saw("41.1 GB"));
    scene.page = 2;
    draw_text_of(&theme, status, &scene);
    CHECK(saw("38.4 MB/s"));
    CHECK(saw("62%"));
    CHECK(saw("2 · last 05/20"));
    CHECK(saw("480 Mbit/s · 512 B"));
    CHECK(saw("12:34"));
}

static void landscape_details_group_drives_for_the_board(void)
{
    UsbScene scene = storage_scene(USB_SCENE_WRITING);
    Theme theme = medium(ORIENTATION_LANDSCAPE);
    AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVES);
    status.scene = &scene;
    if (!BOARD_COMPACT_DISPLAY) {
        CHECK_EQUAL(1 + STORAGE_DETAIL_PAGES, usb_screen_pages(&theme, status));
    }
    scene.page = 1;
    draw_text_of(&theme, status, &scene);
    CHECK(saw(i18n_text(STR_USB_STAT_INTERNAL)));
    CHECK_EQUAL(!BOARD_COMPACT_DISPLAY, saw(i18n_text(STR_USB_STAT_CARD)));
    CHECK(!saw(i18n_text(STR_USB_STAT_PEAK)));
    CHECK(details_show(&theme, status, &scene, i18n_text(STR_USB_STAT_CARD)));
    CHECK(details_show(&theme, status, &scene, i18n_text(STR_USB_STAT_PEAK)));
}

static void a_missing_card_drops_its_rows(void)
{
    UsbScene scene = storage_scene(USB_SCENE_WRITING);
    Theme theme = medium(ORIENTATION_PORTRAIT);
    AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVE);
    status.scene = &scene;
    int with_card = usb_screen_pages(&theme, status);
    scene.drives[1] = (UsbSceneDrive){.state = USB_SCENE_DRIVE_ABSENT};
    scene.usage[1] = (UsbSceneUsage){0};
    CHECK(usb_screen_pages(&theme, status) < with_card);
    CHECK(details_show(&theme, status, &scene, i18n_text(STR_USB_NO_CARD)));
    CHECK(details_show(&theme, status, &scene, i18n_text(STR_USB_STAT_PEAK)));
    CHECK(!details_show(&theme, status, &scene, "41.1 GB"));
}

static bool has_digit(const char *text)
{
    for (; *text != '\0'; text++) {
        if (*text >= '0' && *text <= '9') {
            return true;
        }
    }
    return false;
}

static int words_of(char words[][64], int capacity)
{
    int count = 0;
    for (int index = 0; index < text_spy_count() && count < capacity; index++) {
        const char *shown = text_spy_entry(index)->shown;
        if (!has_digit(shown)) {
            snprintf(words[count++], 64, "%s", shown);
        }
    }
    return count;
}

static void copy_frame(UsbScene *scene, int frame)
{
    static const uint8_t WRITE_GLOWS[] = {255, 96, 224};
    static const uint8_t CARD_GLOWS[] = {0, 160, 32};
    uint32_t totals[USB_METER_DIRECTIONS] = {scene->meter.sectors[USB_METER_READ],
                                             scene->meter.sectors[USB_METER_WRITE] +
                                                 (uint32_t)(36000 + 2500 * frame)};
    usb_meter_sample(&scene->meter, totals, scene->meter.sampled_ms + USB_METER_PERIOD_MS);
    scene->usage[0].write_glow = WRITE_GLOWS[frame];
    scene->usage[1].write_glow = CARD_GLOWS[frame];
    scene->usage[0].written_sectors += 36000;
}

static void a_copy_keeps_its_words_still_while_the_lights_and_rates_move(void)
{
    static char first[24][64];
    static char later[24][64];
    for (int orientation = 0; orientation < 2; orientation++) {
        Theme theme = theme_for(APPEARANCE_NEON_NOIR, orientation, TEXT_SIZE_MEDIUM);
        UsbScene scene = storage_scene(USB_SCENE_WRITING);
        AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVES);
        status = with_page_hint(&theme, status, &scene);
        Canvas canvas = canvas_for(&theme);
        int words = 0;
        for (int frame = 0; frame < 3; frame++) {
            copy_frame(&scene, frame);
            text_spy_reset();
            usb_screen_draw(&canvas, &theme, (HalBattery){.known = true, .percent = 64}, status);
            screen_snapshot_write(&canvas, "copy-frame", orientation * 10 + frame + 1);
            int count = words_of(frame == 0 ? first : later, 24);
            words = frame == 0 ? count : words;
            CHECK_EQUAL(words, count);
            for (int index = 0; frame > 0 && index < count; index++) {
                CHECK(strcmp(first[index], later[index]) == 0);
            }
        }
    }
}

#if SHOWS_TOTALS
static void the_totals_move_with_the_rate_from_the_same_counters(void)
{
    Theme theme = medium(USB_SCREEN_FOCUS ? ORIENTATION_PORTRAIT : ORIENTATION_LANDSCAPE);
    UsbScene scene = storage_scene(USB_SCREEN_FOCUS ? USB_SCENE_CONNECTED : USB_SCENE_WRITING);
    scene.usage[0] = (UsbSceneUsage){0};
    scene.usage[1] = (UsbSceneUsage){0};
    usb_meter_start(&scene.meter, 0);
    uint32_t totals[USB_METER_DIRECTIONS] = {0, 0};
    for (uint32_t sample = 1; sample <= 3; sample++) {
        totals[USB_METER_WRITE] += 2048;
        usb_meter_sample(&scene.meter, totals, sample * USB_METER_PERIOD_MS);
        draw_text_of(&theme, storage_status(STR_USB_EJECT_DRIVES), &scene);
        char expected[USB_SCREEN_TEXT_CAPACITY];
        snprintf(expected, sizeof expected, "%u.%u MB", (unsigned)(sample * 10486 / 10000),
                 (unsigned)(sample * 10486 / 1000 % 10));
#if !USB_SCREEN_FOCUS
        snprintf(expected, sizeof expected, "Read 0.0 MB · Written %u.%u MB",
                 (unsigned)(sample * 10486 / 10000), (unsigned)(sample * 10486 / 1000 % 10));
#endif
        CHECK(saw(expected));
        CHECK(usb_meter_total(&scene.meter, 0) > 0);
    }
}
#endif

static void a_total_that_moved_never_reads_zero(void)
{
    char text[USB_SCREEN_TEXT_CAPACITY];
    usb_screen_size_text(text, 0);
    CHECK(strcmp(text, "0.0 MB") == 0);
    usb_screen_size_text(text, 1);
    CHECK(strcmp(text, "0.1 MB") == 0);
    usb_screen_size_text(text, 196);
    CHECK(strcmp(text, "0.1 MB") == 0);
}

static void light_writing(UsbScene *scene)
{
    scene->lit[USB_METER_WRITE] = true;
    scene->rate = USB_METER_RATE_LIMIT;
}

static void light_both(UsbScene *scene)
{
    light_writing(scene);
    scene->lit[USB_METER_READ] = true;
    scene->rate = 1200;
}

static UsbScene resting_scene(void)
{
    UsbScene scene = storage_scene(USB_SCENE_WRITING);
    scene.lit[USB_METER_WRITE] = false;
    scene.rate = 0;
    return scene;
}

static void activity_stays_in_its_row(const Theme *theme, void (*change)(UsbScene *scene))
{
    UsbScene scene = resting_scene();
    AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVES);
    draw_twice(theme, status, &scene, change);
    CHECK(changed(theme));
    status.scene = &scene;
    Rect row = usb_screen_activity(theme, status);
    UsbScreenLayout layout = usb_screen_layout(theme, status);
    Rect inside = rect_intersection(usb_screen_column(&layout), row);
    CHECK(inside.x == row.x && inside.y == row.y && inside.width == row.width &&
          inside.height == row.height);
    if (BOARD_COMPACT_DISPLAY) {
        CHECK(row.height >= font_line_height(theme->fonts.small));
    } else {
        CHECK(row.height > font_line_height(theme->fonts.title));
    }
    CHECK(changes_stay_inside(theme, row));
}

static void lit_arrows_and_the_rate_change_only_the_activity_row(void)
{
    for (int appearance = 0; appearance < THEMES; appearance++) {
        for (int orientation = 0; orientation < 2; orientation++) {
            for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
                Theme theme = theme_for(appearance, orientation, size);
                activity_stays_in_its_row(&theme, light_writing);
                activity_stays_in_its_row(&theme, light_both);
            }
        }
    }
}

static int pixels_of(const Theme *theme, Rect area, Color color)
{
    int found = 0;
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            found += pixels[y * theme->metrics.screen_width + x] == color;
        }
    }
    return found;
}

static void flatten(UsbScene *scene)
{
    uint32_t totals[USB_METER_DIRECTIONS] = {scene->meter.sectors[USB_METER_READ],
                                             scene->meter.sectors[USB_METER_WRITE]};
    usb_meter_start(&scene->meter, 0);
    scene->meter.sectors[USB_METER_READ] = totals[USB_METER_READ];
    scene->meter.sectors[USB_METER_WRITE] = totals[USB_METER_WRITE];
    for (uint32_t sample = 1; sample <= USB_METER_SAMPLES; sample++) {
        usb_meter_sample(&scene->meter, totals, sample * USB_METER_PERIOD_MS);
    }
}

static void a_resting_row_dims_both_arrows_and_a_lit_one_takes_its_colour(void)
{
    Theme theme = medium(ORIENTATION_LANDSCAPE);
    UsbScene scene = resting_scene();
    flatten(&scene);
    AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVES);
    status.scene = &scene;
    Rect row = usb_screen_activity(&theme, status);
    draw_text_of(&theme, status, &scene);
    CHECK(pixels_of(&theme, row, theme.colors.text_tertiary) > 0);
    CHECK_EQUAL(0, pixels_of(&theme, row, theme.colors.success));
    CHECK(USB_SCREEN_FOCUS || pixels_of(&theme, row, theme.colors.accent) == 0);
    CHECK(saw(i18n_text(STR_USB_RATE_UNIT)));
    light_writing(&scene);
    draw_text_of(&theme, status, &scene);
    CHECK(pixels_of(&theme, row, theme.colors.success) > 0);
    CHECK(USB_SCREEN_FOCUS || pixels_of(&theme, row, theme.colors.accent) == 0);
    light_both(&scene);
    draw_text_of(&theme, status, &scene);
    CHECK(pixels_of(&theme, row, theme.colors.accent) > 0);
}

static Color drive_led(const Theme *theme, UsbScene *scene, int lun)
{
    AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVES);
    status.scene = scene;
    draw_text_of(theme, status, scene);
    Rect lights = usb_screen_drive_lights(theme, status, lun);
    return pixels[(lights.y + lights.height / 2) * theme->metrics.screen_width + lights.x + 1];
}

static void a_drive_light_stays_lit_while_the_host_uses_the_drive_and_never_flashes(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        Theme theme = medium(orientation);
        UsbScene scene = storage_scene(USB_SCENE_WRITING);
        scene.usage[0].write_glow = 0;
        scene.usage[0].read_glow = 0;
        CHECK_EQUAL(theme.colors.success, drive_led(&theme, &scene, 0));
        scene.usage[0].write_glow = 255;
        CHECK_EQUAL(theme.colors.success, drive_led(&theme, &scene, 0));
        scene.usage[0].reads = 0;
        scene.usage[0].writes = 0;
        CHECK(drive_led(&theme, &scene, 0) != theme.colors.success);
        scene = storage_scene(USB_SCENE_WRITING);
        scene.drives[1].state = USB_SCENE_DRIVE_EJECTED;
        CHECK(drive_led(&theme, &scene, 1) != theme.colors.success);
        scene.drives[1] = (UsbSceneDrive){.state = USB_SCENE_DRIVE_ABSENT};
        CHECK(drive_led(&theme, &scene, 1) != theme.colors.success);
    }
}

static Color fresh[HAL_DISPLAY_LONG_SIDE * HAL_DISPLAY_SHORT_SIDE];

static void graph_redraw_leaves_nothing_of_the_frame_before(const Theme *theme)
{
    HalBattery battery = {.known = true, .percent = 64};
    UsbScene scene = storage_scene(USB_SCENE_READING);
    AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVES);
    status.scene = &scene;
    Canvas canvas = canvas_for(theme);
    usb_screen_draw(&canvas, theme, battery, status);
    flatten(&scene);
    UsbScreenLayout layout = usb_screen_layout(theme, status);
    canvas.clip =
        BOARD_COMPACT_DISPLAY ? usb_screen_column(&layout) : usb_screen_graph(theme, &layout);
    usb_screen_draw(&canvas, theme, battery, status);
    memcpy(before, pixels, sizeof pixels);
    canvas = canvas_for(theme);
    usb_screen_draw(&canvas, theme, battery, status);
    memcpy(fresh, pixels, sizeof pixels);
    int count = theme->metrics.screen_width * theme->metrics.screen_height;
    CHECK_EQUAL(0, memcmp(before, fresh, (size_t)count * sizeof pixels[0]));
}

static void a_low_graph_frame_leaves_no_line_of_a_high_one(void)
{
    for (int appearance = 0; appearance < THEMES; appearance++) {
        for (int orientation = 0; orientation < 2; orientation++) {
            for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
                Theme theme = theme_for(appearance, orientation, size);
                graph_redraw_leaves_nothing_of_the_frame_before(&theme);
            }
        }
    }
}

static void flat_rows_lie_on_the_floor_instead_of_drawing_ridge_lines(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        Theme theme = medium(orientation);
        UsbScene scene = storage_scene(USB_SCENE_WRITING);
        flatten(&scene);
        AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVES);
        status.scene = &scene;
        draw_text_of(&theme, status, &scene);
        UsbScreenLayout layout = usb_screen_layout(&theme, status);
        Rect graph = usb_screen_graph(&theme, &layout);
        CHECK_EQUAL(0, pixels_of(&theme, graph, theme.colors.accent));
        CHECK_EQUAL(0, pixels_of(&theme, graph, theme.colors.success));
    }
}

#if BOARD_COMPACT_DISPLAY
static int bars_in(const Theme *theme, UsbScene *scene, Color color)
{
    AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVES);
    draw_text_of(theme, status, scene);
    status.scene = scene;
    UsbScreenLayout layout = usb_screen_layout(theme, status);
    Rect area = usb_screen_column(&layout);
    area.height = usb_screen_drive_lights(theme, status, 0).y - area.y;
    return pixels_of(theme, area, color);
}

static void the_bars_take_the_colour_and_height_of_the_newest_speed(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        Theme theme = medium(orientation);
        UsbScene scene = storage_scene(USB_SCENE_WRITING);
        int fast = bars_in(&theme, &scene, theme.colors.success);
        scene.meter.history[USB_METER_WRITE][scene.meter.newest] /= 4;
        int slow = bars_in(&theme, &scene, theme.colors.success);
        CHECK(fast > slow);
        flatten(&scene);
        CHECK(bars_in(&theme, &scene, theme.colors.success) <= slow);
    }
}
#endif

static int rate_ink(const Theme *theme, UsbScene *scene)
{
    AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVES);
    status.scene = scene;
    draw_text_of(theme, status, scene);
    return pixels_of(theme, usb_screen_activity(theme, status), theme->colors.text);
}

static void the_rate_keeps_its_colour_between_commands_and_dims_only_when_the_session_rests(void)
{
    Theme theme = medium(ORIENTATION_LANDSCAPE);
    UsbScene scene = storage_scene(USB_SCENE_WRITING);
    int lit = rate_ink(&theme, &scene);
    CHECK(lit > 0);
    scene.lit[USB_METER_WRITE] = false;
    CHECK_EQUAL(lit, rate_ink(&theme, &scene));
    scene.busy = false;
    scene.lit[USB_METER_WRITE] = true;
#if USB_SCREEN_FOCUS
    rate_ink(&theme, &scene);
    CHECK(!saw(i18n_text(STR_USB_RATE_UNIT)));
#else
    CHECK_EQUAL(0, rate_ink(&theme, &scene));
#endif
}

static void speed_shot(const Theme *theme, AppUsbStatus status, UsbScene *scene, int shot)
{
    status.scene = scene;
    Canvas canvas = canvas_for(theme);
    text_spy_reset();
    usb_screen_draw(&canvas, theme, (HalBattery){.known = true, .percent = 64}, status);
    screen_snapshot_write(&canvas, "usb-speed", shot);
}

static double channel_light(int value, int top)
{
    double level = (double)value / top;
    return level <= 0.03928 ? level / 12.92 : pow((level + 0.055) / 1.055, 2.4);
}

static double light(Color color)
{
    return 0.2126 * channel_light(color >> 11, 31) + 0.7152 * channel_light(color >> 5 & 63, 63) +
           0.0722 * channel_light(color & 31, 31);
}

static double contrast(Color first, Color second)
{
    double a = light(first) + 0.05;
    double b = light(second) + 0.05;
    return a > b ? a / b : b / a;
}

static int header_ink(const Theme *theme, Color color)
{
    return pixels_of(
        theme, (Rect){0, 0, theme->metrics.screen_width, usb_screen_header_height(theme)}, color);
}

static Color fallback_ink(const Theme *theme)
{
    int count = theme->metrics.screen_width * usb_screen_header_height(theme);
    Color best = theme->colors.header_background;
    int most = 0;
    for (int index = 0; index < count; index++) {
        if (before[index] != theme->colors.header_text || pixels[index] == before[index]) {
            continue;
        }
        int same = 0;
        for (int other = 0; other < count; other++) {
            same += pixels[other] == pixels[index];
        }
        best = same > most ? pixels[index] : best;
        most = same > most ? same : most;
    }
    return best;
}

static int speed_frame(const Theme *theme, UsbScene scene, int kind, int shot)
{
    scene.high_speed = kind == 0;
    scene.fell_back = kind == 2;
    speed_shot(theme, storage_status(STR_USB_EJECT_DRIVES), &scene, shot);
    return header_ink(theme, theme->colors.header_text);
}

static void the_header_marks_the_link_speed_with_an_icon(void)
{
    for (int appearance = 0; appearance < THEMES; appearance++) {
        for (int orientation = 0; orientation < 2; orientation++) {
            Theme theme = theme_for(appearance, orientation, TEXT_SIZE_MEDIUM);
            UsbScene scene = storage_scene(USB_SCENE_WRITING);
            int shot = appearance * 100 + orientation * 10;
            int high = speed_frame(&theme, scene, 0, shot);
            int full = speed_frame(&theme, scene, 1, shot + 1);
            CHECK(
                saw(i18n_text(USB_SCREEN_FOCUS ? STR_USB_STATE_WRITING : STR_USB_STATE_CONNECTED)));
            memcpy(before, pixels, sizeof pixels);
            int fell = speed_frame(&theme, scene, 2, shot + 2);
            CHECK(high > full);
            CHECK(fell < full);
            CHECK(contrast(fallback_ink(&theme), theme.colors.header_background) >= 4.5);
        }
    }
}

static void the_dac_screen_marks_its_speed_and_waiting_shows_none(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        Theme theme = medium(orientation);
        AppUsbStatus dac = {.view = APP_USB_DAC, .detail = NULL};
        int counts[2];
        for (int kind = 0; kind < 2; kind++) {
            UsbScene scene = dac_scene(USB_SCENE_DAC_PLAYING);
            scene.high_speed = kind == 0;
            speed_shot(&theme, dac, &scene, orientation * 10 + kind + 5);
            CHECK(saw(i18n_text(STR_PLUG_DAC_SHORT)));
            counts[kind] = header_ink(&theme, theme.colors.header_text);
        }
        CHECK(counts[0] > counts[1]);
        UsbScene waiting = storage_scene(USB_SCENE_WAITING);
        speed_shot(&theme, storage_status(STR_USB_KEEP_HOLDING), &waiting, orientation * 10 + 9);
        CHECK(saw(i18n_text(BOARD_COMPACT_DISPLAY ? STR_USB : STR_USB_STORAGE)));
    }
}

static bool rows_plain(const Theme *theme, Rect area)
{
    for (int y = area.y; y < area.y + area.height; y++) {
        const Color *row = &pixels[y * theme->metrics.screen_width];
        for (int x = area.x + 1; x < area.x + area.width; x++) {
            if (row[x] != row[area.x]) {
                return false;
            }
        }
    }
    return true;
}

static void no_backdrop_grid_shows_around_the_terrain(void)
{
    for (int appearance = 0; appearance < THEMES; appearance++) {
        for (int orientation = 0; orientation < 2; orientation++) {
            Theme theme = theme_for(appearance, orientation, TEXT_SIZE_MEDIUM);
            UsbScene scene = storage_scene(USB_SCENE_WRITING);
            AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVES);
            status.scene = &scene;
            draw_text_of(&theme, status, &scene);
            UsbScreenLayout layout = usb_screen_layout(&theme, status);
            Rect graph = usb_screen_graph(&theme, &layout);
            if (rect_is_empty(graph)) {
                CHECK(BOARD_COMPACT_DISPLAY);
                continue;
            }
            int below = graph.y + graph.height;
            CHECK(below < layout.art.y + layout.art.height);
            CHECK(rows_plain(&theme, (Rect){layout.art.x, below, layout.art.width,
                                            layout.art.y + layout.art.height - below}));
        }
    }
}

static void nudge(UsbScene *scene)
{
    scene->nudge = USB_NUDGE_LEAVE;
}

static void the_storage_text_names_the_button_that_works(void)
{
    i18n_detach();
    const char *tap = BOARD_INPUT_HAS_WHEEL ? "Vol- tap: Return" : "Tap Back to return";
    const char *hold = BOARD_INPUT_HAS_WHEEL ? "Hold Vol-: Disconnect" : "Hold Back to disconnect";
    CHECK_EQUAL(0, strcmp(tap, usb_screen_nudge_text(USB_NUDGE_NONE)));
    CHECK_EQUAL(0, strcmp(hold, usb_screen_nudge_text(USB_NUDGE_LEAVE)));
}

static void the_hold_reminder_changes_only_the_hint_line(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        Theme theme = medium(orientation);
        UsbScene scene = storage_scene(USB_SCENE_CONNECTED);
        AppUsbStatus status = with_page_hint(&theme, storage_status(STR_USB_EJECT_DRIVES), &scene);
        draw_twice(&theme, status, &scene, nudge);
        CHECK(changed(&theme));
        status.scene = &scene;
        CHECK(changes_stay_inside(&theme, usb_screen_layout(&theme, status).detail));
        CHECK(saw(USB_SCREEN_FOCUS ? i18n_text(STR_HINT_DISCONNECT)
                                   : usb_screen_nudge_text(USB_NUDGE_LEAVE)));
    }
}

static int rate_frame(const Theme *theme, UsbScene *scene, uint32_t rate, int orientation)
{
    scene->rate = rate;
    AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVES);
    status.scene = scene;
    draw_text_of(theme, status, scene);
    screen_snapshot_write(
        &(Canvas){pixels,
                  {0, 0, theme->metrics.screen_width, theme->metrics.screen_height},
                  {0, 0, theme->metrics.screen_width, theme->metrics.screen_height}},
        "rate", orientation * 100000 + (int)rate);
    return theme->metrics.screen_width;
}

static bool same_columns(int stride, Rect area)
{
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            if (pixels[y * stride + x] != before[y * stride + x]) {
                return false;
            }
        }
    }
    return true;
}

static void the_rate_keeps_its_decimal_point_in_one_place(void)
{
    static const uint32_t RATES[] = {0, 8800, 38400};
    for (int orientation = 0; orientation < 2; orientation++) {
        Theme theme = medium(orientation);
        UsbScene scene = storage_scene(USB_SCENE_WRITING);
        AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVES);
        status.scene = &scene;
        Rect box = usb_screen_rate_box(&theme, status);
        const Font *font = theme.fonts.title;
        int scale = box.height / font->ascent;
        int cell = text_digit_width(font) * scale;
        int dot = font_find_glyph(font, '.')->advance * scale;
        Rect point = {box.x + box.width - cell - dot, box.y, dot, box.height};
        int stride = rate_frame(&theme, &scene, RATES[0], orientation);
        CHECK(pixels_of(&theme, point, theme.colors.text) > 0);
        memcpy(before, pixels, sizeof pixels);
        for (size_t index = 1; index < sizeof RATES / sizeof RATES[0]; index++) {
            rate_frame(&theme, &scene, RATES[index], orientation);
            CHECK(same_columns(stride, point));
        }
    }
}

static int rightmost_ink(const Theme *theme, Rect area, Color color)
{
    int right = -1;
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            right = pixels[y * theme->metrics.screen_width + x] == color && x > right ? x : right;
        }
    }
    return right;
}

static void portrait_line_two_puts_the_status_left_and_the_level_at_the_right_margin(void)
{
    Theme theme = medium(ORIENTATION_PORTRAIT);
    AppUsbStatus statuses[] = {storage_status(STR_USB_EJECT_DRIVES),
                               {.view = APP_USB_DAC, .detail = NULL}};
    UsbScene scenes[] = {storage_scene(USB_SCENE_WRITING), dac_scene(USB_SCENE_DAC_PLAYING)};
    for (int index = 0; index < 2; index++) {
        scenes[index].high_speed = true;
        speed_shot(&theme, statuses[index], &scenes[index], 30 + index);
        statuses[index].scene = &scenes[index];
        Rect header = usb_screen_layout(&theme, statuses[index]).header;
        int line = font_line_height(theme.fonts.header);
        Rect second = {header.x, header.y + line, header.width, header.height - line - 1};
        int right = rightmost_ink(&theme, second, theme.colors.header_text);
        CHECK(right >= header.x + header.width - 6);
        CHECK(right < header.x + header.width);
        if (BOARD_COMPACT_DISPLAY) {
            Rect first = {header.x, header.y, header.width, line};
            right = rightmost_ink(&theme, first, theme.colors.header_text);
            CHECK(right >= header.x + header.width - 6);
            CHECK(right < header.x + header.width);
            CHECK(saw("64%"));
        }
    }
}

static void drive_shot(const Theme *theme, UsbScene *scene, uint32_t free_sectors, int shot)
{
    scene->drives[1].sectors = CARD_256_GB_SECTORS;
    scene->usage[1].free_sectors = free_sectors;
    AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVES);
    status.scene = scene;
    Canvas canvas = canvas_for(theme);
    text_spy_reset();
    usb_screen_draw(&canvas, theme, (HalBattery){.known = true, .percent = 64}, status);
    screen_snapshot_write(&canvas, "drives", shot);
}

static void portrait_traffic_keeps_totals_above_drive_rows_at_every_text_size(void)
{
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        Theme theme = theme_for(APPEARANCE_GRAPHITE, ORIENTATION_PORTRAIT, size);
        UsbScene scene = storage_scene(USB_SCENE_CONNECTED);
        AppUsbStatus status = with_page_hint(&theme, storage_status(STR_USB_EJECT_DRIVES), &scene);
        int small = font_line_height(theme.fonts.small);
        Rect hero = usb_screen_activity(&theme, status);
        Rect first = usb_screen_drive_lights(&theme, status, 0);
        Rect second = usb_screen_drive_lights(&theme, status, 1);
        int room = first.y - hero.y - hero.height;
        CHECK(room >= (BOARD_COMPACT_DISPLAY ? 0 : 2 * small));
        CHECK(first.y + small < second.y);
        draw_text_of(&theme, status, &scene);
#if USB_SCREEN_FOCUS
        CHECK_EQUAL(saw(i18n_text(STR_USB_STAT_READ)), saw(i18n_text(STR_USB_STAT_WRITTEN)));
        CHECK(size + 1 == TEXT_SIZE_COUNT || saw(i18n_text(STR_USB_STAT_READ)));
#else
        bool totals = SHOWS_TOTALS && room >= 2 * small;
        CHECK_EQUAL(totals, saw(i18n_text(STR_USB_STAT_READ)));
        CHECK_EQUAL(totals, saw(i18n_text(STR_USB_STAT_WRITTEN)));
#endif
        bool narrow = BOARD_COMPACT_DISPLAY && BOARD_DISPLAY_HEIGHT < 200;
        CHECK(saw(narrow ? "1.2 GB" : "1.2 GB free"));
        CHECK(saw(narrow ? "41.1 GB" : "41.1 GB free"));
    }
}

#if BOARD_COMPACT_DISPLAY
enum {
    MINI_INTERNAL_SECTORS = 445313,
    MINI_FREE_SECTORS = 425782
};

static UsbScene mini_no_card_scene(void)
{
    UsbScene scene = storage_scene(USB_SCENE_CONNECTED);
    scene.drives[0].sectors = MINI_INTERNAL_SECTORS;
    scene.drives[1] = (UsbSceneDrive){.state = USB_SCENE_DRIVE_ABSENT};
    scene.usage[0].free_sectors = MINI_FREE_SECTORS;
    scene.usage[1] = (UsbSceneUsage){0};
    uint32_t totals[USB_METER_DIRECTIONS] = {scene.usage[0].read_sectors,
                                             scene.usage[0].written_sectors};
    usb_meter_start(&scene.meter, 0);
    usb_meter_sample(&scene.meter, totals, USB_METER_PERIOD_MS);
    return scene;
}

static void check_mini_stats(const Theme *theme)
{
    static const char *const VALUES[] = {"812 / 164", "16 KB", "218 MB"};
    static const StringId LABELS[] = {STR_USB_STAT_COMMANDS, STR_USB_STAT_PER_COMMAND,
                                      STR_USB_STAT_FREE, STR_USB_NO_CARD};
    unsigned labels = 0;
    unsigned values = 0;
    UsbScene scene = mini_no_card_scene();
    AppUsbStatus status = with_page_hint(theme, storage_status(STR_USB_EJECT_DRIVE), &scene);
    int pages = usb_screen_pages(theme, status);
    CHECK(pages > 1);
    for (int page = 1; page < pages; page++) {
        scene.page = (uint8_t)page;
        status = with_page_hint(theme, status, &scene);
        CHECK_EQUAL(pages, usb_screen_pages(theme, status));
        draw_text_of(theme, status, &scene);
        for (size_t index = 0; index < sizeof LABELS / sizeof LABELS[0]; index++) {
            labels |= saw(i18n_text(LABELS[index])) ? 1u << index : 0u;
        }
        for (size_t index = 0; index < sizeof VALUES / sizeof VALUES[0]; index++) {
            values |= saw(VALUES[index]) ? 1u << index : 0u;
        }
        if (page == 1) {
            Canvas canvas = canvas_for(theme);
            screen_snapshot_write(&canvas, "mini-usb-stats",
                                  theme_is_portrait(theme) * TEXT_SIZE_COUNT +
                                      theme->metrics.text_size);
        }
    }
    CHECK_EQUAL(15, labels);
    CHECK_EQUAL(7, values);
}

static void mini_stats_show_whole_labels_and_keep_pages_stable(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(APPEARANCE_GRAPHITE, orientation, size);
            check_mini_stats(&theme);
        }
    }
}

static void check_mini_stats_redraw(const Theme *theme)
{
    UsbScene scene = mini_no_card_scene();
    scene.page = 1;
    AppUsbStatus status = with_page_hint(theme, storage_status(STR_USB_EJECT_DRIVE), &scene);
    Canvas canvas = canvas_for(theme);
    HalBattery battery = {.known = true, .percent = 64, .usb_power = true};
    usb_screen_draw(&canvas, theme, battery, status);
    memcpy(before, pixels, sizeof pixels);
    UsbScreenLayout layout = usb_screen_layout(theme, status);
    Rect stats = usb_screen_content(theme, &layout);
    Canvas clipped = canvas_clipped(&canvas, stats);
    scene.usage[0].written_sectors = 50000;
    text_spy_reset();
    usb_screen_draw(&clipped, theme, battery, status);
    CHECK(saw("25.6 MB"));
    CHECK(changed(theme));
    CHECK(changes_stay_inside(theme, stats));
    memcpy(before, pixels, sizeof pixels);
    usb_screen_draw(&canvas, theme, battery, status);
    CHECK(!changed(theme));
}

static void mini_stat_changes_match_a_full_redraw(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        Theme theme = medium(orientation);
        check_mini_stats_redraw(&theme);
    }
}

static void the_mini_storage_overview_keeps_its_rows_separate(void)
{
    static const FooterHint hints[] = {{FOOTER_KEY_MENU, STR_HINT_VIEW_STATS},
                                       {FOOTER_KEY_HOLD_BACK, STR_HINT_DISCONNECT}};
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(APPEARANCE_GRAPHITE, orientation, size);
            UsbScene scene = mini_no_card_scene();
            scene.hints = hints;
            scene.hint_count = sizeof hints / sizeof hints[0];
            AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVE);
            status.scene = &scene;
            UsbScreenLayout layout = usb_screen_layout(&theme, status);
            Rect activity = usb_screen_activity(&theme, status);
            Rect first = usb_screen_drive_lights(&theme, status, 0);
            Rect second = usb_screen_drive_lights(&theme, status, 1);
            CHECK(activity.height > 0);
            CHECK(first.height > 0);
            CHECK(second.height > 0);
            CHECK(first.y >= layout.header.y + layout.header.height);
            CHECK(activity.y + activity.height <= first.y);
            CHECK(first.y + first.height <= second.y);
            CHECK(second.y + second.height <= layout.detail.y);
            draw_text_of(&theme, status, &scene);
            CHECK(saw(i18n_text(STR_USB_STAT_INTERNAL)));
            CHECK(saw(i18n_text(STR_USB_STAT_CARD)));
            CHECK(saw(i18n_text(STR_USB_NO_CARD)));
            CHECK(USB_SCREEN_FOCUS || saw(i18n_text(STR_USB_RATE_UNIT)));
            CHECK(saw(i18n_text(STR_USB_STATE_CONNECTED)));
            CHECK(saw(theme_is_portrait(&theme) && BOARD_DISPLAY_HEIGHT < 200 ? "218 MB"
                                                                              : "218 MB free"));
            Canvas canvas = canvas_for(&theme);
            screen_snapshot_write(&canvas, "mini-usb-overview",
                                  orientation * TEXT_SIZE_COUNT + size);
        }
    }
}
#endif

static void drive_rows_keep_their_places_and_show_a_long_free_size_whole(void)
{
    static const int APPEARANCES[] = {APPEARANCE_GRAPHITE, APPEARANCE_CLASSIC};
    for (int index = 0; index < 2; index++) {
        for (int orientation = 0; orientation < 2; orientation++) {
            for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
                Theme theme = theme_for(APPEARANCES[index], orientation, size);
                UsbScene scene = storage_scene(USB_SCENE_WRITING);
                AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVES);
                status.scene = &scene;
                int shot = index * 100 + orientation * 10 + size;
                bool compact = BOARD_COMPACT_DISPLAY && BOARD_DISPLAY_HEIGHT < 200 &&
                               theme_is_portrait(&theme);
                drive_shot(&theme, &scene, CARD_LONG_FREE_SECTORS, shot);
                CHECK(saw(compact ? "236 GB" : "236 GB free"));
                Rect lights = usb_screen_drive_lights(&theme, status, 1);
                drive_shot(&theme, &scene, CARD_SHORT_FREE_SECTORS, shot + 1000);
                CHECK(saw(compact ? "1.2 GB" : "1.2 GB free"));
                Rect again = usb_screen_drive_lights(&theme, status, 1);
                CHECK(lights.x == again.x && lights.y == again.y && lights.width == again.width);
            }
        }
    }
}

static void a_page_past_the_last_shows_the_overview(void)
{
    UsbScene scene = storage_scene(USB_SCENE_WRITING);
    Theme theme = medium(ORIENTATION_PORTRAIT);
    scene.page = 9;
    draw_text_of(&theme, storage_status(STR_USB_EJECT_DRIVES), &scene);
    CHECK(saw(i18n_text(STR_USB_RATE_UNIT)));
}

static void warnings_and_waits_have_no_details(void)
{
    Theme theme = medium(ORIENTATION_LANDSCAPE);
    UsbScene scene = storage_scene(USB_SCENE_WAITING);
    AppUsbStatus status = storage_status(STR_USB_WAITING_HINT);
    status.scene = &scene;
    CHECK_EQUAL(1, usb_screen_pages(&theme, status));
    scene = dac_scene(USB_SCENE_DAC_PLAYING);
    scene.menu = &menu.view;
    status.view = APP_USB_DAC;
    CHECK_EQUAL(1, usb_screen_pages(&theme, status));
}

static void age_an_old_sample(UsbScene *scene)
{
    scene->meter.history[USB_METER_WRITE][(scene->meter.newest + 15) % USB_METER_SAMPLES] = 9000;
}

static void a_new_sample_changes_only_the_graph(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        Theme theme = medium(orientation);
        UsbScene scene = storage_scene(USB_SCENE_WRITING);
        AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVES);
        draw_twice(&theme, status, &scene, age_an_old_sample);
        status.scene = &scene;
        UsbScreenLayout layout = usb_screen_layout(&theme, status);
        Rect graph = usb_screen_graph(&theme, &layout);
        CHECK(changed(&theme));
        CHECK_EQUAL(BOARD_COMPACT_DISPLAY, rect_is_empty(graph));
        if (BOARD_COMPACT_DISPLAY) {
            graph = usb_screen_column(&layout);
            graph.height = usb_screen_drive_lights(&theme, status, 0).y - graph.y;
        }
        CHECK(changes_stay_inside(&theme, graph));
    }
}

static void take_a_new_sample(UsbScene *scene, uint32_t moved)
{
    UsbMeter *meter = &scene->meter;
    uint32_t sectors[USB_METER_DIRECTIONS] = {meter->sectors[USB_METER_READ],
                                              meter->sectors[USB_METER_WRITE] + moved};
    usb_meter_sample(meter, sectors, meter->sampled_ms + USB_METER_PERIOD_MS);
    scene->rate = usb_meter_smooth(scene->rate, usb_meter_total(meter, 0));
    scene->lit[USB_METER_READ] = !scene->lit[USB_METER_READ];
}

static void draw_live_parts(const Canvas *canvas, const Theme *theme, AppUsbStatus status)
{
    HalBattery battery = {.known = true, .percent = 64, .usb_power = true};
    UsbScreenLive live = usb_screen_live(theme, status);
    for (int part = 0; part < USB_SCREEN_LIVE_PARTS; part++) {
        Rect area = live.parts[part];
        if (area.height > 0) {
            Canvas clipped = canvas_clipped(canvas, area);
            usb_screen_draw(&clipped, theme, battery, status);
        }
    }
}

static void check_live_redraw(const Theme *theme, UsbScene *scene, uint32_t moved)
{
    AppUsbStatus status = storage_status(STR_USB_EJECT_DRIVES);
    status.scene = scene;
    UsbScene old = *scene;
    take_a_new_sample(scene, moved);
    UsbScene next = *scene;
    Canvas canvas = canvas_for(theme);
    HalBattery battery = {.known = true, .percent = 64, .usb_power = true};
    usb_screen_draw(&canvas, theme, battery, status);
    memcpy(before, pixels, sizeof pixels);
    *scene = old;
    usb_screen_draw(&canvas, theme, battery, status);
    *scene = next;
    draw_live_parts(&canvas, theme, status);
    CHECK(!changed(theme));
}

static void check_live_history(const Theme *theme, uint8_t state)
{
    static const uint32_t MOVED[] = {16000, 90000, 40, 0, 0, 0, 0, 2000000, 7, 16000};
    UsbScene scene = storage_scene(state);
    for (uint32_t sample = 0; sample < 3 * sizeof MOVED / sizeof MOVED[0]; sample++) {
        check_live_redraw(theme, &scene, MOVED[sample % (sizeof MOVED / sizeof MOVED[0])]);
    }
}

static void a_new_sample_needs_only_the_live_parts_redrawn(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(APPEARANCE_NEON_NOIR, orientation, size);
            check_live_history(&theme, USB_SCENE_WRITING);
            check_live_history(&theme, USB_SCENE_READING);
            check_live_history(&theme, USB_SCENE_CONNECTED);
        }
    }
}

static void dac_overview_shows_format_output_and_host(void)
{
    Theme theme = theme_for(APPEARANCE_GRAPHITE, ORIENTATION_PORTRAIT, TEXT_SIZE_MEDIUM);
    UsbScene scene = dac_scene(USB_SCENE_DAC_PLAYING);
    AppUsbStatus status = {.view = APP_USB_DAC, .detail = NULL};
    draw_text_of(&theme, status, &scene);
    CHECK(saw("kHz"));
    CHECK(saw("24-bit · Playing"));
    CHECK(saw("3.5 mm · Gain Low"));
    CHECK(saw("35/60"));
    scene.dac.volume = 0;
    draw_text_of(&theme, status, &scene);
    CHECK(saw("0/60"));
    scene.dac.host_muted = true;
    draw_text_of(&theme, status, &scene);
    CHECK(saw("24-bit · Muted"));
}

static UsbDacPlan plan_of(const Theme *theme, const UsbScene *scene)
{
    AppUsbStatus status = {.view = APP_USB_DAC, .scene = scene};
    UsbScreenLayout layout = usb_screen_layout(theme, status);
    return usb_dac_plan(theme, &layout, scene);
}

static void dac_volume_bar_shows_empty_partial_and_full_in_each_layout(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(APPEARANCE_GRAPHITE, orientation, size);
            UsbScene scene = dac_scene(USB_SCENE_DAC_PLAYING);
            AppUsbStatus status =
                with_page_hint(&theme, (AppUsbStatus){.view = APP_USB_DAC}, &scene);
            Rect volume = plan_of(&theme, &scene).volume;
            int y = volume.y + volume.height - 3;
            int near = volume.x + volume.width / 4;
            int far = volume.x + volume.width * 3 / 4;
            Canvas canvas = canvas_for(&theme);
            static const uint8_t VOLUMES[] = {0, 35, HAL_AUDIO_VOLUME_MAX};
            for (size_t index = 0; index < sizeof VOLUMES / sizeof VOLUMES[0]; index++) {
                scene.dac.volume = VOLUMES[index];
                usb_screen_draw(&canvas, &theme, (HalBattery){0}, status);
                CHECK_EQUAL(index > 0, canvas_pixel_at(&canvas, near, y) == theme.colors.text);
                CHECK_EQUAL(index > 1, canvas_pixel_at(&canvas, far, y) == theme.colors.text);
                screen_snapshot_write(&canvas, "dac-volume",
                                      orientation * 100 + size * 10 + (int)index);
            }
        }
    }
}

#if !BOARD_INPUT_HAS_WHEEL
static void dac_volume_menu_shows_the_scale_while_adjusting_in_each_layout(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(APPEARANCE_GRAPHITE, orientation, size);
            UsbScene scene = dac_scene(USB_SCENE_DAC_PLAYING);
            UsbDacMenuConfig config = {.theme = &theme, .settings = {.volume = scene.dac.volume}};
            usb_dac_menu_open(&menu, config, 0);
            for (int index = 0; index < USB_DAC_ROW_VOLUME; index++) {
                usb_dac_menu_key(&menu, KEY_VOLUME_UP, 0);
            }
            usb_dac_menu_key(&menu, KEY_PLAY, 0);
            scene.menu = &menu.view;
            scene.hints = (const FooterHint[]){{FOOTER_KEY_VOL, STR_HINT_CHANGE},
                                               {FOOTER_KEY_PLAY, STR_DONE}};
            scene.hint_count = 2;
            Canvas canvas = canvas_for(&theme);
            AppUsbStatus status = {.view = APP_USB_DAC, .scene = &scene};
            text_spy_reset();
            usb_screen_draw(&canvas, &theme, (HalBattery){.known = true, .percent = 64}, status);
            CHECK(saw("35/60"));
            screen_snapshot_write(&canvas, "dac-volume-menu", orientation * 100 + size);
        }
    }
}
#endif

static void draw_menu_with_row(const Theme *theme, UsbScene *scene, int row)
{
    usb_dac_menu_open(&menu, (UsbDacMenuConfig){.theme = theme}, 0);
    for (int index = 0; index < row; index++) {
        usb_dac_menu_key(&menu, KEY_VOLUME_UP, 0);
    }
    scene->menu = &menu.view;
    Canvas canvas = canvas_for(theme);
    text_spy_reset();
    text_spy_sample_backgrounds(true);
    usb_screen_draw(&canvas, theme, (HalBattery){.known = true, .percent = 64},
                    (AppUsbStatus){.view = APP_USB_DAC, .scene = scene});
    text_spy_sample_backgrounds(false);
}

static int readable_words_on(Color bar)
{
    int found = 0;
    for (int index = 0; index < text_spy_count(); index++) {
        const TextSpyEntry *entry = text_spy_entry(index);
        for (int at = 0; at < entry->behind_count; at++) {
            if (entry->behind[at] == bar) {
                CHECK(contrast(entry->color, bar) >= 4.5);
                found++;
                break;
            }
        }
    }
    return found;
}

static void the_selected_dac_menu_row_is_readable_in_sleeve(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        Theme theme = theme_for(APPEARANCE_SLEEVE, orientation, TEXT_SIZE_MEDIUM);
        UsbScene scene = dac_scene(USB_SCENE_DAC_PLAYING);
        for (int row = 0; row < USB_DAC_ROW_COUNT; row++) {
            draw_menu_with_row(&theme, &scene, row);
            CHECK(readable_words_on(theme.colors.selection_background) >= 1);
        }
    }
}

static void check_menu_words(int size)
{
    int count = menu.model.count(&menu) - menu.view.top;
    for (int index = 0; index < count && index < menu.view.visible_rows; index++) {
        const char *label = menu.model.label(&menu, menu.view.top + index);
        const char *detail = menu.model.detail(&menu, menu.view.top + index);
        CHECK(size == TEXT_SIZE_LARGE || label == i18n_text(STR_PLUG_COMPUTER) || saw(label));
        CHECK(detail == NULL || saw(detail));
    }
}

static void draw_open_menu(const Theme *theme, UsbScene *scene, int snapshot)
{
    scene->menu = &menu.view;
    scene->menu_title = usb_dac_menu_title(&menu);
    Canvas canvas = canvas_for(theme);
    text_spy_reset();
    usb_screen_draw(&canvas, theme, (HalBattery){.known = true, .percent = 64},
                    (AppUsbStatus){.view = APP_USB_DAC, .scene = scene});
    CHECK(saw(scene->menu_title));
    screen_snapshot_write(&canvas, "dac-menu", snapshot);
}

static void the_dac_menu_fills_the_room_above_its_hints(void)
{
    static const FooterHint HINTS[] = {{FOOTER_KEY_PLAY, STR_HINT_CHANGE},
                                       {FOOTER_KEY_VOL, STR_HINT_CHOOSE}};
    for (int layout = 0; layout < ORIENTATION_COUNT * TEXT_SIZE_COUNT; layout++) {
        Theme theme =
            theme_for(APPEARANCE_SLEEVE, layout / TEXT_SIZE_COUNT, layout % TEXT_SIZE_COUNT);
        UsbScene scene = dac_scene(USB_SCENE_DAC_PLAYING);
        usb_dac_menu_open(&menu, (UsbDacMenuConfig){.theme = &theme}, 0);
        scene.menu = &menu.view;
        scene.hints = HINTS;
        scene.hint_count = 2;
        UsbScreenLayout place =
            usb_screen_layout(&theme, (AppUsbStatus){.view = APP_USB_DAC, .scene = &scene});
        int bottom = place.header.height + menu.view.visible_rows * theme.metrics.row_height;
        CHECK(bottom <= place.detail.y);
        CHECK(menu.view.visible_rows == USB_DAC_ROW_COUNT ||
              place.detail.y - bottom < theme.metrics.row_height);
        CHECK(!BOARD_INPUT_HAS_WHEEL || !theme_is_portrait(&theme) ||
              layout % TEXT_SIZE_COUNT == TEXT_SIZE_LARGE ||
              menu.view.visible_rows == USB_DAC_ROW_COUNT);
        draw_open_menu(&theme, &scene, 5000 + layout);
    }
}

static void dac_menu_rows_and_lists_fit_each_layout(void)
{
    for (int layout = 0; layout < ORIENTATION_COUNT * TEXT_SIZE_COUNT; layout++) {
        int size = layout % TEXT_SIZE_COUNT;
        Theme theme = theme_for(APPEARANCE_GRAPHITE, layout / TEXT_SIZE_COUNT, size);
        UsbScene scene = dac_scene(USB_SCENE_DAC_PLAYING);
        AppDacSettings settings = {.use_screen_timeout = true, .headphones = UINT8_MAX};
        usb_dac_menu_open(&menu, (UsbDacMenuConfig){.theme = &theme, .settings = settings}, 0);
        for (int row = 0; row < USB_DAC_ROW_COUNT; row++) {
            draw_open_menu(&theme, &scene, layout * 100 + row);
            check_menu_words(size);
            if (row < USB_DAC_ROW_SCREEN_TIMEOUT) {
                usb_dac_menu_key(&menu, KEY_PLAY, 0);
                draw_open_menu(&theme, &scene, layout * 100 + 50 + row);
                check_menu_words(size);
                usb_dac_menu_key(&menu, KEY_BACK, 0);
            }
            usb_dac_menu_key(&menu, KEY_VOLUME_UP, 0);
        }
    }
}

static void dac_details_show_what_the_session_measured(void)
{
    static const char *const texts[] = {
        "44100 Hz · 24-bit", "UAC2 alt 2 · 2 ch", "20 ms (17-23)", "+12 ppm", "5.5237",
        "Low · reg 0x10",    "-12.5 dB",          "265 kB/s",      "12:34"};
    Theme theme = theme_for(APPEARANCE_GRAPHITE, ORIENTATION_PORTRAIT, TEXT_SIZE_MEDIUM);
    UsbScene scene = dac_scene(USB_SCENE_DAC_PLAYING);
    AppUsbStatus status = {.view = APP_USB_DAC, .scene = &scene};
    CHECK_EQUAL(BOARD_COMPACT_DISPLAY ? 3 : 2, usb_screen_pages(&theme, status));
    scene.dac.host_volume = -12 * 256 - 128;
    for (size_t index = 0; index < sizeof texts / sizeof texts[0]; index++) {
        CHECK(details_show(&theme, status, &scene, texts[index]));
    }
    scene.dac.seconds = 3725;
    CHECK(details_show(&theme, status, &scene, "1:02:05"));
    scene.dac.host_volume = 0;
    CHECK(details_show(&theme, status, &scene, "0 dB"));
    CHECK(!details_show(&theme, status, &scene, "+0.0 dB"));
    scene.dac.host_volume = 2;
    CHECK(details_show(&theme, status, &scene, "0 dB"));
    scene.dac.host_volume = -2;
    CHECK(details_show(&theme, status, &scene, "0 dB"));
}

static void count_service(void)
{
    registered_draws++;
}

static int draw_dac_band(const Theme *theme, AppUsbStatus status, Rect band)
{
    Canvas canvas = canvas_for(theme);
    Canvas clipped = canvas_clipped(&canvas, band);
    text_spy_reset();
    registered_draws = 0;
    usb_screen_draw(&clipped, theme, (HalBattery){.known = true, .percent = 64}, status);
    return registered_draws;
}

static void check_rect(Rect expected, Rect actual)
{
    CHECK_EQUAL(expected.x, actual.x);
    CHECK_EQUAL(expected.y, actual.y);
    CHECK_EQUAL(expected.width, actual.width);
    CHECK_EQUAL(expected.height, actual.height);
}

static void bar_changes_cover_only_the_segments_that_change(void)
{
    Theme theme = medium(ORIENTATION_LANDSCAPE);
    Rect row = {25, 40, 160, 15};
    UsbDacStrip strip = usb_dac_bar_strip(&theme, row);
    CHECK(strip.count > 10);
    CHECK_EQUAL(row.x + row.width,
                strip.cell.x + (strip.count - 1) * strip.pitch + strip.cell.width);
    Rect all = {strip.cell.x, row.y, row.x + row.width - strip.cell.x, row.height};
    check_rect(all, usb_dac_strip_change(&strip, 0, UINT8_MAX));
    check_rect(all, usb_dac_strip_change(&strip, UINT8_MAX, 0));
    check_rect((Rect){0}, usb_dac_strip_change(&strip, 0, 1));
    Rect upper = usb_dac_strip_change(&strip, UINT8_MAX / 2, UINT8_MAX);
    CHECK(upper.x > all.x && upper.width < all.width);
    CHECK_EQUAL(all.x + all.width, upper.x + upper.width);
}

static void check_facts_redraw(const Theme *theme, UsbScene scene)
{
    AppUsbStatus status = with_page_hint(theme, (AppUsbStatus){.view = APP_USB_DAC}, &scene);
    Rect full = {0, 0, theme->metrics.screen_width, theme->metrics.screen_height};
    UsbDacPlan plan = plan_of(theme, &scene);
    draw_dac_band(theme, status, full);
    scene.dac.volume = 19;
    draw_dac_band(theme, status, usb_dac_fact_area(&plan, true));
    CHECK(!saw("24-bit · Playing"));
    memcpy(before, pixels, sizeof pixels);
    draw_dac_band(theme, status, full);
    CHECK(!changed(theme));
    scene.dac.gain = 1;
    scene.dac.rate = 192000;
    draw_dac_band(theme, status, usb_dac_fact_area(&plan, false));
    memcpy(before, pixels, sizeof pixels);
    draw_dac_band(theme, status, full);
    CHECK(!changed(theme));
}

static void dac_facts_match_the_overview_in_each_layout(void)
{
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(APPEARANCE_GRAPHITE, orientation, size);
            UsbScene scene = dac_scene(USB_SCENE_DAC_PLAYING);
            check_facts_redraw(&theme, scene);
            scene.dac.bits = 0;
            check_facts_redraw(&theme, scene);
        }
    }
}

static void a_dac_band_draws_the_state_only_when_visible(void)
{
    Theme theme = medium(ORIENTATION_LANDSCAPE);
    UsbScene scene = dac_scene(USB_SCENE_DAC_PLAYING);
    scene.high_speed = true;
    scene.service = count_service;
    AppUsbStatus status = {.view = APP_USB_DAC, .scene = &scene};
    UsbDacPlan plan = plan_of(&theme, &scene);
    Rect line = plan.volume;
    draw_dac_band(&theme, status, (Rect){line.x, line.y + 2, line.width, 1});
    CHECK(!saw("24-bit · Playing"));
    line = plan.status;
    int y = line.y + line.height / 2;
    int calls = draw_dac_band(&theme, status, (Rect){line.x, y, line.width, 1});
    CHECK(saw("24-bit · Playing"));
    CHECK(calls >= 8);
}

#if BOARD_COMPACT_DISPLAY
static void a_compact_dac_prompt_redraws_both_lines(void)
{
    Theme theme = medium(ORIENTATION_PORTRAIT);
    UsbScene scene = dac_scene(USB_SCENE_DAC_CHOOSE);
    AppUsbStatus status = with_page_hint(&theme, (AppUsbStatus){.view = APP_USB_DAC}, &scene);
    Canvas canvas = canvas_for(&theme);
    draw_dac_band(&theme, status, canvas.bounds);
    memcpy(before, pixels, sizeof pixels);
    Rect band = plan_of(&theme, &scene).figures;
    band.y += font_line_height(theme.fonts.title);
    canvas_fill_rect(&canvas, band, theme.colors.background);
    draw_dac_band(&theme, status, band);
    CHECK(!changed(&theme));
}
#endif

static void rendering_service_preserves_the_complete_dac_frame(void)
{
    Theme theme = theme_for(APPEARANCE_GRAPHITE, ORIENTATION_LANDSCAPE, TEXT_SIZE_MEDIUM);
    UsbScene scene = dac_scene(USB_SCENE_DAC_PLAYING);
    AppUsbStatus status = {.view = APP_USB_DAC, .detail = NULL, .scene = &scene};
    Canvas canvas = canvas_for(&theme);
    usb_screen_draw(&canvas, &theme, (HalBattery){.known = true, .percent = 64}, status);
    memcpy(before, pixels, sizeof pixels);
    registered_draws = 0;
    scene.service = count_service;
    usb_screen_draw(&canvas, &theme, (HalBattery){.known = true, .percent = 64}, status);
    CHECK(registered_draws > 8);
    CHECK_EQUAL(0, memcmp(before, pixels, sizeof pixels));
}

#ifdef ECHO_TEST_GLYPHS
enum {
    HANGUL_FIRST = 0xAC00,
    FIRST_CJK = 0x2E80,
    HANGUL_GLYPHS = 9216,
    HANGUL_SPREAD = HANGUL_GLYPHS / 3,
    EXTRA_FONT_CAPACITY = 1000000
};

typedef struct ExtraFile {
    uint8_t bytes[EXTRA_FONT_CAPACITY];
    uint32_t size;
    uint32_t reads;
} ExtraFile;

static ExtraFile extra_file;

static bool read_extra_file(void *context, uint32_t face, uint32_t offset, void *buffer,
                            uint32_t length)
{
    (void)context;
    (void)face;
    extra_file.reads++;
    if (offset > extra_file.size || length > extra_file.size - offset) {
        return false;
    }
    memcpy(buffer, extra_file.bytes + offset, length);
    return true;
}

static size_t put_hangul(char *text, uint32_t codepoint)
{
    text[0] = (char)(0xE0 | codepoint >> 12);
    text[1] = (char)(0x80 | (codepoint >> 6 & 0x3F));
    text[2] = (char)(0x80 | (codepoint & 0x3F));
    return 3;
}

static void hangul_text(const char *english, char *text, size_t capacity)
{
    uint32_t hash = hash_update(HASH_START, english, strlen(english));
    size_t length = 0;
    for (uint32_t third = 0; third < 3; third++) {
        uint32_t pick = hash_update(hash, &third, sizeof third) % HANGUL_SPREAD;
        length += put_hangul(text + length, HANGUL_FIRST + third * HANGUL_SPREAD + pick);
    }
    for (const char *cursor = english; *cursor != '\0' && length + 4 < capacity; cursor++) {
        if (cursor[0] == '{' && cursor[1] != '\0' && cursor[2] == '}') {
            memcpy(text + length, cursor, 3);
            length += 3;
        } else if (*cursor == '\n') {
            text[length++] = '\n';
        }
    }
    text[length] = '\0';
}

static void attach_hangul_extra_font(void)
{
    static const char *const languages[] = {"ko"};
    TestExtraFont font = {.languages = languages, .language_count = 1};
    for (uint32_t face = 0; face < FONT_PACK_EXTRA_FACES; face++) {
        font.faces[face] = (TestGlyphFace){HANGUL_GLYPHS, HANGUL_FIRST, 1, 0, 0};
    }
    extra_file.size = test_extra_font_build(extra_file.bytes, EXTRA_FONT_CAPACITY, &font);
    CHECK(font_pack_attach_extra((FontPackReader){read_extra_file, NULL}, extra_file.size));
}

static bool held(const void *font, uint32_t codepoint)
{
    const Font *drawn = font;
    return drawn->pack_face != 0 &&
           font_pack_find(drawn->pack_face - 1u + FONT_PACK_IMAGE_FACES, codepoint) != NULL;
}

static int unheld_glyphs_drawn(void)
{
    int unheld = 0;
    for (int index = 0; index < text_spy_count(); index++) {
        const TextSpyEntry *entry = text_spy_entry(index);
        const char *cursor = entry->shown;
        for (uint32_t codepoint = utf8_next(&cursor); codepoint != 0;
             codepoint = utf8_next(&cursor)) {
            if (codepoint >= FIRST_CJK && !held(entry->font, codepoint)) {
                printf("  not held: U+%04X in \"%s\" (face %u)\n", (unsigned)codepoint,
                       entry->shown, (unsigned)((const Font *)entry->font)->pack_face);
                unheld++;
            }
        }
    }
    return unheld;
}

static void draw_language_variants(const Theme *theme, Variant *list, int count, bool dac)
{
    if (dac) {
        usb_dac_menu_open(&menu, (UsbDacMenuConfig){.theme = theme}, 0);
    }
    Canvas canvas = canvas_for(theme);
    for (int index = 0; index < count; index++) {
        AppUsbStatus status = list[index].status;
        status.scene = &list[index].scene;
        if ((status.view == APP_USB_DAC) != dac ||
            list[index].scene.page >= usb_screen_pages(theme, status)) {
            continue;
        }
        status = with_page_hint(theme, status, &list[index].scene);
        text_spy_reset();
        usb_screen_draw(&canvas, theme,
                        (HalBattery){.known = true, .percent = 64, .usb_power = true}, status);
        CHECK_EQUAL(0, unheld_glyphs_drawn());
    }
}

static void storage_screens_draw_every_battery_state(void)
{
    static const HalBattery BATTERIES[] = {
        {.known = true, .percent = 64, .usb_power = true, .charging = true},
        {.known = true, .percent = 64, .usb_power = true, .charge_disabled = true},
        {.known = true, .percent = 6, .usb_power = true, .charging = true},
        {.known = true, .percent = 100, .usb_power = true, .charging = true},
    };
    static const uint8_t STATES[] = {USB_SCENE_CONNECTED, USB_SCENE_WRITING, USB_SCENE_WAITING,
                                     USB_SCENE_UNPLUGGED};
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(APPEARANCE_GRAPHITE, orientation, size);
            for (int kind = 0; kind < 4; kind++) {
                for (int state = 0; state < 4; state++) {
                    UsbScene scene = storage_scene(STATES[state]);
                    AppUsbStatus status =
                        with_page_hint(&theme, storage_status(STR_USB_EJECT_DRIVES), &scene);
                    Canvas canvas = canvas_for(&theme);
                    text_spy_reset();
                    usb_screen_draw(&canvas, &theme, BATTERIES[kind], status);
                    layout_holds_together(&theme, status);
                    screen_snapshot_write(&canvas, "storage-battery",
                                          orientation * 1000 + size * 100 + kind * 10 + state);
                }
            }
        }
    }
}

static double sharpest_ink(const Theme *theme, Rect area)
{
    int width = theme->metrics.screen_width;
    Color ground = pixels[(area.y + area.height - 1) * width + area.x];
    double best = 1.0;
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            double ratio = contrast(pixels[y * width + x], ground);
            best = ratio > best ? ratio : best;
        }
    }
    return best;
}

static void every_theme_keeps_the_storage_hints_legible(void)
{
    HalBattery battery = {.known = true, .percent = 64, .usb_power = true, .charging = true};
    for (int appearance = 0; appearance < THEMES; appearance++) {
        for (int orientation = 0; orientation < 2; orientation++) {
            Theme theme = theme_for(appearance, orientation, TEXT_SIZE_MEDIUM);
            UsbScene scene = storage_scene(USB_SCENE_WRITING);
            AppUsbStatus status =
                with_page_hint(&theme, storage_status(STR_USB_EJECT_DRIVES), &scene);
            Canvas canvas = canvas_for(&theme);
            usb_screen_draw(&canvas, &theme, battery, status);
            int line = font_line_height(theme.fonts.small);
            Rect last = {0, theme.metrics.screen_height - line, theme.metrics.screen_width, line};
            CHECK(sharpest_ink(&theme, last) >= 4.5);
        }
    }
}

static void draw_storage_band(const Theme *theme, HalBattery battery, AppUsbStatus status,
                              Rect band)
{
    Canvas canvas = canvas_for(theme);
    Canvas clipped = canvas_clipped(&canvas, band);
    usb_screen_draw(&clipped, theme, battery, status);
}

static void a_battery_change_redraws_inside_the_header(void)
{
    static const HalBattery STEPS[] = {
        {.known = true, .percent = 100, .usb_power = true, .charging = true},
        {.known = true, .percent = 6, .usb_power = true, .charging = true},
        {.known = true, .percent = 64, .usb_power = true, .charge_disabled = true},
        {.known = true, .percent = 100, .usb_power = true, .charging = true},
    };
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(APPEARANCE_GRAPHITE, orientation, size);
            UsbScene scene = storage_scene(USB_SCENE_WRITING);
            AppUsbStatus status =
                with_page_hint(&theme, storage_status(STR_USB_EJECT_DRIVES), &scene);
            Rect screen = {0, 0, theme.metrics.screen_width, theme.metrics.screen_height};
            Rect header = {0, 0, theme.metrics.screen_width, usb_screen_header_height(&theme)};
            draw_storage_band(&theme, STEPS[0], status, screen);
            for (int step = 1; step < 4; step++) {
                draw_storage_band(&theme, STEPS[step], status, header);
                memcpy(before, pixels, sizeof pixels);
                draw_storage_band(&theme, STEPS[step], status, screen);
                CHECK(!changed(&theme));
            }
        }
    }
}

static void the_battery_level_never_squeezes_the_title(void)
{
    static const HalBattery LEVELS[] = {
        {.known = false},
        {.known = true, .percent = 100, .usb_power = true, .charging = true},
    };
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(APPEARANCE_GRAPHITE, orientation, size);
            for (int level = 0; level < 2; level++) {
                UsbScene storage = storage_scene(USB_SCENE_CONNECTED);
                UsbScene dac = dac_scene(USB_SCENE_DAC_PLAYING);
                AppUsbStatus views[] = {
                    with_page_hint(&theme, storage_status(STR_USB_EJECT_DRIVES), &storage),
                    {.view = APP_USB_DAC, .scene = &dac}};
                for (int view = 0; view < 2; view++) {
                    Canvas canvas = canvas_for(&theme);
                    text_spy_reset();
                    usb_screen_draw(&canvas, &theme, LEVELS[level], views[view]);
                    CHECK(saw(i18n_text(view == 0
                                            ? (BOARD_COMPACT_DISPLAY ? STR_USB : STR_USB_STORAGE)
                                            : STR_PLUG_DAC_SHORT)));
                }
            }
        }
    }
}

static void serve_usb_text(void)
{
}

static void storage_scenes_draw_only_held_glyphs_while_the_drive_is_shared(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    uint32_t size = test_pack_build(pack, (TestPackLanguage){"ko", "Hangul", hangul_text});
    CHECK(i18n_attach(pack, size));
    sim_glyphs_attach();
    attach_hangul_extra_font();
    Variant list[VARIANTS];
    int count = variants(list);
    for (int orientation = 0; orientation < 2; orientation++) {
        for (int text_size = 0; text_size < TEXT_SIZE_COUNT; text_size++) {
            Theme theme = theme_for(0, orientation, text_size);
            extra_font_hold_for_usb(&theme);
            text_set_service(serve_usb_text);
            uint32_t reads = extra_file.reads;
            uint32_t image_reads = sim_glyphs_read_count();
            draw_language_variants(&theme, list, count, false);
            CHECK_EQUAL(reads, extra_file.reads);
            CHECK_EQUAL(image_reads, sim_glyphs_read_count());
            text_set_service(NULL);
            font_pack_hold(FONT_PACK_HOLD_NONE);
        }
    }
    font_pack_detach_extra();
    i18n_detach();
}

static uint32_t load_face(const char *name, uint8_t *out, uint32_t capacity)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s.bin", ECHO_GLYPH_PACK_DIRECTORY, name);
    FILE *file = fopen(path, "rb");
    uint32_t size = file != NULL ? (uint32_t)fread(out, 1, capacity, file) : 0;
    if (file != NULL) {
        fclose(file);
    }
    return size;
}

static void attach_chinese_extra_font(void)
{
    static const char *const names[FONT_PACK_EXTRA_FACES] = {
        "inter_regular_16_latin1_sc", "inter_regular_22_sc",  "inter_semibold_22_sc",
        "inter_regular_18_sc",        "inter_semibold_18_sc", "inter_regular_26_sc",
        "inter_semibold_26_sc"};
    memset(extra_file.bytes, 0, sizeof extra_file.bytes);
    uint32_t at = FONT_PACK_SECTOR_BYTES;
    for (uint32_t face = 0; face < FONT_PACK_EXTRA_FACES; face++) {
        uint32_t size = load_face(names[face], extra_file.bytes + at, EXTRA_FONT_CAPACITY - at);
        CHECK(size > 0);
        bytes_put_le32(extra_file.bytes + FONT_PACK_EXTRA_TABLE + 8 * face, at);
        bytes_put_le32(extra_file.bytes + FONT_PACK_EXTRA_TABLE + 8 * face + 4, size);
        at += (size + FONT_PACK_SECTOR_BYTES - 1) / FONT_PACK_SECTOR_BYTES * FONT_PACK_SECTOR_BYTES;
    }
    memcpy(extra_file.bytes, "EGXF\x01\x07", 6);
    bytes_put_le32(extra_file.bytes + 8, at);
    test_extra_font_seal(extra_file.bytes);
    extra_file.size = at;
    CHECK(font_pack_attach_extra((FontPackReader){read_extra_file, NULL}, extra_file.size));
}

static const uint16_t HAN[] = {
    0x4E00, 0x4E0A, 0x4E0D, 0x4E22, 0x4E2A, 0x4E3B, 0x4E4B, 0x4EAE, 0x4EC5, 0x4EE5, 0x4EFB, 0x4F1A,
    0x4F4E, 0x4F55, 0x4F5C, 0x4F9B, 0x500D, 0x50A8, 0x5145, 0x5149, 0x5171, 0x5176, 0x5185, 0x5199,
    0x51FA, 0x5206, 0x522B, 0x5236, 0x524D, 0x52A8, 0x5305, 0x5361, 0x5386, 0x53D6, 0x53EF, 0x540C,
    0x540E, 0x542F, 0x548C, 0x56DE, 0x56FE, 0x5747, 0x58A8, 0x58F0, 0x590D, 0x591C, 0x5939, 0x5B54,
    0x5B89, 0x5B9A, 0x5BB9, 0x5BFC, 0x5C0F, 0x5C4F, 0x5DF2, 0x5E55, 0x5E76, 0x5E94, 0x5F00, 0x5F39,
    0x5F55, 0x5FC3, 0x6001, 0x606F, 0x610F, 0x6216, 0x6253, 0x627E, 0x62E9, 0x6309, 0x6389, 0x63A5,
    0x63D2, 0x64AD, 0x6536, 0x653E, 0x6574, 0x65AD, 0x65C1, 0x65E5, 0x662F, 0x6682, 0x66F2, 0x6700,
    0x672A, 0x673A, 0x6790, 0x6807, 0x683C, 0x6A21, 0x6A59, 0x6B62, 0x6B64, 0x6BEB, 0x6C60, 0x6CD5,
    0x6D4B, 0x6D77, 0x6DFB, 0x6E90, 0x70B9, 0x7136, 0x7259, 0x7279, 0x72EC, 0x73AF, 0x7528, 0x7535,
    0x7559, 0x76CA, 0x76EE, 0x7761, 0x77F3, 0x79D2, 0x79FB, 0x7AE0, 0x7B49, 0x7C73, 0x7C89, 0x7D2B,
    0x7EA7, 0x7EBF, 0x7EE7, 0x7EFF, 0x7F6E, 0x8033, 0x81EA, 0x827A, 0x843D, 0x85CF, 0x8861, 0x88C5,
    0x89C8, 0x8A00, 0x8BA4, 0x8BCD, 0x8BE5, 0x8BFB, 0x8D1D, 0x8DB3, 0x8DF3, 0x8F91, 0x8FB9, 0x8FD1,
    0x8FDE, 0x9012, 0x90E8, 0x91CA, 0x949F, 0x9501, 0x957F, 0x95ED, 0x964D, 0x968F, 0x9752, 0x9762,
    0x9879, 0x9884, 0x989C, 0x9996};

static void han_text(const char *english, char *text, size_t capacity)
{
    size_t length = 0;
    const char *cursor = english;
    while (*cursor != '\0' && length + 7 < capacity) {
        size_t letters = 0;
        while ((cursor[letters] | 0x20) >= 'a' && (cursor[letters] | 0x20) <= 'z') {
            letters++;
        }
        if (letters == 0) {
            text[length++] = *cursor++;
            continue;
        }
        uint32_t hash = hash_update(HASH_START, cursor, letters);
        size_t count = sizeof HAN / sizeof HAN[0];
        length += put_hangul(text + length, HAN[hash % count]);
        length += put_hangul(text + length, HAN[(hash >> 12) % count]);
        cursor += letters;
    }
    text[length] = '\0';
}

static void check_held_text(const Font *font, const StringId *ids, size_t count)
{
    for (size_t index = 0; index < count; index++) {
        const char *text = i18n_text(ids[index]);
        for (uint32_t codepoint = utf8_next(&text); codepoint != 0; codepoint = utf8_next(&text)) {
            const Glyph *glyph = font_find_glyph(font, codepoint);
            CHECK(glyph != NULL && glyph->codepoint == codepoint);
        }
    }
}

static void all_chinese_storage_text_is_held(const Theme *theme)
{
    static const StringId details[] = {
        STR_USB_STAT_INTERNAL,    STR_USB_STAT_CARD,   STR_USB_STAT_READ, STR_USB_STAT_WRITTEN,
        STR_USB_STAT_COMMANDS,    STR_USB_STAT_FREE,   STR_USB_STAT_PEAK, STR_USB_STAT_AVERAGE,
        STR_USB_STAT_BUSY,        STR_USB_STAT_ERRORS, STR_USB_STAT_LINK, STR_USB_DAC_TIME,
        STR_USB_ERRORS_VALUE,     STR_USB_LINK_HIGH,   STR_USB_LINK_FULL, STR_USB_UNKNOWN,
        STR_USB_STAT_PER_COMMAND, STR_USB_KB,          STR_USB_MB_S,      STR_USB_KB_S,
        STR_HINT_MORE_STATS,      STR_HINT_RETURN,     STR_POWER_UNKNOWN,
    };
    check_held_text(theme->fonts.small, details, sizeof details / sizeof details[0]);
}

static void a_chinese_menu_draws_all_storage_pages_from_held_glyphs(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    uint32_t bytes = test_pack_build(pack, (TestPackLanguage){"zh-CN", "Chinese", han_text});
    CHECK(i18n_attach(pack, bytes));
    sim_glyphs_attach();
    attach_chinese_extra_font();
    Variant list[VARIANTS];
    int count = variants(list);
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        Theme theme = theme_for(0, 0, size);
        extra_font_hold_for_usb(&theme);
        text_set_service(serve_usb_text);
        uint32_t reads = extra_file.reads;
        uint32_t image_reads = sim_glyphs_read_count();
        all_chinese_storage_text_is_held(&theme);
        printf("  Chinese USB text held at size %d: %u bytes\n", size,
               (unsigned)font_pack_held_bytes());
        for (int orientation = 0; orientation < 2; orientation++) {
            default_theme_set_orientation(&theme, (Orientation)orientation);
            draw_language_variants(&theme, list, count, false);
        }
        CHECK_EQUAL(reads, extra_file.reads);
        CHECK_EQUAL(image_reads, sim_glyphs_read_count());
        text_set_service(NULL);
        font_pack_hold(FONT_PACK_HOLD_NONE);
        for (int orientation = 0; orientation < 2; orientation++) {
            default_theme_set_orientation(&theme, (Orientation)orientation);
            draw_language_variants(&theme, list, count, true);
        }
    }
    font_pack_detach_extra();
    i18n_detach();
}
static void the_translated_usb_titles_fit_the_portrait_header_with_the_mark(void)
{
    static const char *const TITLES[] = {"USB-Speicher",  "USB-Audio",     "USB-Strom",
                                         "USBストレージ", "USBオーディオ", "USB給電"};
    sim_glyphs_attach();
    for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
        Theme theme = theme_for(0, ORIENTATION_PORTRAIT, size);
        UsbScreenLayout layout = usb_screen_layout(&theme, storage_status(STR_USB_EJECT_DRIVES));
        Rect row = layout.header;
        row.height = font_line_height(theme.fonts.header);
        Rect mark = brand_mark_lead_area(row, theme.fonts.header);
        int room = row.width - brand_mark_lead_step(mark);
        for (int index = 0; index < 6; index++) {
            CHECK(text_width(theme.fonts.header, TITLES[index]) <= room);
        }
    }
}

#endif

static const uint8_t RTL_DAC_BITMAP[] = {0xFF, 0xFF, 0xFF, 0xFF};

static const Glyph RTL_DAC_GLYPHS[] = {
    {' ', 0, 0, 0, 0, 0, 3},    {'+', 0, 2, 2, 0, 5, 4},    {'-', 0, 2, 2, 0, 5, 4},
    {'.', 0, 1, 1, 0, 1, 3},    {'/', 0, 2, 2, 0, 5, 4},    {'0', 0, 2, 2, 0, 5, 4},
    {'1', 0, 2, 2, 0, 5, 4},    {'2', 0, 2, 2, 0, 5, 4},    {'3', 0, 2, 2, 0, 5, 4},
    {'4', 0, 2, 2, 0, 5, 4},    {'5', 0, 2, 2, 0, 5, 4},    {'6', 0, 2, 2, 0, 5, 4},
    {'7', 0, 2, 2, 0, 5, 4},    {'8', 0, 2, 2, 0, 5, 4},    {'9', 0, 2, 2, 0, 5, 4},
    {'B', 0, 2, 2, 0, 5, 4},    {'H', 0, 2, 2, 0, 5, 4},    {'L', 0, 2, 2, 0, 5, 4},
    {'R', 0, 2, 2, 0, 5, 4},    {'d', 0, 2, 2, 0, 5, 4},    {'k', 0, 2, 2, 0, 5, 4},
    {'m', 0, 2, 2, 0, 5, 4},    {'s', 0, 2, 2, 0, 5, 4},    {'z', 0, 2, 2, 0, 5, 4},
    {0x05D0, 0, 3, 2, 0, 5, 5}, {0x05D1, 0, 3, 2, 0, 5, 5}, {0x05DC, 0, 3, 2, 0, 5, 5},
    {0x05DD, 0, 3, 2, 0, 5, 5}, {0x05E9, 0, 3, 2, 0, 5, 5}, {0x2026, 0, 2, 1, 0, 1, 3},
};

static const Font RTL_DAC_FONT = {
    .glyphs = RTL_DAC_GLYPHS,
    .bitmap = RTL_DAC_BITMAP,
    .glyph_count = sizeof RTL_DAC_GLYPHS / sizeof RTL_DAC_GLYPHS[0],
    .bitmap_size = sizeof RTL_DAC_BITMAP,
    .ascent = 7,
    .descent = 3,
};

static void hebrew_dac_text(const char *english, char *text, size_t capacity)
{
    static const char WORD[] = "\xD7\xA9\xD7\x9C\xD7\x9D";
    size_t length = sizeof WORD - 1;
    memcpy(text, WORD, length);
    for (const char *cursor = english; *cursor != '\0' && length + 4 < capacity; cursor++) {
        if (cursor[0] == '{' && cursor[1] != '\0' && cursor[2] == '}') {
            text[length++] = ' ';
            memcpy(text + length, cursor, 3);
            length += 3;
        }
    }
    text[length] = '\0';
}

static bool area_has_color(const Canvas *canvas, Rect area, Color color)
{
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            if (canvas_pixel_at(canvas, x, y) == color) {
                return true;
            }
        }
    }
    return false;
}

static void rtl_dac_rows_and_menu_keep_bars_and_scrollbar_clear_of_text(void)
{
    static uint8_t pack[TEST_PACK_CAPACITY];
    uint32_t size = test_pack_build(pack, (TestPackLanguage){"he", "Hebrew", hebrew_dac_text});
    pack[TEST_PACK_FLAGS_FIELD] = I18N_RTL;
    test_pack_seal(pack, size);
    CHECK(i18n_attach(pack, size));

    Theme theme = theme_for(APPEARANCE_GRAPHITE, ORIENTATION_LANDSCAPE, TEXT_SIZE_MEDIUM);
    theme.fonts.small = &RTL_DAC_FONT;
    theme.colors.text_secondary = COLOR_RGB(255, 0, 255);
    theme.colors.success = COLOR_RGB(0, 255, 0);
    UsbScene scene = dac_scene(USB_SCENE_DAC_PLAYING);
    scene.dac.volume = 30;
    scene.dac.buffer_ms = 20;
    scene.dac.buffer_average_ms = 20;
    AppUsbStatus status = {.view = APP_USB_DAC, .scene = &scene};
    Canvas canvas = canvas_for(&theme);
    usb_screen_draw(&canvas, &theme, (HalBattery){.known = true, .percent = 64}, status);

    UsbDacPlan plan = plan_of(&theme, &scene);
    for (int side = 0; side < USB_SCENE_CHANNELS; side++) {
        Rect face = plan.faces[side];
        UsbDacStrip strip = usb_dac_bar_strip(&theme, face);
        Rect name = {face.x, face.y, strip.cell.x - face.x, face.height};
        Rect bar = {strip.cell.x, face.y, face.x + face.width - strip.cell.x, face.height};
        CHECK(area_has_color(&canvas, name, theme.colors.text_secondary));
        CHECK(!area_has_color(&canvas, bar, theme.colors.text_secondary));
    }

    Theme menu_theme = theme_for(APPEARANCE_GRAPHITE, ORIENTATION_LANDSCAPE, TEXT_SIZE_LARGE);
    usb_dac_menu_open(&menu, (UsbDacMenuConfig){.theme = &menu_theme}, 0);
    menu.view.visible_rows = 3;
    scene.menu = &menu.view;
    scene.hints = MENU_HINTS;
    scene.hint_count = 2;
    status = (AppUsbStatus){.view = APP_USB_DAC, .scene = &scene};
    UsbScreenLayout layout = usb_screen_layout(&menu_theme, status);
    Rect row0 = usb_screen_dac_menu_row_area(&menu_theme, &layout, &menu.view, 0);
    int bar = menu_theme.metrics.scrollbar_width + menu_theme.metrics.scrollbar_inset;
    CHECK_EQUAL(bar, row0.x);
    CHECK_EQUAL(menu_theme.metrics.screen_width - bar, row0.width);

    Canvas menu_canvas = canvas_for(&menu_theme);
    usb_screen_draw(&menu_canvas, &menu_theme, (HalBattery){.known = true, .percent = 64}, status);
    Rect left_bar = {menu_theme.metrics.scrollbar_inset, row0.y, menu_theme.metrics.scrollbar_width,
                     row0.height};
    CHECK(area_has_color(
        &menu_canvas, left_bar,
        color_between(menu_theme.colors.scrollbar_thumb, menu_theme.colors.text, 1, 3)));
    CHECK(!area_has_color(&menu_canvas, left_bar, menu_theme.colors.accent));

    i18n_detach();
}

static void a_fresh_storage_session_shows_where_to_copy_music_fonts(void)
{
    UsbScene scene = storage_scene(USB_SCENE_CONNECTED);
    scene.written_kib = 0;
    char hint[USB_SCREEN_TEXT_CAPACITY];
    usb_screen_format_one(hint, STR_USB_MUSIC_FONT, MUSIC_FONT_URL);
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        if (USB_SCREEN_FOCUS && !orientation_is_portrait((Orientation)orientation)) {
            continue;
        }
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(APPEARANCE_GRAPHITE, orientation, size);
            draw_text_of(&theme, storage_status(STR_USB_EJECT_DRIVES), &scene);
            CHECK(saw_start(hint));
            CHECK(saw(i18n_text(STR_USB_STATE_CONNECTED)));
            bool url = false;
            for (int i = 0; i < text_spy_count(); i++) {
                url |= strstr(text_spy_entry(i)->shown, MUSIC_FONT_URL) != NULL;
            }
            CHECK(url);
            CHECK(saw_start(i18n_text(STR_USB_EJECT_DRIVES)));
        }
    }
    scene.busy = true;
    Theme theme = medium(ORIENTATION_LANDSCAPE);
    draw_text_of(&theme, storage_status(STR_USB_EJECT_DRIVES), &scene);
    CHECK(!saw_start(hint));
    CHECK(saw(i18n_text(STR_USB_RATE_UNIT)));
}

#if USB_SCREEN_FOCUS
static const HalBattery FOCUS_BATTERY = {.known = true, .percent = 64, .usb_power = true};

static bool saw_hint(FooterHint hint)
{
    return saw(footer_hints_key_name((FooterKey)hint.key)) && saw(i18n_text((StringId)hint.verb));
}

static void check_all_hints_shown(const Theme *theme, UsbScene scene)
{
    AppUsbStatus status = with_page_hint(theme, storage_status(STR_USB_EJECT_DRIVES), &scene);
    Canvas canvas = canvas_for(theme);
    Rect band = usb_screen_layout(theme, status).detail;
    int rows = theme_is_portrait(theme) ? scene.hint_count : 1;
    CHECK_EQUAL(rows * (font_line_height(theme->fonts.small) + FOOTER_LINE_SPACE), band.height);
    CHECK_EQUAL(theme->metrics.screen_height, band.y + band.height);
    text_spy_reset();
    usb_screen_draw(&canvas, theme, FOCUS_BATTERY, status);
    for (int hint = 0; hint < scene.hint_count; hint++) {
        CHECK(saw_hint(scene.hints[hint]));
    }
    screen_snapshot_write(&canvas, "mini-usb", scene.hint_count + 10 * theme_is_portrait(theme));
    scene.nudge = true;
    Rect nudged = usb_screen_layout(theme, status).detail;
    CHECK(nudged.y == band.y && nudged.height == band.height);
    text_spy_reset();
    usb_screen_draw(&canvas, theme, FOCUS_BATTERY, status);
    CHECK(saw_hint(scene.hints[scene.hint_count - 1]));
}

static void the_mini_shows_all_storage_hints_at_once(void)
{
    UsbScene initial = storage_scene(USB_SCENE_CONNECTED);
    initial.written_kib = 0;
    UsbScene no_card = storage_scene(USB_SCENE_CONNECTED);
    no_card.drives[1] = (UsbSceneDrive){.state = USB_SCENE_DRIVE_ABSENT};
    no_card.usage[1] = (UsbSceneUsage){0};
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(APPEARANCE_GRAPHITE, orientation, size);
            check_all_hints_shown(&theme, initial);
            check_all_hints_shown(&theme, storage_scene(USB_SCENE_CONNECTED));
            check_all_hints_shown(&theme, storage_scene(USB_SCENE_WRITING));
            check_all_hints_shown(&theme, no_card);
        }
    }
}

enum {
    FOCUS_DETAIL = 1,
    FOCUS_ACTIVITY = 2,
    FOCUS_SAMPLE = 4,
    FOCUS_LIGHTS = 8
};

static void check_focus_redraw(const Theme *theme, UsbScene from, UsbScene to, int areas)
{
    Canvas canvas = canvas_for(theme);
    AppUsbStatus status = with_page_hint(theme, storage_status(STR_USB_EJECT_DRIVES), &to);
    usb_screen_draw(&canvas, theme, FOCUS_BATTERY, status);
    memcpy(before, pixels, sizeof pixels);
    UsbScene shown = to;
    to = from;
    with_page_hint(theme, status, &to);
    usb_screen_draw(&canvas, theme, FOCUS_BATTERY, status);
    to = shown;
    UsbScreenLayout layout = usb_screen_layout(theme, status);
    Rect list[] = {(areas & FOCUS_DETAIL) ? layout.detail : (Rect){0},
                   (areas & FOCUS_ACTIVITY) ? usb_screen_activity(theme, status) : (Rect){0},
                   (areas & FOCUS_SAMPLE) ? layout.art : (Rect){0},
                   (areas & FOCUS_SAMPLE) ? usb_screen_column(&layout) : (Rect){0},
                   (areas & FOCUS_LIGHTS) ? usb_screen_drive_lights(theme, status, 0) : (Rect){0},
                   (areas & FOCUS_LIGHTS) ? usb_screen_drive_lights(theme, status, 1) : (Rect){0}};
    for (size_t index = 0; index < sizeof list / sizeof list[0]; index++) {
        if (!rect_is_empty(list[index])) {
            Canvas clipped = canvas_clipped(&canvas, list[index]);
            usb_screen_draw(&clipped, theme, FOCUS_BATTERY, status);
        }
    }
    CHECK(!changed(theme));
}

static void check_focus_redraws(const Theme *theme)
{
    UsbScene idle = storage_scene(USB_SCENE_CONNECTED);
    UsbScene busy = storage_scene(USB_SCENE_WRITING);
    check_focus_redraw(theme, idle, busy, FOCUS_SAMPLE);
    check_focus_redraw(theme, busy, idle, FOCUS_SAMPLE);
    check_focus_redraw(theme, busy, storage_scene(USB_SCENE_READING), FOCUS_SAMPLE);
    UsbScene resting = resting_scene();
    UsbScene lit = resting;
    light_writing(&lit);
    check_focus_redraw(theme, resting, lit, FOCUS_ACTIVITY);
    UsbScene glowing = resting;
    glowing.usage[0].write_glow = 255;
    check_focus_redraw(theme, resting, glowing, FOCUS_LIGHTS);
    UsbScene nudged = idle;
    nudged.nudge = true;
    check_focus_redraw(theme, idle, nudged, FOCUS_DETAIL);
    check_focus_redraw(theme, nudged, idle, FOCUS_DETAIL);
}

static void mini_overview_area_redraws_match_a_full_frame(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(APPEARANCE_NEON_NOIR, orientation, size);
            check_focus_redraws(&theme);
        }
    }
}

static void check_mini_source(const Theme *theme, uint8_t state, UsbMeterDirection direction)
{
    UsbScene scene = storage_scene(state);
    AppUsbStatus status = with_page_hint(theme, storage_status(STR_USB_EJECT_DRIVES), &scene);
    Canvas canvas = canvas_for(theme);
    int width = theme->metrics.screen_width;
    usb_meter_start(&scene.meter, 0);
    usb_screen_draw(&canvas, theme, FOCUS_BATTERY, status);
    memcpy(before, pixels, sizeof pixels);
    uint32_t totals[USB_METER_DIRECTIONS] = {0};
    totals[direction] = 2000;
    usb_meter_sample(&scene.meter, totals, USB_METER_PERIOD_MS);
    usb_screen_draw(&canvas, theme, FOCUS_BATTERY, status);
    CHECK(changed(theme));
    int left = direction == USB_METER_WRITE ? 0 : width / 2;
    CHECK(changes_stay_inside(theme, (Rect){left, 0, width / 2, theme->metrics.screen_height}));
    // The direction label expires before the transfer meter goes idle.
    memcpy(before, pixels, sizeof pixels);
    scene.state = USB_SCENE_CONNECTED;
    text_spy_reset();
    usb_screen_draw(&canvas, theme, FOCUS_BATTERY, status);
    CHECK(saw(i18n_text(STR_SPEED)));
    Rect hero = usb_screen_activity(theme, status);
    Rect rate = usb_screen_rate_box(theme, status);
    hero.height = rate.y - hero.y;
    CHECK(!rect_is_empty(hero));
    CHECK(same_columns(width, hero));
}

static void the_mini_signal_starts_on_the_sending_device_side(void)
{
    Theme theme = theme_for(APPEARANCE_NEON_NOIR, ORIENTATION_LANDSCAPE, TEXT_SIZE_MEDIUM);
    check_mini_source(&theme, USB_SCENE_WRITING, USB_METER_WRITE);
    check_mini_source(&theme, USB_SCENE_READING, USB_METER_READ);
}

static Color focus_ground(const Theme *theme, Rect area, Color ink)
{
    int width = theme->metrics.screen_width;
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            if (pixels[y * width + x] == ink) {
                return pixels[y * width + area.x - 1];
            }
        }
    }
    return ink;
}

static void the_mini_hero_names_the_transfer_legibly_in_every_theme(void)
{
    for (int appearance = 0; appearance < THEMES; appearance++) {
        for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
            Theme theme = theme_for(appearance, orientation, TEXT_SIZE_MEDIUM);
            UsbScene scene = storage_scene(USB_SCENE_WRITING);
            scene.lit[USB_METER_WRITE] = false;
            AppUsbStatus status =
                with_page_hint(&theme, storage_status(STR_USB_EJECT_DRIVES), &scene);
            Canvas canvas = canvas_for(&theme);
            text_spy_reset();
            usb_screen_draw(&canvas, &theme, FOCUS_BATTERY, status);
            CHECK(saw(i18n_text(STR_USB_STATE_WRITING)));
            Rect hero = usb_screen_activity(&theme, status);
            Color ground = focus_ground(&theme, hero, theme.colors.accent);
            CHECK(contrast(theme.colors.accent, ground) >= 4.5);
            scene.state = USB_SCENE_CONNECTED;
            text_spy_reset();
            usb_screen_draw(&canvas, &theme, FOCUS_BATTERY, status);
            CHECK(saw(i18n_text(STR_USB_STATE_CONNECTED)));
            CHECK(saw(i18n_text(STR_USB_RATE_UNIT)));
        }
    }
}

static void check_focus_guidance(const Theme *theme, AppUsbStatus status, const UsbScene *scene)
{
    Rect hero = usb_screen_activity(theme, status);
    Rect first = usb_screen_drive_lights(theme, status, 0);
    UsbScreenLayout layout = usb_screen_layout(theme, status);
    Rect column = usb_screen_column(&layout);
    int lines = label_wrap_count(theme->fonts.small, status.detail, column.width);
    CHECK(first.y - hero.y - hero.height >= lines * font_line_height(theme->fonts.small));
    if (!theme_is_portrait(theme)) {
        FooterHints hints = {.items = scene->hints, .count = (uint8_t)(scene->hint_count - 1)};
        int room = theme->metrics.screen_width - 2 * theme->metrics.padding;
        CHECK_EQUAL(1, footer_hints_lines(theme, hints, room));
        hints.items += hints.count;
        hints.count = 1;
        CHECK_EQUAL(1, footer_hints_lines(theme, hints, room));
    }
}

static void check_focus_rate(const Theme *theme, UsbScene scene, StringId detail)
{
    AppUsbStatus status = with_page_hint(theme, storage_status(detail), &scene);
    Canvas canvas = canvas_for(theme);
    text_spy_reset();
    usb_screen_draw(&canvas, theme, FOCUS_BATTERY, status);
    CHECK(saw(i18n_text(scene.state == USB_SCENE_READING ? STR_USB_STATE_READING
                                                         : STR_USB_STATE_WRITING)));
    CHECK(saw(i18n_text(STR_USB_RATE_UNIT)));
    Rect box = usb_screen_rate_box(theme, status);
    Rect hero = usb_screen_activity(theme, status);
    const char *word =
        i18n_text(scene.state == USB_SCENE_READING ? STR_USB_STATE_READING : STR_USB_STATE_WRITING);
    CHECK(box.y > hero.y || hero.x + text_width(theme->fonts.title, word) < box.x - box.height / 2);
}

static void check_focus_words(const Theme *theme, UsbScene scene, StringId detail, bool official)
{
    scene.link.seconds = 0;
    AppUsbStatus status = with_page_hint(theme, storage_status(detail), &scene);
    Canvas canvas = canvas_for(theme);
    text_spy_reset();
    usb_screen_draw(&canvas, theme, FOCUS_BATTERY, status);
    CHECK(saw_hint(scene.hints[scene.hint_count - 1]));
    CHECK(saw_start(status.detail));
    CHECK(saw(i18n_text(STR_USB_STATE_CONNECTED)));
    if (official) {
        check_focus_guidance(theme, status, &scene);
        UsbScene busy = storage_scene(USB_SCENE_WRITING);
        busy.drives[1] = scene.drives[1];
        check_focus_rate(theme, busy, detail);
        busy = storage_scene(USB_SCENE_READING);
        busy.drives[1] = scene.drives[1];
        check_focus_rate(theme, busy, detail);
    }
    scene.link.seconds = 2 * USB_SCREEN_HINT_SECONDS;
    scene.nudge = true;
    text_spy_reset();
    usb_screen_draw(&canvas, theme, FOCUS_BATTERY, status);
    CHECK(saw_hint(scene.hints[scene.hint_count - 1]));
}

static void check_focus_language(const uint8_t *pack, uint32_t size, bool official)
{
    i18n_detach();
    CHECK(i18n_attach(pack, size));
    uint32_t segment = test_pack_segment_of(STR_USB_HOLD_BACK_HINT);
    I18nSegment row = test_pack_segment(pack, segment);
    CHECK(segment == 0 || i18n_attach_segment(segment, pack + row.offset, &row));
    UsbScene no_card = storage_scene(USB_SCENE_CONNECTED);
    no_card.drives[1] = (UsbSceneDrive){.state = USB_SCENE_DRIVE_ABSENT};
    no_card.usage[1] = (UsbSceneUsage){0};
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int text = 0; text < TEXT_SIZE_COUNT; text++) {
            Theme theme = theme_for(APPEARANCE_GRAPHITE, orientation, text);
            check_focus_words(&theme, storage_scene(USB_SCENE_CONNECTED), STR_USB_EJECT_DRIVES,
                              official);
            check_focus_words(&theme, no_card, STR_USB_EJECT_DRIVE, official);
        }
    }
    i18n_detach();
}

static void every_language_keeps_hold_back_and_the_guidance_on_the_mini_overview(void)
{
#ifdef ECHO_TEST_GLYPHS
    sim_glyphs_attach();
#endif
    static uint8_t pack[TEST_PACK_CAPACITY];
    char packs[] = ECHO_OFFICIAL_PACKS;
    for (char *entry = strtok(packs, "|"); entry != NULL; entry = strtok(NULL, "|")) {
        uint32_t size = test_pack_load(strchr(entry, '=') + 1, pack, sizeof pack);
        CHECK(size > 0);
        check_focus_language(pack, size, true);
    }
    uint32_t size = test_pack_build(pack, (TestPackLanguage){"he", "Hebrew", test_pack_bracketed});
    pack[TEST_PACK_FLAGS_FIELD] = I18N_RTL;
    test_pack_seal(pack, size);
    check_focus_language(pack, size, false);
}
#endif

static Rect overview_redraw_area(const UsbScreenLayout *layout)
{
    Rect column = usb_screen_column(layout);
#if BOARD_COMPACT_DISPLAY
    return column;
#else
    return (Rect){layout->art.x, layout->art.y, column.x + column.width - layout->art.x,
                  column.y + column.height - layout->art.y};
#endif
}

static void draw_overview_clip(const Theme *theme, UsbScene from, UsbScene to, Rect area)
{
    HalBattery battery = {.known = true, .percent = 64, .usb_power = true};
    Canvas canvas = canvas_for(theme);
    AppUsbStatus status = with_page_hint(theme, storage_status(STR_USB_EJECT_DRIVES), &to);
    usb_screen_draw(&canvas, theme, battery, status);
    memcpy(before, pixels, sizeof pixels);
    UsbScene target = to;
    to = from;
    with_page_hint(theme, status, &to);
    usb_screen_draw(&canvas, theme, battery, status);
    to = target;
    with_page_hint(theme, status, &to);
    Canvas clipped = canvas_clipped(&canvas, area);
    usb_screen_draw(&clipped, theme, battery, status);
}

static void check_overview_redraw(const Theme *theme, UsbScene from, UsbScene to)
{
    AppUsbStatus status = with_page_hint(theme, storage_status(STR_USB_EJECT_DRIVES), &to);
    UsbScreenLayout layout = usb_screen_layout(theme, status);
    draw_overview_clip(theme, from, to, overview_redraw_area(&layout));
    CHECK(!changed(theme));
}

static void check_overview_transitions(const Theme *theme)
{
    UsbScene fresh_idle = storage_scene(USB_SCENE_CONNECTED);
    fresh_idle.written_kib = 0;
    fresh_idle.usage[0].free_sectors = USB_SCENE_FREE_UNKNOWN;
    fresh_idle.usage[1].free_sectors = USB_SCENE_FREE_UNKNOWN;
    UsbScene settled_idle = storage_scene(USB_SCENE_CONNECTED);
    UsbScene busy = storage_scene(USB_SCENE_WRITING);
    UsbScene busy_fresh = busy;
    busy_fresh.written_kib = 0;
    check_overview_redraw(theme, fresh_idle, busy);
    check_overview_redraw(theme, fresh_idle, busy_fresh);
    check_overview_redraw(theme, fresh_idle, settled_idle);
    check_overview_redraw(theme, busy, settled_idle);
    UsbScene unknown_free = settled_idle;
    unknown_free.usage[1].free_sectors = USB_SCENE_FREE_UNKNOWN;
    check_overview_redraw(theme, unknown_free, settled_idle);
}

static void overview_redraw_clears_fresh_layout_transitions_in_every_layout(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(APPEARANCE_NEON_NOIR, orientation, size);
            check_overview_transitions(&theme);
        }
    }
}

#if USB_SCREEN_FOCUS
static void check_focus_content_clips_overview(const Theme *theme)
{
    UsbScene from = storage_scene(USB_SCENE_CONNECTED);
    from.written_kib = 0;
    from.usage[1].free_sectors = USB_SCENE_FREE_UNKNOWN;
    UsbScene busy = storage_scene(USB_SCENE_WRITING);
    UsbScene settled = storage_scene(USB_SCENE_CONNECTED);
    AppUsbStatus status = with_page_hint(theme, storage_status(STR_USB_EJECT_DRIVES), &busy);
    UsbScreenLayout layout = usb_screen_layout(theme, status);
    Rect content = usb_screen_content(theme, &layout);
    CHECK(layout.lines.y + layout.lines.height > content.y + content.height);
    draw_overview_clip(theme, from, busy, content);
    CHECK(changed(theme));
    draw_overview_clip(theme, from, settled, content);
    CHECK(changed(theme));
}

static void focus_content_area_stops_above_the_overview_drives(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        for (int size = 0; size < TEXT_SIZE_COUNT; size++) {
            Theme theme = theme_for(APPEARANCE_NEON_NOIR, orientation, size);
            check_focus_content_clips_overview(&theme);
        }
    }
}
#endif

static void hiding_hints_reclaims_the_usb_footer_space(void)
{
    for (int orientation = 0; orientation < ORIENTATION_COUNT; orientation++) {
        Theme theme = theme_for(APPEARANCE_GRAPHITE, orientation, TEXT_SIZE_MEDIUM);
        UsbScene scene = storage_scene(USB_SCENE_CONNECTED);
        AppUsbStatus status = with_page_hint(&theme, storage_status(STR_USB_EJECT_DRIVES), &scene);
        UsbScreenLayout shown = usb_screen_layout(&theme, status);
        theme.hide_hints = true;
        UsbScreenLayout hidden = usb_screen_layout(&theme, status);
        CHECK(hidden.detail.y > shown.detail.y);
        Canvas canvas = canvas_for(&theme);
        text_spy_reset();
        usb_screen_draw(&canvas, &theme, (HalBattery){.known = true, .percent = 80}, status);
        CHECK(!saw_start(i18n_text(STR_HINT_DISCONNECT)));
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_fresh_storage_session_shows_where_to_copy_music_fonts),
        TEST_CASE(rtl_dac_rows_and_menu_keep_bars_and_scrollbar_clear_of_text),
        TEST_CASE(rendering_service_preserves_the_complete_dac_frame),
        TEST_CASE(storage_screens_draw_every_battery_state),
        TEST_CASE(every_theme_keeps_the_storage_hints_legible),
        TEST_CASE(a_battery_change_redraws_inside_the_header),
        TEST_CASE(the_battery_level_never_squeezes_the_title),
        TEST_CASE(a_dac_band_draws_the_state_only_when_visible),
#if BOARD_COMPACT_DISPLAY
        TEST_CASE(a_compact_dac_prompt_redraws_both_lines),
#endif
        TEST_CASE(bar_changes_cover_only_the_segments_that_change),
        TEST_CASE(dac_facts_match_the_overview_in_each_layout),
        TEST_CASE(every_usb_state_fits_every_theme_size_and_orientation),
        TEST_CASE(the_landscape_battery_level_sits_on_the_title_baseline),
        TEST_CASE(usb_power_views_hide_the_rail_level),
#ifdef ECHO_TEST_GLYPHS
        TEST_CASE(storage_scenes_draw_only_held_glyphs_while_the_drive_is_shared),
        TEST_CASE(a_chinese_menu_draws_all_storage_pages_from_held_glyphs),
        TEST_CASE(the_translated_usb_titles_fit_the_portrait_header_with_the_mark),
#endif
        TEST_CASE(the_usb_header_leads_the_title_with_the_mark_in_all_six_layouts),
        TEST_CASE(the_landscape_storage_footer_fits_all_three_hints),
        TEST_CASE(hiding_hints_reclaims_the_usb_footer_space),
        TEST_CASE(connecting_uses_the_overlay_and_a_cleared_renderer_the_resident_fallback),
        TEST_CASE(partial_redraws_are_split_into_bounded_horizontal_bands),
        TEST_CASE(a_pack_closed_while_bands_draw_repaints_the_whole_screen_at_once),
        TEST_CASE(storage_motion_redraws_only_the_cassette_square),
        TEST_CASE(a_still_scene_does_not_follow_the_clock),
        TEST_CASE(rates_read_in_tenths_of_a_megabyte),
        TEST_CASE(the_overview_shows_the_rate_drives_and_their_free_space),
        TEST_CASE(an_idle_overview_shows_the_session_totals),
        TEST_CASE(storage_details_show_each_drive_and_the_link),
        TEST_CASE(landscape_details_group_drives_for_the_board),
        TEST_CASE(a_missing_card_drops_its_rows),
        TEST_CASE(a_page_past_the_last_shows_the_overview),
        TEST_CASE(portrait_traffic_keeps_totals_above_drive_rows_at_every_text_size),
#if BOARD_COMPACT_DISPLAY
        TEST_CASE(the_mini_storage_overview_keeps_its_rows_separate),
        TEST_CASE(mini_stats_show_whole_labels_and_keep_pages_stable),
        TEST_CASE(mini_stat_changes_match_a_full_redraw),
#endif
        TEST_CASE(drive_rows_keep_their_places_and_show_a_long_free_size_whole),
        TEST_CASE(portrait_line_two_puts_the_status_left_and_the_level_at_the_right_margin),
        TEST_CASE(the_rate_keeps_its_decimal_point_in_one_place),
        TEST_CASE(the_storage_text_names_the_button_that_works),
        TEST_CASE(the_hold_reminder_changes_only_the_hint_line),
        TEST_CASE(no_backdrop_grid_shows_around_the_terrain),
        TEST_CASE(the_header_marks_the_link_speed_with_an_icon),
        TEST_CASE(the_dac_screen_marks_its_speed_and_waiting_shows_none),
#if SHOWS_TOTALS
        TEST_CASE(the_totals_move_with_the_rate_from_the_same_counters),
#endif
        TEST_CASE(a_total_that_moved_never_reads_zero),
        TEST_CASE(a_copy_keeps_its_words_still_while_the_lights_and_rates_move),
        TEST_CASE(warnings_and_waits_have_no_details),
        TEST_CASE(a_new_sample_changes_only_the_graph),
        TEST_CASE(a_new_sample_needs_only_the_live_parts_redrawn),
        TEST_CASE(overview_redraw_clears_fresh_layout_transitions_in_every_layout),
#if BOARD_COMPACT_DISPLAY
        TEST_CASE(the_bars_take_the_colour_and_height_of_the_newest_speed),
#endif
        TEST_CASE(a_low_graph_frame_leaves_no_line_of_a_high_one),
        TEST_CASE(flat_rows_lie_on_the_floor_instead_of_drawing_ridge_lines),
        TEST_CASE(the_rate_keeps_its_colour_between_commands_and_dims_only_when_the_session_rests),
        TEST_CASE(lit_arrows_and_the_rate_change_only_the_activity_row),
        TEST_CASE(a_resting_row_dims_both_arrows_and_a_lit_one_takes_its_colour),
        TEST_CASE(a_drive_light_stays_lit_while_the_host_uses_the_drive_and_never_flashes),
        TEST_CASE(dac_overview_shows_format_output_and_host),
        TEST_CASE(dac_volume_bar_shows_empty_partial_and_full_in_each_layout),
#if !BOARD_INPUT_HAS_WHEEL
        TEST_CASE(dac_volume_menu_shows_the_scale_while_adjusting_in_each_layout),
#endif
        TEST_CASE(the_selected_dac_menu_row_is_readable_in_sleeve),
        TEST_CASE(dac_menu_rows_and_lists_fit_each_layout),
        TEST_CASE(the_dac_menu_fills_the_room_above_its_hints),
        TEST_CASE(dac_details_show_what_the_session_measured),
#if USB_SCREEN_FOCUS
        TEST_CASE(the_mini_shows_all_storage_hints_at_once),
        TEST_CASE(mini_overview_area_redraws_match_a_full_frame),
        TEST_CASE(the_mini_signal_starts_on_the_sending_device_side),
        TEST_CASE(focus_content_area_stops_above_the_overview_drives),
        TEST_CASE(the_mini_hero_names_the_transfer_legibly_in_every_theme),
        TEST_CASE(every_language_keeps_hold_back_and_the_guidance_on_the_mini_overview),
#endif
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
