from dataclasses import dataclass

import make_image
from identity import IDENTITY

SECTORS_PER_MIB = 0x800
FIRMWARE_START = 0x2000
STORAGE_EMMC = "emmc"
STORAGE_EMMC_BYTES = "emmc-bytes"
STORAGE_SD_NAND = "sd-nand"
STORAGE_SILENT = "silent"


@dataclass(frozen=True)
class BoardProfile:
    """What the emulator assumes about one player. `docs/emulator-accuracy.md` gives the source of
    every value."""

    name: str
    system_mib: int
    display_width: int = 480
    display_height: int = 222
    visible_column: int = 0
    visible_row: int = 49
    panel_bus: str = "vop"
    storage: str = STORAGE_EMMC
    slot_2_sectors: int | None = None
    has_balanced: bool = True
    balanced_active_low: bool = False
    dac_chips: int = 2
    dac_supply_pin: tuple[int, int] | None = None
    has_wheel: bool = False
    has_power_pair: bool = False
    power_pair_pin_b: int = 0
    has_usb_supply_control: bool = False
    has_dac_charge: bool = False
    capacity_mib: int | None = None
    user_gap_mib: int = 0
    partition_sectors: int = 0
    cluster_sectors: int | None = None
    fat_sectors: int | None = None

    @property
    def sd_nand(self):
        return self.storage == STORAGE_SD_NAND

    def slot_2_offset(self, system_mib):
        """Sectors from slot 1 to slot 2: half of the system area unless the board has a fixed
        place for it."""
        if self.slot_2_sectors is not None:
            return self.slot_2_sectors
        return system_mib * SECTORS_PER_MIB // 2

    def user_area_start(self, system_mib):
        return FIRMWARE_START + (system_mib + self.user_gap_mib) * SECTORS_PER_MIB

    def volume_sectors(self, system_mib):
        """Sectors the user's file system can take, or None on a board without a fixed capacity."""
        if self.capacity_mib is None:
            return None
        return (self.capacity_mib * SECTORS_PER_MIB - self.user_area_start(system_mib) -
                self.partition_sectors)

    def volume_mib(self, system_mib):
        sectors = self.volume_sectors(system_mib)
        return None if sectors is None else sectors // SECTORS_PER_MIB


ECHO = BoardProfile("echo", 80, has_power_pair=True, has_usb_supply_control=True,
                    has_dac_charge=True)
MINI_512 = BoardProfile(
    "mini-512",
    68,
    display_width=320,
    display_height=170,
    visible_row=35,
    panel_bus="gpio8",
    storage=STORAGE_SD_NAND,
    balanced_active_low=True,
    has_power_pair=True,
    power_pair_pin_b=1,
    has_dac_charge=True,
    capacity_mib=512,
)
MINI_8GB = BoardProfile(
    "mini-8gb",
    68,
    display_width=320,
    display_height=170,
    visible_row=35,
    panel_bus="gpio8",
    balanced_active_low=True,
    capacity_mib=8192,
    user_gap_mib=1,
)
FOSI_NEO = BoardProfile(
    "fosi-neo",
    96,
    display_width=320,
    display_height=240,
    visible_row=0,
    panel_bus="vop",
    storage=STORAGE_SD_NAND,
    slot_2_sectors=26624,
    has_balanced=False,
    dac_chips=1,
    dac_supply_pin=(2, 2),
    has_wheel=True,
    has_power_pair=True,
    has_usb_supply_control=True,
    has_dac_charge=True,
    capacity_mib=240,
    partition_sectors=64,
    cluster_sectors=1,
    fat_sectors=2208,
)
BOARDS = {board.name: board for board in (ECHO, MINI_512, MINI_8GB, FOSI_NEO)}
IMAGE_BOARDS = {IDENTITY.id: ECHO, IDENTITY.mini["id"]: MINI_512, IDENTITY.mini_8gb["id"]: MINI_8GB,
                IDENTITY.fosi_neo["id"]: FOSI_NEO}


def board_of_image(image):
    """The player an update image is built for, from the brand in its header."""
    begin = make_image.BRAND_OFFSET
    brand = bytes(image[begin:begin + make_image.TEXT_FIELD_SIZE]).rstrip(b"\0")
    return IMAGE_BOARDS[brand.decode("ascii")]
