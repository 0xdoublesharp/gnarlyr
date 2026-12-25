#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/key_tracker.h"
#include "gfx/canvas.h"

typedef struct Screen Screen;

typedef enum ScreenActionType {
    SCREEN_ACTION_NONE,
    SCREEN_ACTION_PUSH,
    SCREEN_ACTION_POP,
    SCREEN_ACTION_POP_TO_ROOT,
    SCREEN_ACTION_REPLACE
} ScreenActionType;

typedef enum ScreenKeys {
    SCREEN_KEYS_SHARED,
    SCREEN_KEYS_ALL,
    SCREEN_KEYS_TEST
} ScreenKeys;

typedef struct ScreenAction {
    ScreenActionType type;
    Screen *target;
} ScreenAction;

struct Screen {
    const char *title;
    void *context;
    bool full_screen;
    bool paints_every_pixel;
    bool hold_volume_keys;
    uint8_t keys;
    bool stays_on_wake;
    bool fast_list;
    bool untitled_header : 1;
    bool hides_charging : 1;
    bool brand_header : 1;
    bool status_in_body : 1;
#if BOARD_INPUT_HAS_WHEEL
    bool wheel_back : 1;
    bool center_back : 1;
    bool hold_back : 1;
    bool wheel_pages : 1;
    bool typing : 1;
    bool short_back : 1;
#endif
    const char *header_status;
    uint16_t header_title_width;
    bool rests;
    bool redraw;
    void (*enter)(void *context, uint32_t now_ms);
    ScreenAction (*handle_key)(void *context, KeyEvent event, uint32_t now_ms);
    void (*update)(void *context, uint32_t now_ms);
    void (*draw)(void *context, Canvas *canvas);
};

ScreenAction screen_action_none(void);
ScreenAction screen_action_push(Screen *target);
ScreenAction screen_action_pop(void);
ScreenAction screen_action_pop_to_root(void);
ScreenAction screen_action_replace(Screen *target);
