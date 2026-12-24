#include "jack.h"
#include "board.h"
#include "core/seam.h"
#include "dac.h"
#include "device/jack_sense.h"
#include "gpio.h"
#include "hal/audio.h"
#include "registers.h"

#define GRF_PORT0_PULL (GRF_BASE + 0x14u)
#define GRF_PORT2_PULL (GRF_BASE + 0x54u)
#define PORT0_JACK_PULL 0x00200020u
#define PORT2_JACK_PULL 0x00010001u

#define SINGLE_ENDED_PIN ((GpioPin){0, 13})
#define BALANCED_PIN ((GpioPin){2, 8})

const GpioPin BOARD_JACK_SINGLE_ENDED = {0, 13};
const GpioPin BOARD_JACK_BALANCED = {2, 8};

static bool pins_ready;
static HalJackPins boot_state;
static JackSense sense;

static HalJackPin boot_pin(GpioPin pin)
{
    return (HalJackPin){.high = false,
                        .boot_function = (uint8_t)gpio_function(pin),
                        .boot_output = gpio_is_output(pin),
                        .pull = gpio_pull_enabled(pin)};
}

static HalJackPin prepare_pin(GpioPin pin)
{
    HalJackPin state = boot_pin(pin);
    gpio_configure(pin, -1);
    return state;
}

CORE_COLD static void prepare_pins(void)
{
    if (pins_ready) {
        return;
    }
    boot_state = (HalJackPins){.single_ended = prepare_pin(SINGLE_ENDED_PIN),
                               .balanced = BOARD_AUDIO_HAS_BALANCED ? prepare_pin(BALANCED_PIN)
                                                                    : (HalJackPin){0}};
    if (BOARD_JACK_HAS_PULLS) {
        register_write(GRF_PORT0_PULL, PORT0_JACK_PULL);
        if (BOARD_AUDIO_HAS_BALANCED) {
            register_write(GRF_PORT2_PULL, PORT2_JACK_PULL);
        }
    }
    pins_ready = true;
}

CORE_COLD HalJackPins board_jack_boot_pins(void)
{
    prepare_pins();
    return boot_state;
}

CORE_SEAM CORE_COLD bool board_jack_poll(void)
{
    prepare_pins();
    if (board_bluetooth_routed() || board_bluetooth_settling()) {
        return false;
    }
    bool balanced_high = BOARD_AUDIO_HAS_BALANCED && gpio_read(BALANCED_PIN);
    JackKind reading = board_jack_kind(gpio_read(SINGLE_ENDED_PIN), balanced_high);
    if (reading == JACK_NONE || (sense.started && reading != sense.stable)) {
        dac_path_guard(true);
    }
    return jack_sense_sample(&sense, reading);
}

bool board_jack_headset_ready(void)
{
    return BOARD_INPUT_HAS_HEADSET_REMOTE && sense.started && sense.stable == JACK_SINGLE_ENDED &&
           !board_bluetooth_routed() && !board_bluetooth_settling();
}

HalAudioJack hal_audio_jack(void)
{
    _Static_assert((int)JACK_NONE == (int)HAL_AUDIO_JACK_NONE &&
                       (int)JACK_SINGLE_ENDED == (int)HAL_AUDIO_JACK_SINGLE_ENDED &&
                       (int)JACK_BALANCED == (int)HAL_AUDIO_JACK_BALANCED,
                   "jack kinds match");
    if (!sense.started) {
        board_jack_poll();
    }
    return (HalAudioJack)sense.stable;
}

CORE_SEAM bool board_jack_settling(void)
{
    return jack_sense_settling(&sense);
}
