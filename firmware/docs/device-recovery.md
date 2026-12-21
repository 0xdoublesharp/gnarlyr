# Recovering a player through MaskROM

Back up internal storage if the drive still mounts, confirm your exact player model below, and follow the [device approval rules](../../AGENTS.md) before entering MaskROM on the owner's player.

## Choose your player

| Player | Recovery route |
|---|---|
| **[Snowsky ECHO](#snowsky-echo)** | If Gnarlyr starts and mounts USB, [restore FiiO firmware by file copy](device-install.md#going-back-to-fiios-firmware). Otherwise use the [verified ECHO MaskROM procedure below](#snowsky-echo). |
| **[Snowsky ECHO MINI (512 MB)](#snowsky-echo-mini-512-mb)** | Running Gnarlyr accepts FiiO `MINIV500.IMG` or `MINIV400.IMG` for file-copy rollback. Low-level community Windows recovery has been verified offline only. |
| **[Snowsky ECHO MINI (8 GB)](#snowsky-echo-mini-8-gb)** | [EchoPod documents Rockusb recovery](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/docs/device-recovery.md) for 8 GB units (may wipe internal storage). Gnarlyr has no stock file-copy rollback for 8 GB. |
| **[Fosi Audio DAP Neo](#fosi-audio-dap-neo)** | Running Gnarlyr accepts official `DP3_V162.IMG` for file-copy rollback. Physical MaskROM entry, inspection, and full read-back are verified with `rkdeveloptool-echo` (slots at sectors `0` and `26624`); MaskROM write/restore awaits physical verification. |

<a id="snowsky-echo-full-size-only"></a>

## Snowsky ECHO

> [!CAUTION]
> The button combination, patched tool, and sector offsets below apply **only** to the full-size Snowsky ECHO. MaskROM writes directly to raw eMMC below the filesystem; run only the commands listed here.

### Recovery method

Internal storage may be wiped; copy off anything you want to keep if USB still mounts. You need a data USB cable plugged directly into a computer port (not a hub), a paperclip for the **RST** hole, verified stock firmware (below), and the patched `rkdeveloptool` built in step 1 (never use unpatched upstream `rkdeveloptool`).

#### Software escape hatches (when Gnarlyr still runs)

- **`MASKROM.REQ` file:** Write `MASKROM REQ` into `MASKROM.REQ` at the root of internal storage (`echo "MASKROM REQ" > MASKROM.REQ`), eject, and restart. Gnarlyr zeros the file (one-shot) and reboots into the boot ROM USB loader.
- **Power + Vol+ hold:** Plug USB directly into the computer (player on, on a message, or on the charge screen) and hold **Power + Vol+** together for 3 seconds. Gnarlyr turns the backlight off and reboots into MaskROM (`2207:262d`); proceed to step 3. While cable power is present and both keys are held, Power's 2-second shutoff and the Power+Vol+ track skip are suppressed.

Both software escape hatches are verified in the emulator; the hardware paperclip method in step 2 is the proven fallback on physical units. If `Power + Vol+` boots back into Gnarlyr on a `device` build, check `start.last_step=loader` in `/.gnarlyr/debug/report0.txt` or verify Vol+ reads `70–183` under **Settings → About → Keys**, and use step 2 instead.

#### 1. Build the patched `rkdeveloptool` (once)

`tools/recovery/patch_rkdeveloptool.py` patches upstream revision `304f073752fd25c854e1bcf05d8e7f925b1f4e14` for the ECHO (5000 ms timeout, 32 sectors per transfer, MaskROM USB ID `2207:262d`, and chip version from `bcdDevice`).

**macOS with CMake** — requires Xcode Command Line Tools (`xcode-select --install`), Git, Python 3, and Homebrew `brew install cmake libusb pkgconf`. From the repository root:

```sh
recovery_build="$PWD/.local/build/recovery-tool"
git clone https://github.com/rockchip-linux/rkdeveloptool.git .local/references/rkdeveloptool
git -C .local/references/rkdeveloptool checkout --detach 304f073752fd25c854e1bcf05d8e7f925b1f4e14
python3 tools/recovery/patch_rkdeveloptool.py .local/references/rkdeveloptool
cmake -S tools/recovery -B "$recovery_build" \
  -DRKDEVELOPTOOL_SOURCE="$PWD/.local/references/rkdeveloptool" -DCMAKE_BUILD_TYPE=Release
cmake --build "$recovery_build" --parallel 4
export PATH="$recovery_build:$PATH"
```

This produces `rkdeveloptool-echo` (v1.32) in `.local/build/recovery-tool` (also selectable in Gnarlyr Companion).

**Linux** — install Git, Python 3, autotools, and `libusb-1.0` headers (Debian/Ubuntu: `sudo apt install git python3 build-essential autoconf automake libtool pkg-config libusb-1.0-0-dev`; Fedora: `sudo dnf install git python3 gcc-c++ autoconf automake libtool pkgconf-pkg-config libusb1-devel`). From the repository root:

```sh
git clone https://github.com/rockchip-linux/rkdeveloptool.git .local/references/rkdeveloptool
git -C .local/references/rkdeveloptool checkout --detach 304f073752fd25c854e1bcf05d8e7f925b1f4e14
python3 tools/recovery/patch_rkdeveloptool.py .local/references/rkdeveloptool
cd .local/references/rkdeveloptool && autoreconf -fi && ./configure && make -j"$(nproc)"
export PATH="$PWD:$PATH"
```

Use `rkdeveloptool` in commands below. Run with `sudo` or add a udev rule for `2207:262d`:

```sh
echo 'SUBSYSTEM=="usb", ATTR{idVendor}=="2207", ATTR{idProduct}=="262d", MODE="0666"' | sudo tee /etc/udev/rules.d/99-snowsky-echo-maskrom.rules
sudo udevadm control --reload-rules && sudo udevadm trigger
```

**Windows (MSYS2) and macOS autotools** — untested by this project (adapted from Podium's recovery guide); both produce `rkdeveloptool`:

- **Windows (MSYS2 CLANG64):** Install `mingw-w64-clang-x86_64-{clang,compiler-rt,autotools,libusb}` and `git`, clone and patch the pinned revision above, then run `autoreconf -fi && mkdir -p build-clang64 && cd build-clang64 && ../configure --prefix=/clang64` and `make AM_CPPFLAGS='-Wall -Wextra -Wreturn-type -fno-strict-aliasing -D_FILE_OFFSET_BITS=64 -D_LARGE_FILE $(LIBUSB1_CFLAGS)'`. Keep `C:\msys64\clang64\bin` on `PATH`.
- **macOS autotools:** `brew install libusb automake autoconf pkgconf`, clone and patch the pinned revision, then run `./autogen.sh && ./configure && make CXXFLAGS="-g -O2 -Wno-vla-cxx-extension"`.

#### 2. Enter MaskROM

1. Unplug USB and press the **RST** hole with a paperclip (do not press Power).
2. Hold **every button except Power** (`▶‖`, `≡`, `↩`, and the volume rocker).
3. While holding all buttons, plug the USB cable directly into the computer. Release after 2–3 seconds.
4. The screen stays completely black.

**Windows only (bind MaskROM to WinUSB once):** With the ECHO in MaskROM (`USB\VID_2207&PID_262D`), run [Zadig](https://github.com/pbatard/libwdi/releases), enable **Options → List All Devices**, verify the exact USB ID `2207` `262D`, set target to **WinUSB**, and click **Install Driver**. Normal USB storage drives are unaffected.

#### 3. Check connection and back up

Wait 2 seconds after `ld` lists the device before running `td`. Proceed **only** if `ld` reports `Maskrom` and `td` prints `Test Device OK.`

```sh
rkdeveloptool-echo ld
rkdeveloptool-echo td
```

Check both slot headers (`RKnanoFW` at offset `0x1F8` in both files; stop if missing):

```sh
rkdeveloptool-echo rl 0 1 head1.bin
rkdeveloptool-echo rl 81920 1 head2.bin
```

Back up both firmware slots (first 80 MiB = `163840` sectors) twice and verify identical reads before writing anything:

```sh
rkdeveloptool-echo rl 0 163840 backup-a.bin
rkdeveloptool-echo rl 0 163840 backup-b.bin
cmp backup-a.bin backup-b.bin
```

#### 4. Write firmware with read-back verification

Write **Slot 2 (`81920`) first**, then **Slot 1 (`0`)**, comparing every written byte against the source before moving on. If internal storage was still accessible beforehand, remove any `ECHOVnnn.IMG`, `ECHOECHO.IMG`, or `GNARLYR.IMG` from its root so FiiO doesn't re-flash an old image on first boot.

Because FiiO images end with a 4-byte CRC past a 1 MiB boundary, read-back captures 508 trailing bytes in the final sector; compare only the exact `$BYTES` length. (For flashing a 5 MiB Gnarlyr `slot.bin` from [device-install.md](device-install.md#recovery-install-through-maskrom), set `IMG=slot.bin`, `BYTES=5242880`, and `SECTORS=10240`.)

**macOS / Linux** — set variables for your verified image (`TOOL=rkdeveloptool` on Linux):

```sh
TOOL=rkdeveloptool-echo

# FiiO V3.0.0 (current):
IMG=ECHOV300.IMG; BYTES=38797316; SECTORS=75777; EXPECT_SHA=823d03d566c881ecc0b6ee68cd595763020300726738a63463ab342f72919cb0
# Or FiiO V2.0.0:
# IMG=ECHOV200.IMG; BYTES=39845892; SECTORS=77825; EXPECT_SHA=c6a3b6c86b141c0a428771f8a611fbd44cc12d561acb033a98640b0bf24f8d57

# Verify exact size and SHA-256 before writing
test "$(wc -c < "$IMG")" -eq "$BYTES"
shasum -a 256 "$IMG" | grep -q "^$EXPECT_SHA  "

# 1. Write and verify Slot 2 (sector 81920) — stop if cmp prints anything
"$TOOL" wl 81920 "$IMG"
"$TOOL" rl 81920 "$SECTORS" readback2.bin
head -c "$BYTES" readback2.bin | cmp - "$IMG"

# 2. Write and verify Slot 1 (sector 0) — stop if cmp prints anything
"$TOOL" wl 0 "$IMG"
"$TOOL" rl 0 "$SECTORS" readback1.bin
head -c "$BYTES" readback1.bin | cmp - "$IMG"

# 3. Restart into written firmware
"$TOOL" rd
```

**Windows PowerShell:**

```powershell
# FiiO V3.0.0 (for V2.0.0 use ECHOV200.IMG, 39845892, 77825, and V2.0.0 SHA-256)
$img = "ECHOV300.IMG"; $bytes = 38797316; $sectors = 75777
$expect = (Get-FileHash -Algorithm SHA256 $img).Hash

foreach ($slot in @(81920, 0)) {
  rkdeveloptool.exe wl $slot $img
  rkdeveloptool.exe rl $slot $sectors "readback-$slot.bin"
  $rb = ([BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([IO.File]::ReadAllBytes("readback-$slot.bin"), 0, $bytes)) -replace '-','')
  if ($rb -ne $expect) { throw "Read-back mismatch on slot $slot — rewrite before continuing" }
}
rkdeveloptool.exe rd
```

`rd` prints `Reset Device OK.` and boots the restored firmware. If the screen stays black, unplug USB, press **RST**, wait 10 seconds, and press **Power**. Confirm the version in **Settings → About**. Do not unplug or let the computer sleep while `wl` is writing.

### Stock firmware

Choose one official FiiO ECHO firmware and verify its exact size and SHA-256 before writing:

| Version | File | Exact bytes | Sectors | SHA-256 |
|---|---|---|---|---|
| **V3.0.0** (current) | [`ECHOV300.IMG`](https://fiio-firmware.fiio.net/ECHO/ECHO%20V3.0.0.zip) | `38797316` | `75777` | `823d03d566c881ecc0b6ee68cd595763020300726738a63463ab342f72919cb0` |
| **V2.0.0** | [`ECHOV200.IMG`](https://fiio-firmware.fiio.net/ECHO/ECHO%20V2.0.0.zip) | `39845892` | `77825` | `c6a3b6c86b141c0a428771f8a611fbd44cc12d561acb033a98640b0bf24f8d57` |

### Notes

- **Never run `db`:** It fails on this boot ROM and can wedge USB. Never run `ul`, `ef`, `wlx`, unpacked parts, or RKAF tools.
- **Only write firmware slots:** The only valid write sectors for full-size ECHO are `81920` (Slot 2) and `0` (Slot 1).
- **Hung command (> 1 min with no progress):** Press `Ctrl+C`, unplug, press **RST**, re-enter MaskROM, and start again from `ld`.
- **Repeated `wl` failure:** Try another USB port, cable, or computer. A partial write leaves the player unbootable until a clean write completes.

| Symptom | Try |
|---|---|
| `2207:262d` does not appear | Repeat step 2 using a data cable plugged directly into the computer |
| `ld` shows `Loader` instead of `Maskrom` | Patch did not apply; rebuild `rkdeveloptool` |
| `ld` lists nothing on Windows | Bind `2207:262D` to WinUSB with Zadig (step 2) |
| `td` hangs or times out | Unplug, press **RST**, retry; on Linux disable USB autosuspend |
| Read-back mismatch | Rewrite that slot and re-verify; never run `rd` until both slots match |
| Won't start after `rd` | Unplug, press **RST**, wait 10 seconds, then press **Power** |
| `rd` returns to MaskROM after a software escape | Cause not confirmed; the loader flag the escape sets may outlast the reset, and Gnarlyr only clears it once it starts. Unplug, press **RST**, then press **Power** |

## Snowsky ECHO MINI (512 MB)

### Recovery method

- **When Gnarlyr still starts and mounts USB:** Remove `GNRM512.IMG` and any other update images. Copy just one verified FiiO image from the table below to the root of internal storage and safely eject both drives ([device-install.md](device-install.md#snowsky-echo-mini-512-mb)).
- **When the player does not boot or mount USB:** A [community 512 MB Windows recovery package](https://github.com/sanskaryadav8/ECHO-Mini-512MB-Unbrick-Tool/tree/e9e9857a999eeb1e685a8c24a88a9f088cf376d9) wraps an `RKFW` image (SHA-256 `71acaa37b2d917c37bfc196fc8be6d6ac477a86d95ecbe308f71ea059f57fae4`) whose embedded 32 MiB body reproduces `MINIV400.IMG` and whose boot block matches the [FiiO support mirror](https://github.com/BlackVllad/ECHO-Firmware-Tool).

### Stock firmware

| Version | File | Exact bytes | Rockchip CRC | Repeated header | SHA-256 |
|---|---|---|---|---|---|
| **5.0.0** | [`MINIV500.IMG`](https://forum.fiio.com/phoneNote/showNoteContent.do?id=202501210934383987154) | `33554436` | `0x4a95c2c1` | `0x01FD0000` | `73d999d12df337768bc31c2124e5e102523d637b1feaa3c9b3dd36165ae951f1` |
| **4.0.0** | [`MINIV400.IMG`](https://forum.fiio.com/phoneNote/showNoteContent.do?id=202501210934383987154) | `33554436` | `0xfe496f80` | `0x01FCC000` | `d9eb87ada56a9f0f1e3ce02f4656c8832b7618a28e15ecc2a7d2394ba568199d` |

### Notes

- FiiO's 5.0.0 archive also contains `HIFIEC50.IMG` for the 8 GB model. Both files have the same size. Never rename or use the 8 GB file on the 512 MB model.
- Low-level recovery package contents are verified offline only; Gnarlyr has not yet verified the community Windows tool on physical hardware.
- Do **not** run full-size ECHO `rkdeveloptool-echo` sector writes (`81920`) on an ECHO MINI (512 MB), which uses SD NAND with half-area Slot 2 placement. See [echo-mini-512.md](echo-mini-512.md#install-updates--rollback).

## Snowsky ECHO MINI (8 GB)

### Recovery method

- **File-copy rollback:** Not implemented in Gnarlyr for ECHO MINI (8 GB).
- **Low-level recovery:** Follow [EchoPod's Rockusb recovery guide](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/docs/device-recovery.md) for 8 GB units (may wipe internal storage).

### Stock firmware

FiiO uses `HIFIEC50.IMG` (5.0.0) and `HIFIEC40.IMG` (4.0.0) for the 8 GB model. Gnarlyr does not bundle or validate 8 GB stock rollback images yet.

### Notes

- Physical recovery on 8 GB units has not been verified by Gnarlyr.
- ECHO MINI (8 GB) units exist in both 68 MiB and 60 MiB firmware-area layouts with half-area Slot 2 placement; never apply full-size ECHO sector offsets (`81920`). See [echo-mini-8gb.md](echo-mini-8gb.md).

## Fosi Audio DAP Neo

### Recovery method

- **When Gnarlyr still starts and mounts USB:** Remove `GNRNEO.IMG`, copy verified official `DP3_V162.IMG` to internal storage root, and safely eject both drives ([device-install.md](device-install.md#fosi-audio-dap-neo)).
- **When the player does not boot or mount USB (MaskROM):** Use the patched [`rkdeveloptool-echo`](#1-build-the-patched-rkdeveloptool-once) built above (direct USB data cable, no hub).
  1. Power off the DAP Neo completely and unplug USB.
  2. Hold **Vol+ + Vol− + Center (OK)** while plugging the USB cable directly into the computer. The screen stays black and the unit enumerates as `2207:262d` (`Maskrom`, RKnanoD `Chip Info: C262`).
  3. Confirm detection and flash geometry, then back up both 13 MiB firmware slots (`53,248` sectors = 26 MiB, covering `0x0 .. 0xd000`) twice and verify identical reads:
     ```sh
     rkdeveloptool-echo ld
     rkdeveloptool-echo rci
     rkdeveloptool-echo rid
     rkdeveloptool-echo rfi
     rkdeveloptool-echo rl 0 53248 neo-backup-a.bin
     rkdeveloptool-echo rl 0 53248 neo-backup-b.bin
     cmp neo-backup-a.bin neo-backup-b.bin
     ```
- **Verification status:**
  - **Verified on physical hardware:** MaskROM entry (`Vol+ + Vol− + Center (OK)` → `2207:262d`), `rkdeveloptool-echo` `ld` / `rci` / `rid` / `rfi`, full 240 MB readable-range read-back, exact slot and partition offsets, and bit-for-bit identical 26 MiB double-read of both factory stock slots.
  - **Seen on physical hardware:** after entering MaskROM with **Power + Vol+** and writing both slots, `rd` printed `Reset Device OK.` but the player came back as `2207:262d`. Unplugging USB and pressing **RST** ended it, and **Power** then started the new build.
  - **Awaiting physical verification:** MaskROM write/restore (`wl` / `rd`), Gnarlyr physical boot, and hardware audio, wheel/button control, and Bluetooth checks.

### Verified flash layout

Verified on a physical Fosi Audio DAP Neo via `rkdeveloptool-echo rfi` / `rid` and full flash read-back:

- **Internal storage:** `Flash Size: 240 MB` (`491,520` sectors; Block Size 512 KB, Page Size 8 KB). The chip is probably SD-NAND, awaiting confirmation on the player. The tool also prints `Flash ID: EMMC` and `Manufacturer: SAMSUNG`; neither identifies the chip. `SAMSUNG` is only its label for maker ID `00`.
- **Readable MaskROM LBA range:** `0 .. 483,327` (`0x0 .. 0x76000`, `247,463,936` bytes — `491,520` sectors minus the `0x2000` / `8,192`-sector IDB offset).

| Region | MaskROM LBA | Size | Notes |
|---|---|---|---|
| **Slot 1** | `0` (`0x0`) | `26,624` sectors (`13 MiB`) | Factory stock repeated header at `0xc94000` |
| **Slot 2** | `26624` (`0x6800`, byte `0xd00000`) | `26,624` sectors (`13 MiB`) | Identical copy of Slot 1 on factory stock; repeated header at `0x1994000`. **Not `30720` (`0x7800`)**, which reads all zeros on physical hardware. |
| **User data (`DAP Sys`)** | MBR at `196608` (`0x30000`, 96 MiB) | FAT32 starts at `196672` (`286,656` sectors = 146.8 MB) | User storage outside the firmware slots |

### Stock firmware

Fosi Audio ([support.fosiaudio.com/products/dapneo](https://support.fosiaudio.com/products/dapneo)) distributes `13,631,492`-byte `RKnanoFW` images (`13 MiB + 4-byte CRC`):

| Version | File | Exact bytes | Rockchip CRC | Repeated header | SHA-256 |
|---|---|---|---|---|---|
| **1.6.2** | `DP3_V162.IMG` | `13631492` | `0xc80b51c6` | `0x00cb8000` | `ff201296d01f485dc7379c2505b95c78451955d49a06e9e5418ce072fe877aa0` |
| **1.5.5** | `DP3_V155.IMG` | `13631492` | — | — | `4713a2eb4b523d49ad003ac2df159c1c596339aef1a9a060e6ea6bbbf18e1332` |
| **1.3.7** | `DP3_V137.IMG` | `13631492` | — | — | `fcc1cd3e35b46f1f8dbcb8da39fcc5eb3f1d469cdfade5e9c6ea3bd71ac6deef` |

### Notes

- **Slot 2 sits at MaskROM LBA `26624` (`0x6800`), not `30720` (`0x7800`):** Earlier third-party documentation ([NeoDial](https://github.com/BasilSkyWalk/NeoDial/blob/main/docs/going-back-to-stock.md)) reported `30720`, which is all zeros on physical hardware. On factory stock, Slot 1 (`0`) and Slot 2 (`26624`) sit back-to-back as identical `26,624`-sector (13 MiB) copies.
- Never write full-size ECHO sector offsets (`81920`) onto a DAP Neo. See [fosi-dap-neo.md](fosi-dap-neo.md#install-updates--rollback).
- MaskROM write/restore (`wl` / `rd`), Gnarlyr physical boot, and hardware audio/controls/Bluetooth checks have not yet been verified on a physical DAP Neo.
