#pragma once

#include "device/usb_audio_sink.h"
#include "screens/usb_dac_looks.h"

void usb_dac_stage_start(UsbScene *scene, const UsbAudioSink *sink, void (*swift)(void));
void usb_dac_stage_show(const AppUsbStatus *status, Rect area);
void usb_dac_stage_step(const AppUsbStatus *status, uint32_t now_ms);
void usb_dac_stage_show_facts(const AppUsbStatus *status);
