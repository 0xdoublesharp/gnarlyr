#include "usb_dac_menu.h"

#include "core/i18n.h"
#include "core/seam.h"
#include "core/string_builder.h"
#include "hal/audio.h"
#include "hal/display.h"
#include "hal/power.h"
#include "plug_modes.h"
#include "ui/footer_hints.h"
#include "usb_screen_parts.h"

typedef struct OptionList {
    const uint16_t *labels;
    uint8_t count;
} OptionList;

_Static_assert((int)USB_DAC_LOOK_COUNT == (int)USB_AUDIO_LOOK_COUNT, "every look can be saved");

static const char CHECK_MARK[] = "\xE2\x9C\x93";
static const uint16_t LABELS[USB_DAC_ROW_COUNT] = {[USB_DAC_ROW_LOOK] = STR_USB_DAC_LOOK,
                                                   [USB_DAC_ROW_BRIGHTNESS] = STR_BRIGHTNESS,
                                                   [USB_DAC_ROW_SCREEN_TIMEOUT] =
                                                       STR_USB_DAC_SCREEN_OFF,
#if BOARD_POWER_HAS_DAC_CHARGE
                                                   [USB_DAC_ROW_CHARGING] = STR_CHARGING,
#endif
                                                   [USB_DAC_ROW_GAIN] = STR_GAIN,
                                                   [USB_DAC_ROW_OUTPUT] = STR_OUTPUT,
                                                   [USB_DAC_ROW_HEADPHONES] = STR_HEADPHONES,
#if !BOARD_INPUT_HAS_WHEEL
                                                   [USB_DAC_ROW_VOLUME] = STR_VOLUME,
#endif
                                                   [USB_DAC_ROW_COMPUTER] = STR_PLUG_COMPUTER,
                                                   [USB_DAC_ROW_CHARGE] = STR_PLUG_CHARGE_PLAY};
static const uint8_t ICONS[USB_DAC_ROW_COUNT] = {[USB_DAC_ROW_LOOK] = ICON_NOW_PLAYING,
                                                 [USB_DAC_ROW_BRIGHTNESS] = ICON_DISC,
                                                 [USB_DAC_ROW_SCREEN_TIMEOUT] = ICON_TIMEOUT,
#if BOARD_POWER_HAS_DAC_CHARGE
                                                 [USB_DAC_ROW_CHARGING] = ICON_BOLT,
#endif
                                                 [USB_DAC_ROW_GAIN] = ICON_GAIN,
                                                 [USB_DAC_ROW_OUTPUT] = ICON_JACK,
                                                 [USB_DAC_ROW_HEADPHONES] = ICON_AUDIO,
#if !BOARD_INPUT_HAS_WHEEL
                                                 [USB_DAC_ROW_VOLUME] = ICON_SPEAKER,
#endif
                                                 [USB_DAC_ROW_COMPUTER] = ICON_COMPUTER,
                                                 [USB_DAC_ROW_CHARGE] = ICON_BOLT};
static const uint16_t GAINS[GAIN_LEVEL_COUNT] = {STR_GAIN_LOW, STR_GAIN_HIGH, STR_GAIN_MEDIUM};
static const uint8_t NEXT_GAIN[GAIN_LEVEL_COUNT] = {GAIN_MEDIUM, GAIN_LOW, GAIN_HIGH};
static const uint16_t OUTPUTS[OUTPUT_JACK_COUNT] = {STR_OUTPUT_AUTO, STR_JACK_35, STR_JACK_44};
static const uint16_t LOOKS[USB_DAC_LOOK_COUNT] = {[USB_DAC_LOOK_LEVELS] = STR_USB_DAC_LEVELS,
                                                   [USB_DAC_LOOK_VU] = STR_NOW_PLAYING_VU,
                                                   [USB_DAC_LOOK_SPECTRUM] =
                                                       STR_NOW_PLAYING_SPECTRUM,
                                                   [USB_DAC_LOOK_SCOPE] = STR_NOW_PLAYING_SCOPE,
                                                   [USB_DAC_LOOK_QUIET] = STR_USB_DAC_QUIET};
static const uint16_t LIGHTS[USB_AUDIO_BRIGHTNESS_COUNT] = {
    STR_USB_DAC_LIKE_PLAYER, STR_USB_DAC_LIGHT_LOW, STR_USB_DAC_LIGHT_MEDIUM,
    STR_USB_DAC_LIGHT_HIGH};
static const uint8_t LIGHT_LEVELS[USB_AUDIO_BRIGHTNESS_COUNT] = {0, 3, 6,
                                                                 HAL_DISPLAY_BRIGHTNESS_MAX};
#if BOARD_POWER_HAS_DAC_CHARGE
#if BOARD_POWER_HAS_USB_SUPPLY_CONTROL
static const uint16_t CHARGES[USB_AUDIO_CHARGE_COUNT] = {
    STR_USB_DAC_LIKE_PLAYER, STR_USB_DAC_CHARGE_FULL, STR_USB_DAC_CHARGE_80,
    STR_USB_DAC_CHARGE_HOLD, STR_USB_DAC_CHARGE_OFF};
#else
static const uint16_t CHARGES[] = {STR_USB_DAC_CHARGE_FULL, STR_USB_DAC_CHARGE_OFF};
static const uint8_t CHARGE_CHOICES[] = {USB_AUDIO_CHARGE_FULL, USB_AUDIO_CHARGE_OFF};
#endif
#endif
#if BOARD_POWER_HAS_USB_SUPPLY_CONTROL
static const uint8_t CARES[USB_AUDIO_CHARGE_COUNT] = {PLUG_CARE_FULL, PLUG_CARE_FULL, PLUG_CARE_80,
                                                      PLUG_CARE_USB, HAL_POWER_CARE_OFF};
#endif

static OptionList options_of(int row)
{
    switch (row) {
    case USB_DAC_ROW_LOOK:
        return (OptionList){LOOKS, USB_DAC_LOOK_COUNT};
    case USB_DAC_ROW_BRIGHTNESS:
        return (OptionList){LIGHTS, USB_AUDIO_BRIGHTNESS_COUNT};
#if BOARD_POWER_HAS_DAC_CHARGE
    case USB_DAC_ROW_CHARGING:
        return (OptionList){CHARGES, (uint8_t)(sizeof CHARGES / sizeof CHARGES[0])};
#endif
    default:
        break;
    }
    return (OptionList){NULL, 0};
}

static uint8_t *field_of(UsbAudioChoices *choices, int row)
{
    return row == USB_DAC_ROW_LOOK         ? &choices->look
           : row == USB_DAC_ROW_BRIGHTNESS ? &choices->brightness
                                           : &choices->charging;
}

static int chosen_of(const UsbDacMenu *menu, int row)
{
    UsbAudioChoices choices = menu->settings.usb_audio;
#if BOARD_POWER_HAS_DAC_CHARGE && !BOARD_POWER_HAS_USB_SUPPLY_CONTROL
    if (row == USB_DAC_ROW_CHARGING) {
        return choices.charging == USB_AUDIO_CHARGE_OFF ? 1 : 0;
    }
#endif
    return *field_of(&choices, row);
}

const char *usb_dac_menu_title(const UsbDacMenu *menu)
{
    return i18n_text(menu->listing ? (StringId)LABELS[menu->rows.selected] : STR_SETTINGS);
}

UsbAudioChoices usb_dac_menu_shown(const UsbDacMenu *menu)
{
    UsbAudioChoices choices = menu->settings.usb_audio;
    if (menu->listing && menu->rows.selected <= USB_DAC_ROW_BRIGHTNESS) {
        *field_of(&choices, menu->rows.selected) = (uint8_t)menu->view.selected;
    }
    return choices;
}

uint8_t usb_dac_menu_light(UsbAudioChoices choices, uint8_t player_level)
{
    if (choices.brightness != USB_AUDIO_BRIGHTNESS_LIKE_PLAYER) {
        return LIGHT_LEVELS[choices.brightness];
    }
    return choices.look == USB_DAC_LOOK_QUIET ? (uint8_t)HAL_DISPLAY_BRIGHTNESS_MIN : player_level;
}

uint8_t usb_dac_menu_care(uint8_t charging, uint8_t player_care)
{
#if BOARD_POWER_HAS_USB_SUPPLY_CONTROL
    return charging == USB_AUDIO_CHARGE_LIKE_PLAYER ? player_care : CARES[charging];
#else
    (void)player_care;
    return charging == USB_AUDIO_CHARGE_OFF ? HAL_POWER_CARE_OFF : PLUG_CARE_FULL;
#endif
}

static int option_count(const void *context)
{
    const UsbDacMenu *menu = context;
    return options_of(menu->rows.selected).count;
}

static const char *option_label(const void *context, int index)
{
    const UsbDacMenu *menu = context;
    return i18n_text((StringId)options_of(menu->rows.selected).labels[index]);
}

static const char *option_detail(const void *context, int index)
{
    const UsbDacMenu *menu = context;
    return index == chosen_of(menu, menu->rows.selected) ? CHECK_MARK : NULL;
}

static int row_count(const void *context)
{
    (void)context;
    return USB_DAC_ROW_COUNT;
}

static const char *row_label(const void *context, int index)
{
    (void)context;
    return i18n_text((StringId)LABELS[index]);
}

static IconId row_icon(const void *context, int index)
{
    (void)context;
    return (IconId)ICONS[index];
}

static const char *chosen_text(const UsbDacMenu *menu, int row)
{
    OptionList options = options_of(row);
    if (options.count == 0) {
        return NULL;
    }
    StringId text = (StringId)options.labels[chosen_of(menu, row)];
    return i18n_text(text == STR_USB_DAC_LIKE_PLAYER ? STR_OUTPUT_AUTO : text);
}

static const char *row_detail(const void *context, int index)
{
    const UsbDacMenu *menu = context;
    switch (index) {
#if !BOARD_INPUT_HAS_WHEEL
    case USB_DAC_ROW_VOLUME:
        return menu->volume;
#endif
    case USB_DAC_ROW_GAIN:
        return i18n_text((StringId)GAINS[menu->settings.gain]);
    case USB_DAC_ROW_OUTPUT:
        return i18n_text((StringId)OUTPUTS[menu->settings.output]);
    case USB_DAC_ROW_HEADPHONES:
        return menu->profile;
    case USB_DAC_ROW_SCREEN_TIMEOUT:
        return i18n_text(menu->settings.use_screen_timeout ? STR_OUTPUT_AUTO : STR_NEVER);
#if BOARD_POWER_HAS_DAC_CHARGE
    case USB_DAC_ROW_CHARGING:
        if (menu->battery_low) {
            return i18n_text(STR_BATTERY_LOW);
        }
#if !BOARD_POWER_HAS_USB_SUPPLY_CONTROL
        return i18n_text(menu->settings.usb_audio.charging == USB_AUDIO_CHARGE_OFF ? STR_OFF
                                                                                   : STR_ON);
#endif
        break;
#endif
    default:
        break;
    }
    return chosen_text(menu, index);
}

void usb_dac_menu_volume_text(char *text, uint8_t volume)
{
    StringBuilder builder = string_builder_make(text, USB_DAC_MENU_TEXT_CAPACITY);
    string_builder_append_unsigned(&builder, volume);
    string_builder_append_char(&builder, '/');
    string_builder_append_unsigned(&builder, HAL_AUDIO_VOLUME_MAX);
}

static void write_volume(UsbDacMenu *menu)
{
    usb_dac_menu_volume_text(menu->volume, menu->settings.volume);
}

static void write_profile(UsbDacMenu *menu)
{
    StringBuilder builder = string_builder_make(menu->profile, sizeof menu->profile);
    uint8_t current = menu->settings.headphones;
    if (menu->profiles == NULL || current >= menu->profiles->count) {
        string_builder_append(&builder, i18n_text(STR_OFF));
        return;
    }
    const char *name = menu->profiles->slots[current].name;
    if (name[0] != '\0') {
        string_builder_append(&builder, name);
        return;
    }
    char number[USB_DAC_MENU_TEXT_CAPACITY];
    StringBuilder digits = string_builder_make(number, sizeof number);
    string_builder_append_unsigned(&digits, (uint32_t)current + 1);
    const char *arguments[] = {number};
    i18n_format(&builder, STR_HEADPHONE_SLOT, arguments, 1);
}

void usb_dac_menu_show_volume(UsbDacMenu *menu, uint8_t volume)
{
    menu->settings.volume = volume;
    write_volume(menu);
}

int usb_dac_menu_rows(const Theme *theme)
{
    int hint_lines = theme_is_portrait(theme) ? 2 : 1;
    int rows = (theme->metrics.screen_height - usb_screen_header_height(theme) -
                theme->metrics.padding / 2 -
                hint_lines * (font_line_height(theme->fonts.small) + FOOTER_LINE_SPACE)) /
               theme->metrics.row_height;
    return rows < USB_DAC_ROW_COUNT ? rows : USB_DAC_ROW_COUNT;
}

static void use_rows(UsbDacMenu *menu)
{
    menu->model = (ListModel){.context = menu,
                              .count = row_count,
                              .label = row_label,
                              .detail = row_detail,
                              .icon = row_icon};
}

CORE_SEAM void usb_dac_menu_open(UsbDacMenu *menu, UsbDacMenuConfig config, uint32_t now_ms)
{
    *menu = (UsbDacMenu){.settings = config.settings, .profiles = config.profiles};
    use_rows(menu);
    write_volume(menu);
    write_profile(menu);
    list_view_init(&menu->view, &menu->model, config.theme, now_ms);
    list_view_fit_rows(&menu->view, usb_dac_menu_rows(config.theme));
}

static UsbDacAction open_list(UsbDacMenu *menu, uint32_t now_ms)
{
    menu->rows = menu->view;
    menu->listing = true;
    menu->model = (ListModel){
        .context = menu, .count = option_count, .label = option_label, .detail = option_detail};
    list_view_init(&menu->view, &menu->model, menu->rows.theme, now_ms);
    list_view_fit_rows(&menu->view, menu->rows.visible_rows);
    list_view_move(&menu->view, chosen_of(menu, menu->rows.selected), false, now_ms);
    return USB_DAC_ACTION_LIST;
}

static UsbDacAction close_list(UsbDacMenu *menu)
{
    menu->listing = false;
    use_rows(menu);
    menu->view = menu->rows;
    return USB_DAC_ACTION_LIST;
}

static UsbDacAction list_key(UsbDacMenu *menu, Key key, uint32_t now_ms)
{
    switch (key) {
    case KEY_VOLUME_UP:
    case KEY_VOLUME_DOWN:
        list_view_move(&menu->view, key == KEY_VOLUME_UP ? 1 : -1, true, now_ms);
        return USB_DAC_ACTION_PREVIEW;
    case KEY_PLAY: {
        uint8_t value = (uint8_t)menu->view.selected;
#if BOARD_POWER_HAS_DAC_CHARGE && !BOARD_POWER_HAS_USB_SUPPLY_CONTROL
        if (menu->rows.selected == USB_DAC_ROW_CHARGING) {
            value = CHARGE_CHOICES[menu->view.selected];
        }
#endif
        *field_of(&menu->settings.usb_audio, menu->rows.selected) = value;
        return close_list(menu);
    }
    case KEY_BACK:
    case KEY_MENU:
        return close_list(menu);
    default:
        break;
    }
    return USB_DAC_ACTION_NONE;
}

static UsbDacAction next_profile(UsbDacMenu *menu)
{
    if (menu->settings.headphones_fixed) {
        return USB_DAC_ACTION_NONE;
    }
    uint8_t count = menu->profiles != NULL ? menu->profiles->count : 0;
    uint8_t current = menu->settings.headphones;
    uint8_t next = current >= count ? 0 : (uint8_t)(current + 1);
    menu->settings.headphones = next >= count ? (uint8_t)HEADPHONE_PROFILE_NONE : next;
    write_profile(menu);
    return menu->settings.headphones == current ? USB_DAC_ACTION_NONE : USB_DAC_ACTION_HEADPHONES;
}

uint8_t usb_dac_menu_level(const AppDacSettings *settings, int steps, int ceiling)
{
    int level = settings->volume + (settings->large_volume ? 2 * steps : steps);
    return (uint8_t)(level < 0 ? 0 : level > ceiling ? ceiling : level);
}

#if !BOARD_INPUT_HAS_WHEEL
static UsbDacAction step_volume(UsbDacMenu *menu, int step)
{
    uint8_t level = usb_dac_menu_level(&menu->settings, step, HAL_AUDIO_VOLUME_MAX);
    if (level == menu->settings.volume) {
        return USB_DAC_ACTION_NONE;
    }
    menu->settings.volume = level;
    write_volume(menu);
    return USB_DAC_ACTION_VOLUME;
}

static UsbDacAction adjust(UsbDacMenu *menu, Key key)
{
    if (key == KEY_VOLUME_UP || key == KEY_VOLUME_DOWN) {
        return step_volume(menu, key == KEY_VOLUME_UP ? 1 : -1);
    }
    if (key == KEY_PLAY || key == KEY_BACK || key == KEY_MENU) {
        menu->adjusting = false;
        return USB_DAC_ACTION_REDRAW;
    }
    return USB_DAC_ACTION_NONE;
}
#endif

static UsbDacAction choose(UsbDacMenu *menu, uint32_t now_ms)
{
    if (options_of(menu->view.selected).count != 0) {
        return open_list(menu, now_ms);
    }
    switch (menu->view.selected) {
#if !BOARD_INPUT_HAS_WHEEL
    case USB_DAC_ROW_VOLUME:
        menu->adjusting = true;
        return USB_DAC_ACTION_REDRAW;
#endif
    case USB_DAC_ROW_GAIN:
        menu->settings.gain = NEXT_GAIN[menu->settings.gain];
        return USB_DAC_ACTION_GAIN;
    case USB_DAC_ROW_OUTPUT:
        menu->settings.output = (uint8_t)((menu->settings.output + 1) % OUTPUT_CHOICE_COUNT);
        return USB_DAC_ACTION_OUTPUT;
    case USB_DAC_ROW_HEADPHONES:
        return next_profile(menu);
    case USB_DAC_ROW_SCREEN_TIMEOUT:
        menu->settings.use_screen_timeout = !menu->settings.use_screen_timeout;
        return USB_DAC_ACTION_SCREEN_TIMEOUT;
    case USB_DAC_ROW_COMPUTER:
        return USB_DAC_ACTION_COMPUTER;
    default:
        break;
    }
    return USB_DAC_ACTION_CHARGE;
}

UsbDacAction usb_dac_menu_key(UsbDacMenu *menu, Key key, uint32_t now_ms)
{
#if !BOARD_INPUT_HAS_WHEEL
    if (menu->adjusting) {
        return adjust(menu, key);
    }
#endif
    if (menu->listing) {
        return list_key(menu, key, now_ms);
    }
    switch (key) {
    case KEY_VOLUME_UP:
    case KEY_VOLUME_DOWN:
        list_view_move(&menu->view, key == KEY_VOLUME_UP ? 1 : -1, true, now_ms);
        return USB_DAC_ACTION_REDRAW;
    case KEY_PLAY:
        return choose(menu, now_ms);
    case KEY_BACK:
    case KEY_MENU:
        return USB_DAC_ACTION_CLOSE;
    default:
        break;
    }
    return USB_DAC_ACTION_NONE;
}
