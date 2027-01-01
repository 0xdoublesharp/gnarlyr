set(ECHO_BOARDS echo mini-512 mini-8gb fosi-neo)
set(ECHO_BOARD "echo" CACHE STRING "Player board")
set_property(CACHE ECHO_BOARD PROPERTY STRINGS ${ECHO_BOARDS})
if(NOT ECHO_BOARD IN_LIST ECHO_BOARDS)
    message(FATAL_ERROR "ECHO_BOARD must be one of ${ECHO_BOARDS}")
endif()

set(BOARD_PROFILE_FILE ${CMAKE_CURRENT_SOURCE_DIR}/boards/${ECHO_BOARD}/board.cmake)
if(NOT EXISTS ${BOARD_PROFILE_FILE})
    message(FATAL_ERROR "Missing board profile: ${BOARD_PROFILE_FILE}")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${BOARD_PROFILE_FILE})
include(${BOARD_PROFILE_FILE})

set(BOARD_CAPABILITY_DEFAULTS
    BOARD_DISPLAY_WIDTH=480
    BOARD_DISPLAY_HEIGHT=222
    BOARD_DISPLAY_LAYOUT=1
    BOARD_COMPACT_DISPLAY=0
    BOARD_DISPLAY_PORTRAIT=0
    BOARD_DITHERED_GRADIENTS=0
    BOARD_OPEN_REEL=0
    BOARD_PANEL_CONTROLLER=1
    BOARD_PANEL_HAS_RD_PIN=0
    BOARD_BACKLIGHT_HZ=25000
    BOARD_INPUT_HAS_HEADSET_REMOTE=0
    BOARD_INPUT_HAS_WHEEL=0
    BOARD_HAS_BLUETOOTH=0
    BOARD_DAC_FAMILY=1
    BOARD_DAC_CHIPS=2
    BOARD_AUDIO_HAS_HW_EQ=0
    BOARD_AUDIO_HAS_WIDEBAND_192K=0
    BOARD_AUDIO_HAS_DOP=0
    BOARD_AUDIO_HAS_BALANCED=1
    BOARD_JACK_HAS_PULLS=0
    BOARD_JACK_BALANCED_ACTIVE_LOW=0
    BOARD_AUDIO_GAIN_LOW_REG=0x20
    BOARD_AUDIO_GAIN_MEDIUM_REG=0x30
    BOARD_AUDIO_MEDIUM_ABOVE_LOW_DB=2
    BOARD_AUDIO_HIGH_ABOVE_LOW_DB=3
    BOARD_AUDIO_BT_HIGH_TOP=10
    BOARD_DAC_MUTE_PIN=1
    BOARD_DAC_HAS_ENABLE_A=1
    BOARD_DAC_HAS_RESET_PIN=0
    BOARD_POWER_HAS_USB_SUPPLY_CONTROL=0
    BOARD_POWER_HAS_DAC_CHARGE=0
    BOARD_POWER_HAS_POWER_PAIR=0
    BOARD_POWER_PAIR_PIN_B=0
    BOARD_POWER_SD_NAND_SHUTDOWN=0
    BOARD_BATTERY_TOP_MV=4200
    BOARD_BATTERY_DONE_MV=4200
    BOARD_BATTERY_SLOW_OFFSET_MV=20
    BOARD_BATTERY_IDLE_FULL_MS=120000
    BOARD_STORAGE_SD_NAND=0
    BOARD_STORAGE_DETECT=0
    BOARD_EMMC_SLOT_2_HALF_AREA=0
    BOARD_UPDATER_PROFILE=1
)

foreach(pair IN LISTS BOARD_CAPABILITY_DEFAULTS)
    string(REGEX MATCH "^[^=]+" cap_name "${pair}")
    string(REGEX REPLACE "^[^=]+=" "" cap_default "${pair}")
    if(NOT DEFINED ${cap_name})
        set(${cap_name} "${cap_default}")
    endif()
endforeach()

if(NOT DEFINED BOARD_PANEL_DRIVER)
    set(BOARD_PANEL_DRIVER vop)
endif()

set(FIRMWARE_DEFINITIONS "")
foreach(field name short_name player_name usb_name usb_dac_name manufacturer website id version data_directory update_file
        playlist_start_directive volume_label stock_volume_label)
    string(TOUPPER ${field} variable)
    if(NOT BOARD_IDENTITY_KEY STREQUAL "" AND field MATCHES "^(player_name|usb_name|usb_dac_name|update_file|volume_label|stock_volume_label)$")
        string(JSON FIRMWARE_${variable} GET "${FIRMWARE_IDENTITY}" ${BOARD_IDENTITY_KEY} ${field})
    else()
        string(JSON FIRMWARE_${variable} GET "${FIRMWARE_IDENTITY}" ${field})
    endif()
    list(APPEND FIRMWARE_DEFINITIONS FIRMWARE_${variable}="${FIRMWARE_${variable}}")
endforeach()

foreach(label IN ITEMS FIRMWARE_VOLUME_LABEL FIRMWARE_STOCK_VOLUME_LABEL)
    string(LENGTH "${${label}}" length)
    if(length GREATER 11 OR NOT "${${label}}" MATCHES "^[A-Za-z0-9][A-Za-z0-9 ]*$")
        message(FATAL_ERROR "identity.json: ${label} must be an ASCII FAT label of 1–11 characters")
    endif()
endforeach()

string(JSON FIRMWARE_MINI_IMAGE_ID GET "${FIRMWARE_IDENTITY}" mini id)
if(NOT BOARD_IDENTITY_KEY STREQUAL "")
    string(JSON FIRMWARE_IMAGE_ID GET "${FIRMWARE_IDENTITY}" ${BOARD_IDENTITY_KEY} id)
    string(JSON _stock_install ERROR_VARIABLE _stock_install_err
        GET "${FIRMWARE_IDENTITY}" ${BOARD_IDENTITY_KEY} stock_install_file)
    if(NOT _stock_install_err)
        set(FIRMWARE_STOCK_INSTALL_FILE "${_stock_install}")
    endif()
else()
    set(FIRMWARE_IMAGE_ID "${FIRMWARE_ID}")
endif()

list(APPEND FIRMWARE_DEFINITIONS FIRMWARE_IMAGE_ID="${FIRMWARE_IMAGE_ID}")
foreach(pair IN LISTS BOARD_CAPABILITY_DEFAULTS)
    string(REGEX MATCH "^[^=]+" cap_name "${pair}")
    list(APPEND FIRMWARE_DEFINITIONS ${cap_name}=${${cap_name}})
endforeach()
