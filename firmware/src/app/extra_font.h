#pragma once

#include "hal/storage.h"
#include "ui/footer_hints.h"
#include "ui/theme.h"

struct HeadphoneProfiles;

#define MUSIC_FONT_URL ((FIRMWARE_DATA_DIRECTORY ".com/fonts") + 1)

bool extra_font_on_card(void);
void extra_font_open(HalFile *file);
void extra_font_close(HalFile *file);
void extra_font_hold_for_usb(const Theme *theme);
void extra_font_hold_for_dac(const Theme *theme, const struct HeadphoneProfiles *profiles,
                             const FooterHint *hints, uint32_t hint_count);
