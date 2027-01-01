# Emulator accuracy

The [player emulator](../tools/player_emulator/) runs the real ARM image against models of each player's hardware. A test there proves only what those models get right. This page lists what they assume, where each value came from, and what they leave out. A pass in the emulator is never proof that a player works.

Profile values live in [`profiles.py`](../tools/player_emulator/profiles.py). When evidence changes one, change this page in the same commit.

| Mark | Meaning |
|---|---|
| **Measured** | Read from, or seen working on, a real player |
| **Inferred** | Worked out from a measured value, but not read directly |
| **Stock** | Read from the disassembly of the maker's firmware. Addresses are in the named image |
| **Assumed** | None of these. This includes values taken from other projects and from product pages |

Stock addresses refer to `ECHOV200.IMG` for ECHO and `DP3_V162.IMG` for the DAP Neo. Three measurements are named by short titles below. Their raw files stay outside the repository.

- **Neo dump:** a read-only MaskROM copy of a stock 1.6.2 player's flash, made on 2026-12-21, with its `rkdeveloptool` `rid` and `rfi` output.
- **MINI 512 report:** a debug report from a player on 1.0.0, build `5ae42e8`, dated 2026-12-19.
- **ECHO report:** a debug report from a real ECHO.

## Storage

| Value | Emulated | Evidence |
|---|---|---|
| **ECHO** card type | eMMC, sector addresses | **Measured**: the ECHO report logs a normal eMMC start in 33 ms on this path |
| ECHO system area, slot 2 | 80 MiB, slot 2 at +81,920 sectors (half) | Slot 2 **Measured**: written and read back at MaskROM sector 81,920 ([recovery](device-recovery.md)). The area is **Inferred** from slot 2 sitting at half, as in `test_emmc_layout.c` |
| ECHO capacity | As large as the test's volume | **Assumed**. Real players have 4 or 8 GB, so tests cannot cover the end of the card |
| **MINI 512** card type | SD-NAND, byte addresses | **Measured**: the MINI 512 report logs a normal start in 58 ms, and that build has no other storage path |
| MINI 512 capacity | 512 MiB | **Assumed** from the product name. The exact sector count is unknown |
| MINI 512 system area, slot 2 | 68 MiB, slot 2 at half | **Assumed** from EchoPod |
| **MINI 8 GB** card type | eMMC, sector addresses | **Assumed** from EchoPod 0.15.0 |
| MINI 8 GB capacity | 8,192 MiB | **Assumed** from the product name |
| MINI 8 GB system area, gap, slot 2 | 68 MiB (60 MiB also tested), 1 MiB gap, slot 2 at half | **Assumed** from EchoPod 0.15.0 |
| **DAP Neo** card type | SD-NAND, byte addresses | **Inferred**. A Neo loads no text when its card is driven only as sector-addressed eMMC, and does when SD is tried first. That path also accepts byte-addressed eMMC, so it doesn’t prove SD-NAND. MaskROM names the chip `EMMC`, but stock probes SD before eMMC (`0x305e892`) |
| Neo capacity | 491,520 sectors (240 MiB) | **Measured**: Neo dump (`rfi`) |
| Neo slot 2 | +26,624 sectors | **Measured**: Neo dump |
| Neo partition table | Sector +196,608 with one type `0x0B` entry: start 64, 286,656 sectors, not active | **Measured**: Neo dump |
| Neo file system | FAT32 at +196,672, 512-byte clusters, two FATs of 2,208 sectors, label `DAP Sys` in the root folder only | **Measured** on the original drive. This remains the default emulator profile. |
| Neo system area | 96 MiB | **Inferred** from the partition table's place. MaskROM cannot read the ID block that holds the value |
| Neo stock update | 30 MiB system area, 166 MiB gap, 40 MiB drive with its MBR at +401,408 and FAT32 at +401,472 | The Fosi 1.6.2 replay models the stock USB mapping. It also places the older 140 MiB partition table on disk to check drive selection and write bounds. |
| ID block | Magic, `NANO` tag and area size, five copies | **Stock**: Neo `0x305ea9a` to `0x305eb12`. The rest of the block is blank |
| Card timing | 250 µs per read command, 900 µs per write, 25 and 70 µs per further block | **Assumed**, the same for every card |
| Memory controllers | Two, both with configuration `0x04E534C1` and a 32-word FIFO | **Measured** on a real Neo for both. The other players use the same model |
| microSD restart after a power cycle | A card that has been off for 5 ms starts at once | Not matched. A real Neo takes 59 ms (**Measured**), so restart times in the emulator are too short |

`+n` counts from slot 1, which is MaskROM sector 0 and card sector 8,192.

### How the cards behave

All of this follows the eMMC and SD standards. It was not observed on the players' chips, so it is **Assumed**.

- An eMMC answers commands only in the standard order. It stays silent on SD commands (CMD5, CMD55, ACMD41, and CMD8 before it is selected) and on commands it does not have.
- After CMD0 the first CMD1 finds it still powering up. A sector-addressed eMMC drops out if the host does not offer sector addresses.
- CMD9 returns a CSD. A byte-addressed eMMC gives its size only there, and its EXT_CSD sector count is zero.
- An SD-NAND is silent on CMD1, and on ACMD41 without CMD55.
- A transfer that is misaligned or past the end fails with a data timeout and is kept in `card.rejected`.
- `SilentCard` answers nothing. It stands for a dead card, or for one driven with the wrong protocol.

The memory controller is too forgiving after an abandoned write. A USB bus reset during a card write made a real Neo stop answering, and the card stayed dead until the next USB session (**Measured**). The likely cause is a controller that ignores commands until its reset bit is written (**Inferred** from the symptom, not read from its registers). The emulated controller clears its FIFO on every CMD12 and always recovers. The `test_a_usb_reset_while_the_card_...` scenarios in `test_30_usb_throughput.py` add the stuck state themselves. Other tests do not have it.

Not modelled: CMD12 outside a transfer, a bus width that differs between the card and the host, CRC errors unless a test adds them, wear, and real busy times. The microSD model still answers most unknown commands.

## Controls

| Value | Emulated | Evidence |
|---|---|---|
| Power key, all players | GPIO2.5, high when pressed | ECHO and Neo **Stock** (Neo `0x3061654`), and Power works on real ECHO and Neo players. MINI 8 GB **Assumed** |
| ECHO key readings, ADC channel 1 | Play 250, Menu 350, Back 500, Vol+ 120, idle 1,023 | **Stock** bands (`0x03061bee`), see [hardware.md](hardware.md). Each value is one point inside its band |
| MINI key readings | Same as ECHO | **Assumed** to share the ladder |
| Neo Vol+, Vol− | 25 and 150 | **Stock** bands: below 50, and 100 to 199 (`0x3061688`) |
| Neo Center | GPIO2.14, low when pressed | **Stock** (`0x3061662`). Center works on a real Neo |
| Neo wheel | GPIO2.12 and 2.13, two steps per click | Pins **Stock** (`0x30617e8`). The emulator models [one click](fosi-dap-neo.md#controls-and-wheel-ux) between the two resting positions. |
| Wheel speed | 5 ms per step, no contact bounce | **Assumed** |
| Headset remote, ADC channel 2 | Returns the battery reading, which decodes as idle | **Not modelled**. Remote buttons cannot be pressed |
| microSD detect | GPIO0.11, low when inserted | **Stock**, and cards work on real ECHO players |

## Power and charging

| Value | Emulated | Evidence |
|---|---|---|
| Power hold | GPIO2.6 high | ECHO **Measured**. Neo **Stock** (`0x30532a8`), and Power on and off work on a real Neo |
| Power pair, ECHO | GPIO2.0 and GPIO0.14 | **Measured**, with a table of all four states in [hardware.md](hardware.md#board-details) |
| Power pair, Neo | GPIO2.0 and GPIO0.14 | Pins **Stock**, both driven high at start (`0x305354c`, `0x305356a`). What each state does to charging is **Assumed** to match ECHO |
| Power pair, MINI | None | **Assumed** from EchoPod. Shutdown drops GPIO0.14 and the DAC reset first |
| Charge status | GPIO2.3, low while charging | ECHO and MINI 512 **Measured**. Neo **Stock** pin (`0x3064c42`), polarity **Assumed** |
| Battery reading | ADC channel 0, 819 for 4,000 mV | ECHO **Stock** scale (5,000 mV over 1,024). MINI 512 **Measured**: its report gives 861 for 4,204 mV. Neo and MINI 8 GB **Assumed** |
| Cable detect | GRF `0x500100E8` bit 1 | ECHO **Measured**. Neo **Stock** (`0x30535d0`), and USB wake works on a real Neo. MINI **Assumed** |

### What the power tests do not prove

The emulator has no power rails. It records pins and stops when the firmware reaches `hal_power_off` or `board_power_cut`.

| Behaviour | In the emulator | So a pass does not show |
|---|---|---|
| **Power off** | The run ends when the firmware calls the cut. Releasing GPIO2.6 has no effect | That the player turns off, stays off, or turns off with a cable in. If the player stays powered after the cut, Gnarlyr waits for a new Power press and restarts; tests that stop at the cut do not reach that code |
| **Power on** | Every start begins with the power key held from 0 to 300 ms. There is no boot ROM and no power latch | That a short press starts the player, how long to hold, or that GPIO2.6 is taken in time |
| **Start by cable** | The test sets the cable bit before the start | That plugging in a cable starts a player that is off |
| **USB unplug** | The cable bit changes and nothing else does. The pair, charge pin and battery reading do not follow | That the player keeps running on battery, or notices the unplug when the pair back-feeds the rail |
| **USB replug** | The pair has no effect on detection | That a USB-C host sees the player again. On ECHO, GPIO2.0 left high without a cable blocks this (**Measured**) |
| **Charging** | Tests set the charge pin and battery reading by hand | Charge speed, the full point, or battery care limits |

Power off differs from stock on the Neo. At power off, stock Neo firmware (`0x3061266`) releases GPIO2.6 and leaves the power pair alone. Gnarlyr drops the pair first, as stock ECHO firmware does (`0x030617f2`). Check power off with and without a cable when this order changes.

## USB host

| Behaviour | Emulated | Evidence |
|---|---|---|
| Computer that waits for its user | The Mac host in `test_31_usb_fallback.py` sets the address, reads strings 1 to 3 and the full configuration descriptor, then leaves the player unconfigured | **Measured** with the macOS "Allow accessory" question |
| Start-of-frame number (`DSTS` bits 8–21) | Counts 125 µs microframes at high speed and 1 ms frames at full speed while a computer is attached, and stops when it goes silent or away | USB timing. **Assumed** to stop within one frame on a real link |
| Sound packets | Each one queues its bytes and then a note that ends the transfer. The player can only get ready for the next packet once it has taken the note | **Measured** on a DAP Neo: 10 to 11 gaps in 5.8 s of silence at 48 kHz before `usb_poll` took both at once, and 10 in 5.4 s in the emulator with every instruction 1.7 times as long |
| Other hosts | Configure the player at once, with an idealised transfer rate | **Assumed**. Check speed, sleep and hubs with a real computer |

## Display

| Value | Emulated | Evidence |
|---|---|---|
| ECHO | 480 × 222 over the VOP, 49-row offset | **Measured**, see [hardware.md](hardware.md#hardware-map--variations) |
| MINI 512 | 320 × 170 over an 8-bit GPIO bus, 35-row offset, two panel IDs | Size **Measured** by edge-to-edge drawing. The second panel ID is **Assumed** |
| MINI 8 GB | Same as MINI 512 | **Assumed** |
| Neo | 320 × 240 over the VOP, no offset | **Stock** (module 4, `0x0307cdf4`). A real Neo shows full text |
| Colour, brightness, tearing, panel timing | Not modelled beyond the commands and pixels sent | Judge these on a player |

## Audio and clocks

| Value | Emulated | Evidence |
|---|---|---|
| ECHO DACs | Two CS43198 at `0x60` and `0x66` | **Measured**: both chips' calibration was read back, see [hardware.md](hardware.md#audio--power) |
| MINI DACs | Two chips, same addresses | **Assumed**: CS43131 from product pages and EchoPod |
| Neo DAC | One CS43198 at `0x66` | **Measured**: identity bytes read back on a player |
| Neo DAC supply | GPIO2.2 high. Without it the chip loses its registers and answers nothing | **Measured** on a player |
| DAC crystal | Not modelled. The firmware assumes 22.5792 MHz | ECHO **Measured**. Neo and MINI **Assumed** |
| DAC output | Register writes and samples are recorded | No analog output, noise, gain or pop is modelled |
| 4.4 mm jack | GPIO2.8, high when plugged on ECHO and low on MINI. None on Neo | ECHO **Stock**. MINI **Assumed** from EchoPod. On the Neo this pin is the DAC mute (**Stock**) |
| Main crystal, CPU clock | 24 MHz, with the PLL worked out from its registers | **Stock** for 24, 96 and 200 MHz. The PLL always reports lock |
| Instruction timing | Approximate cycle counts | **Assumed**. Use a player for speed and battery figures |
| Clock chip | PCF8563, present on every board | ECHO and MINI 512 **Measured**. The Neo profile has none in firmware and never asks for it |

## Evidence that would replace an assumption

- **DAP Neo:** the storage path named in a debug report, and how the pair and charge pins respond to a cable.
- **MINI 512:** the exact sector count and a read-only copy of the ID block and slot 2.
- **MINI 8 GB:** a debug report, plus the same read-only copy. It is the least certain profile.
- **ECHO:** the exact sector counts of the 4 GB and 8 GB versions.
