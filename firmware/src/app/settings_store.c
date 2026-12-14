#include "settings_store.h"

#include "core/seam.h"
#include "equalizer_presets.h"
#include "hal/audio.h"
#include "hal/display.h"
#include "hal/input.h"
#include "hal/power.h"
#include "hal/storage.h"
#include "hal/system.h"

const StringId EQUALIZER_PRESET_NAMES[EQUALIZER_PRESET_COUNT] = {
    STR_OFF,     STR_EQ_RETRO,  STR_EQ_BASS,   STR_EQ_HEAVY,  STR_EQ_POP,
    STR_EQ_JAZZ, STR_EQ_UNIQUE, STR_EQ_CUSTOM, STR_PEQ_CUSTOM};

const char SETTINGS_STORE_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/settings.bin";
const char SETTINGS_BUTTONS_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/buttons.bin";
const char PARAMETRIC_STORE_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/parametric.bin";
const char EQUALIZER_SLOTS_PATH[] = "/" FIRMWARE_DATA_DIRECTORY "/eq_slots.bin";

_Static_assert((int)GAIN_LOW == (int)HAL_AUDIO_GAIN_LOW &&
                   (int)GAIN_HIGH == (int)HAL_AUDIO_GAIN_HIGH &&
                   (int)GAIN_MEDIUM == (int)HAL_AUDIO_GAIN_MEDIUM,
               "saved and HAL gain levels match");
_Static_assert((int)OUTPUT_AUTO == (int)HAL_AUDIO_OUTPUT_AUTO &&
                   (int)OUTPUT_SINGLE_ENDED == (int)HAL_AUDIO_OUTPUT_SINGLE_ENDED &&
                   (int)OUTPUT_BALANCED == (int)HAL_AUDIO_OUTPUT_BALANCED,
               "saved and HAL outputs match");
_Static_assert((int)USB_MODE_STORAGE == (int)HAL_USB_MODE_STORAGE &&
                   (int)USB_MODE_DAC == (int)HAL_USB_MODE_DAC,
               "saved and HAL USB modes match");
_Static_assert((int)USB_CONNECT_ASK == (int)HAL_USB_ANSWER_ASK &&
                   (int)USB_CONNECT_STORAGE == (int)HAL_USB_ANSWER_STORAGE &&
                   (int)USB_CONNECT_CHARGE == (int)HAL_USB_ANSWER_CHARGE &&
                   (int)USB_CONNECT_DAC == (int)HAL_USB_ANSWER_DAC,
               "saved and HAL USB answers match");

static void remember(SettingsStore *store, const uint8_t *bytes)
{
    for (int index = 0; index < SETTINGS_FILE_SIZE; index++) {
        store->saved[index] = bytes[index];
    }
    store->has_saved = true;
}

void settings_store_load(SettingsStore *store)
{
    store->battery = (BatteryEstimate){0};
    settings_store_reload(store);
}

CORE_COLD void settings_store_reload(SettingsStore *store)
{
    settings_store_read(store);
    store->parametric = (ParametricStore){0};
    store->equalizer_slot = -1;
    if (store->settings.equalizer == EQUALIZER_CUSTOM ||
        store->settings.equalizer == EQUALIZER_PARAMETRIC) {
        parametric_store_load(&store->parametric, &store->settings.parametric);
        store->equalizer_slot = (int8_t)parametric_store_matching(&store->settings);
    }
}

CORE_COLD static bool write_values(SettingsStore *store, const Settings *settings)
{
    uint8_t bytes[SETTINGS_FILE_SIZE];
    bool kept = store->unread ||
                (!store->has_saved && hal_internal_file_read(SETTINGS_STORE_PATH, bytes, 5) &&
                 settings_file_newer(bytes, 5));
    bytes[0] = 0;
    settings_encode_preserving(settings, store->has_saved ? store->saved : NULL, bytes);
    if (bytes[0] == 0 || kept ||
        ((!store->has_saved || __builtin_memcmp(bytes, store->saved, sizeof bytes) != 0) &&
         !hal_internal_file_write(SETTINGS_STORE_PATH, bytes, sizeof bytes))) {
        store->values_failed = true;
        return false;
    }
    store->values_failed = false;
    remember(store, bytes);
    return true;
}

bool settings_store_save(SettingsStore *store)
{
    return write_values(store, &store->settings);
}

bool settings_store_publish(SettingsStore *store, const Settings *next)
{
    if (!write_values(store, next)) {
        return false;
    }
    store->settings = *next;
    return true;
}

CORE_COLD bool settings_store_set_clock_offset(SettingsStore *store, int16_t offset)
{
    if (offset < -720 || offset > 840) {
        return false;
    }
    int16_t previous = store->settings.clock_offset_minutes;
    store->settings.clock_offset_minutes = offset;
    if (!write_values(store, &store->settings)) {
        store->settings.clock_offset_minutes = previous;
        return false;
    }
    return true;
}

void settings_capture(Settings *settings, const Player *player)
{
    settings->volume = player->wired_steps / 2;
    settings->bluetooth_volume = player->bluetooth_volume;
    settings->shuffle = player->shuffle;
    settings->repeat = player->repeat;
}

void settings_store_apply_equalizer(const Settings *settings)
{
    SettingsEqualizerCurve curve = settings_equalizer_curve(settings);
    HalAudioEqualizer equalizer = {.band_count = curve.band_count,
                                   .pre_gain = curve.pre_gain,
                                   .is_parametric = curve.is_parametric,
                                   .parametric = curve.parametric};
    for (int band = 0; band < curve.band_count; band++) {
        equalizer.band_hz[band] = curve.band_hz[band];
        equalizer.gain_half_db[band] = curve.gain_half_db[band];
    }
    hal_audio_set_equalizer(&equalizer);
}

void settings_store_apply_hardware(const Settings *settings)
{
    hal_input_set_headset_hold_volume(settings->headset_hold_volume);
    hal_power_set_battery_care(settings->battery_care);
    hal_display_set_brightness(settings->brightness);
    hal_audio_set_gain((HalAudioGain)settings->gain);
    hal_audio_set_filter((HalAudioFilter)settings->dac_filter);
    hal_audio_set_output((HalAudioOutput)settings->output);
    hal_system_set_usb_mode((HalUsbMode)settings->usb_mode);
    hal_system_set_usb_answer((HalUsbAnswer)settings->usb_connect);
    hal_system_set_dac_volume(settings->dac_volume);
    settings_store_apply_equalizer(settings);
}
