from dataclasses import dataclass


@dataclass(frozen=True)
class BoardProfile:
    name: str
    system_mib: int
    display_width: int = 480
    display_height: int = 222
    visible_column: int = 0
    visible_row: int = 49
    panel_bus: str = "vop"
    slot_2_half_area: bool = False
    sd_nand: bool = False
    has_balanced: bool = True
    balanced_active_low: bool = False
    dac_chips: int = 2
    has_wheel: bool = False
    has_power_pair: bool = False
    capacity_mib: int | None = None
    user_gap_mib: int = 0

    def volume_mib(self, system_mib):
        if self.capacity_mib is None:
            return None
        return self.capacity_mib - 4 - system_mib - self.user_gap_mib


ECHO = BoardProfile("echo", 96, has_power_pair=True)
MINI_512 = BoardProfile(
    "mini-512",
    68,
    display_width=320,
    display_height=170,
    visible_row=35,
    panel_bus="gpio8",
    slot_2_half_area=True,
    sd_nand=True,
    balanced_active_low=True,
    capacity_mib=512,
)
MINI_8GB = BoardProfile(
    "mini-8gb",
    68,
    display_width=320,
    display_height=170,
    visible_row=35,
    panel_bus="gpio8",
    slot_2_half_area=True,
    balanced_active_low=True,
    capacity_mib=8192,
    user_gap_mib=1,
)
FOSI_NEO = BoardProfile(
    "fosi-neo",
    68,
    display_width=320,
    display_height=240,
    visible_row=0,
    panel_bus="vop",
    has_balanced=False,
    dac_chips=1,
    has_wheel=True,
    has_power_pair=True,
)
BOARDS = {board.name: board for board in (ECHO, MINI_512, MINI_8GB, FOSI_NEO)}
