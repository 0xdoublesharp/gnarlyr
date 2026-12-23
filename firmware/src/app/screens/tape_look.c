#include "tape_look.h"

#include "cover_tint.h"

enum {
    CHROME_RATE_MAX = 48000,
    CHROME_BITS_MAX = 16
};

static const TapeLook LOOKS[TAPE_STOCK_COUNT] =
    {
        [TAPE_NORMAL] =
            {
                .stripes = {COLOR_RGB(212, 86, 52), COLOR_RGB(236, 150, 60),
                            COLOR_RGB(236, 194, 84), COLOR_RGB(68, 142, 132)},
                .paper_top = COLOR_RGB(236, 226, 204),
                .paper = COLOR_RGB(236, 226, 204),
                .ink = COLOR_RGB(52, 38, 36),
                .sub = COLOR_RGB(124, 90, 68),
                .rule = COLOR_RGB(180, 162, 140),
                .shell_top = COLOR_RGB(68, 62, 60),
                .shell = COLOR_RGB(44, 38, 36),
                .groove = COLOR_RGB(20, 18, 20),
                .lip = COLOR_RGB(100, 86, 76),
                .well = COLOR_RGB(28, 22, 20),
                .tick = COLOR_RGB(124, 122, 116),
                .shadow = COLOR_RGB(12, 10, 12),
                .rim = COLOR_RGB(164, 122, 100),
                .tape = COLOR_RGB(116, 70, 44),
                .tape_alt = COLOR_RGB(132, 82, 52),
                .outline = COLOR_RGB(12, 10, 12),
                .hub_edge = COLOR_RGB(188, 186, 180),
                .hub = COLOR_RGB(244, 242, 228),
                .hub_lip = COLOR_RGB(180, 178, 172),
                .dot = COLOR_RGB(236, 150, 60),
                .text = COLOR_RGB(244, 246, 244),
                .track = COLOR_RGB(20, 18, 20),
                .fill = COLOR_RGB(236, 150, 60),
            },
        [TAPE_CHROME] =
            {
                .stripes = {COLOR_RGB(44, 66, 124), COLOR_RGB(44, 102, 172),
                            COLOR_RGB(76, 162, 212), COLOR_RGB(188, 222, 236)},
                .paper_top = COLOR_RGB(44, 46, 52),
                .paper = COLOR_RGB(28, 30, 36),
                .ink = COLOR_RGB(236, 242, 244),
                .sub = COLOR_RGB(148, 162, 180),
                .rule = COLOR_RGB(84, 94, 108),
                .shell_top = COLOR_RGB(52, 54, 60),
                .shell = COLOR_RGB(20, 22, 28),
                .groove = COLOR_RGB(12, 10, 12),
                .lip = COLOR_RGB(76, 82, 100),
                .well = COLOR_RGB(12, 14, 20),
                .tick = COLOR_RGB(108, 110, 116),
                .shadow = COLOR_RGB(4, 2, 4),
                .rim = COLOR_RGB(116, 102, 100),
                .tape = COLOR_RGB(60, 46, 44),
                .tape_alt = COLOR_RGB(76, 58, 52),
                .outline = COLOR_RGB(12, 10, 12),
                .hub_edge = COLOR_RGB(180, 186, 188),
                .hub = COLOR_RGB(236, 242, 244),
                .hub_lip = COLOR_RGB(172, 178, 180),
                .dot = COLOR_RGB(44, 102, 172),
                .text = COLOR_RGB(244, 246, 244),
                .track = COLOR_RGB(12, 10, 12),
                .fill = COLOR_RGB(76, 162, 212),
            },
        [TAPE_METAL] =
            {
                .stripes = {COLOR_RGB(28, 30, 36), COLOR_RGB(28, 30, 36), COLOR_RGB(196, 154, 76),
                            COLOR_RGB(228, 194, 116)},
                .paper_top = COLOR_RGB(228, 234, 228),
                .paper = COLOR_RGB(228, 230, 228),
                .ink = COLOR_RGB(28, 30, 36),
                .sub = COLOR_RGB(92, 98, 108),
                .rule = COLOR_RGB(164, 170, 180),
                .shell_top = COLOR_RGB(180, 186, 196),
                .shell = COLOR_RGB(124, 130, 140),
                .groove = COLOR_RGB(60, 62, 68),
                .lip = COLOR_RGB(212, 218, 220),
                .well = COLOR_RGB(20, 22, 28),
                .tick = COLOR_RGB(108, 94, 68),
                .shadow = COLOR_RGB(12, 10, 12),
                .rim = COLOR_RGB(108, 102, 100),
                .tape = COLOR_RGB(52, 42, 44),
                .tape_alt = COLOR_RGB(68, 58, 60),
                .outline = COLOR_RGB(12, 14, 20),
                .hub_edge = COLOR_RGB(164, 138, 84),
                .hub = COLOR_RGB(212, 178, 108),
                .hub_lip = COLOR_RGB(164, 138, 84),
                .dot = COLOR_RGB(28, 30, 36),
                .text = COLOR_RGB(28, 30, 36),
                .track = COLOR_RGB(60, 62, 68),
                .fill = COLOR_RGB(148, 102, 28),
            },
};

typedef struct TapeTint {
    const TapeLook *stock;
    Color album[3];
    TapeLook look;
} TapeTint;

static TapeTint tint;

static bool lossy(HalAudioCodec codec)
{
    switch (codec) {
    case HAL_AUDIO_CODEC_FLAC:
    case HAL_AUDIO_CODEC_WAV:
    case HAL_AUDIO_CODEC_ALAC:
    case HAL_AUDIO_CODEC_AIFF:
    case HAL_AUDIO_CODEC_APE:
    case HAL_AUDIO_CODEC_WAVPACK:
    case HAL_AUDIO_CODEC_DSD:
        return false;
    default:
        return true;
    }
}

TapeStock tape_stock(HalAudioFormat format)
{
    if (lossy(format.codec)) {
        return TAPE_NORMAL;
    }
    bool high = format.codec == HAL_AUDIO_CODEC_DSD || format.sample_rate > CHROME_RATE_MAX ||
                format.bits_per_sample > CHROME_BITS_MAX;
    return high ? TAPE_METAL : TAPE_CHROME;
}

const TapeLook *tape_look(HalAudioFormat format)
{
    return &LOOKS[tape_stock(format)];
}

static bool tint_known(const TapeLook *stock, const ThemeColors *album)
{
    return tint.stock == stock && tint.album[0] == album->background &&
           tint.album[1] == album->text && tint.album[2] == album->accent;
}

static void tint_label(TapeLook *look, const ThemeColors *album)
{
    look->paper_top = look->paper = album->background;
    look->ink = album->text;
    look->sub = color_between(album->accent, album->text, 1, 2);
    look->rule = color_between(look->paper, look->sub, 9, 20);
    look->stripes[0] = album->text;
    for (int stripe = 1; stripe < TAPE_STRIPES; stripe++) {
        look->stripes[stripe] = color_between(look->fill, look->paper, stripe - 1, TAPE_STRIPES);
    }
}

static void tint_shell(TapeLook *look)
{
    const TapeLook *dark = &LOOKS[TAPE_CHROME];
    look->shell_top = dark->shell_top;
    look->shell = dark->shell;
    look->groove = dark->groove;
    look->lip = dark->lip;
    look->text = dark->text;
    look->track = dark->track;
}

const TapeLook *tape_look_tinted(const TapeLook *stock, const ThemeColors *album)
{
    if (!tint_known(stock, album)) {
        tint = (TapeTint){stock, {album->background, album->text, album->accent}, *stock};
        tint_shell(&tint.look);
        tint.look.dot = album->accent;
        tint.look.fill = color_readable(album->accent, color_luminance(tint.look.track));
        tint_label(&tint.look, album);
    }
    return &tint.look;
}
