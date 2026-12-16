#include "settings_format.h"

uint16_t settings_speed_percent(int option)
{
    static const uint16_t PERCENT[SETTINGS_SPEED_COUNT] = {50,  75,  100, 125, 150,
                                                           175, 200, 250, 300};
    return option >= 0 && option < SETTINGS_SPEED_COUNT ? PERCENT[option]
                                                        : PERCENT[SETTINGS_SPEED_NORMAL];
}

void settings_set_now_playing_style(Settings *settings, NowPlayingStyle style)
{
    unsigned value = (unsigned)style < NOW_PLAYING_STYLE_COUNT ? (unsigned)style : 0;
    settings->status_items =
        (uint8_t)((settings->status_items & (uint8_t)~CASSETTE_BIT) | ((value & 1) << 5));
    settings->style_flags = (uint8_t)((((value >> 1) & 1) << 7) | (((value >> 2) & 1) << 6));
}
