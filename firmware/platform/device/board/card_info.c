#include "hal/storage.h"

#include "board.h"
#include "device/fat.h"
#include "sd.h"

HalCardInfo hal_card_info(void)
{
    BlockDevice device;
    bool present = sd_present();
    bool ready = present && sd_start(&device);
    return (HalCardInfo){.present = present,
                         .sectors = ready ? sd_sector_count() : 0,
                         .generation = sd_generation(),
                         .usb_busy = hal_storage_usb_busy(),
                         .mounted = hal_file_volume() == HAL_VOLUME_CARD,
                         .ejected = sd_ejected()};
}

bool hal_card_needs_format(void)
{
    BlockDevice device;
    return sd_present() && sd_start(&device) && !fat_mountable(device);
}
