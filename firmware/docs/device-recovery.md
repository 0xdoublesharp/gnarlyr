# Recovering a player through MaskROM

Back up internal storage if the drive still mounts, confirm your exact player model below, and follow the [device approval rules](../../AGENTS.md) before entering MaskROM on the owner's player.

## Choose your player

| Player | Recovery route |
|---|---|
| **[Snowsky ECHO](#snowsky-echo)** | If Gnarlyr starts and mounts USB, [restore FiiO firmware by file copy](device-install.md#going-back-to-fiios-firmware). Otherwise use the [verified ECHO MaskROM procedure below](#snowsky-echo). |
| **[Snowsky ECHO MINI (512 MB)](#snowsky-echo-mini-512-mb)** | Running Gnarlyr accepts FiiO `MINIV510.IMG`, `MINIV500.IMG` or `MINIV400.IMG` for file-copy rollback. Low-level recovery uses a community Windows package. |
| **[Snowsky ECHO MINI (8 GB)](#snowsky-echo-mini-8-gb)** | [EchoPod documents Rockusb recovery](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/docs/device-recovery.md) for 8 GB units. Back up first, because it can erase internal storage. |
| **[Fosi Audio DAP Neo](#fosi-audio-dap-neo)** | Running Gnarlyr accepts official `DP3_V162.IMG` for file-copy rollback. The MaskROM steps below back up both slots. |

<a id="snowsky-echo-full-size-only"></a>

## Snowsky ECHO

> [!CAUTION]
> The button combination, patched tool, and sector offsets below apply **only** to the full-size Snowsky ECHO. MaskROM writes directly to raw eMMC below the filesystem; run only the commands listed here.

### Recovery method

Internal storage may be wiped; copy off anything you want to keep if USB still mounts. You need a data USB cable plugged directly into a computer port (not a hub), a paperclip for the **RST** hole, verified stock firmware (below), and the patched `rkdeveloptool` built in step 1 (never use unpatched upstream `rkdeveloptool`).

#### Software escape hatches (when Gnarlyr still runs)

- **`MASKROM.REQ` file:** Write `MASKROM REQ` into `MASKROM.REQ` at the root of internal storage (`echo "MASKROM REQ" > MASKROM.REQ`), eject, and restart. Gnarlyr zeros the file (one-shot) and reboots into the boot ROM USB loader.
- **Power + Vol+ hold:** Plug USB directly into the computer (player on, on a message, or on the charge screen) and hold **Power + Vol+** together for 3 seconds. Gnarlyr turns the backlight off and reboots into MaskROM (`2207:262d`); proceed to step 3. While cable power is present and both keys are held, Power's 2-second shutoff and the Power+Vol+ track skip are suppressed.

If the software escape hatches don’t work, use the paperclip method in step 2. If `Power + Vol+` boots back into Gnarlyr on a `device` build, check `start.last_step=loader` in `/.gnarlyr/debug/report0.txt` or verify Vol+ reads `70–183` under **Settings → About → Keys**, and use step 2 instead.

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

This produces `rkdeveloptool-rknanod` (v1.32) in `.local/build/recovery-tool` (also selectable in Gnarlyr Deck).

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

**Windows (MSYS2) and macOS autotools** (from Podium's recovery guide) also produce `rkdeveloptool`:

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
rkdeveloptool-rknanod ld
rkdeveloptool-rknanod td
```

Check both slot headers (`RKnanoFW` at offset `0x1F8` in both files; stop if missing):

```sh
rkdeveloptool-rknanod rl 0 1 head1.bin
rkdeveloptool-rknanod rl 81920 1 head2.bin
```

Back up both firmware slots (first 80 MiB = `163840` sectors) twice and verify identical reads before writing anything:

```sh
rkdeveloptool-rknanod rl 0 163840 backup-a.bin
rkdeveloptool-rknanod rl 0 163840 backup-b.bin
cmp backup-a.bin backup-b.bin
```

#### 4. Write firmware with read-back verification

Write **Slot 2 (`81920`) first**, then **Slot 1 (`0`)**, comparing every written byte against the source before moving on. If internal storage was still accessible beforehand, remove any `ECHOVnnn.IMG`, `ECHOECHO.IMG`, or `GNARLYR.IMG` from its root so FiiO doesn't re-flash an old image on first boot.

Because FiiO images end with a 4-byte CRC past a 1 MiB boundary, read-back captures 508 trailing bytes in the final sector; compare only the exact `$BYTES` length. (For flashing a 5 MiB Gnarlyr `slot.bin` from [device-install.md](device-install.md#recovery-install-through-maskrom), set `IMG=slot.bin`, `BYTES=5242880`, and `SECTORS=10240`.)

**macOS / Linux** — set variables for your verified image (`TOOL=rkdeveloptool` on Linux):

```sh
TOOL=rkdeveloptool-rknanod

# FiiO V3.1.0 (current):
IMG=ECHOV310.IMG; BYTES=38797316; SECTORS=75777; EXPECT_SHA=331434d6c14d8046b81d06581097cf25f6e56419e6ee4bd9ac1a2837d323ec60
# Or FiiO V3.0.0:
# IMG=ECHOV300.IMG; BYTES=38797316; SECTORS=75777; EXPECT_SHA=823d03d566c881ecc0b6ee68cd595763020300726738a63463ab342f72919cb0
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
# FiiO V3.1.0 (V3.0.0: ECHOV300.IMG with the same sizes; V2.0.0: ECHOV200.IMG, 39845892, 77825)
$img = "ECHOV310.IMG"; $bytes = 38797316; $sectors = 75777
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
| **V3.1.0** (current) | [`ECHOV310.IMG`](https://fiio-firmware.fiio.net/ECHO/ECHO%20V3.1.0.zip) | `38797316` | `75777` | `331434d6c14d8046b81d06581097cf25f6e56419e6ee4bd9ac1a2837d323ec60` |
| **V3.0.0** | [`ECHOV300.IMG`](https://fiio-firmware.fiio.net/ECHO/ECHO%20V3.0.0.zip) | `38797316` | `75777` | `823d03d566c881ecc0b6ee68cd595763020300726738a63463ab342f72919cb0` |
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
| **5.1.0** | [`MINIV510.IMG`](https://fiio-firmware.fiio.net/ECHO%20MINI/ECHO%20MINI%20V5.1.0.zip) | `33554436` | `0x77b0524e` | `0x01FD0000` | `d659bd4abdbec73dffc4b2f9bd7eb8a15f4e31bdfd2316f6c3e333b4469fb58a` |
| **5.0.0** | [`MINIV500.IMG`](https://forum.fiio.com/phoneNote/showNoteContent.do?id=202501210934383987154) | `33554436` | `0x4a95c2c1` | `0x01FD0000` | `73d999d12df337768bc31c2124e5e102523d637b1feaa3c9b3dd36165ae951f1` |
| **4.0.0** | [`MINIV400.IMG`](https://forum.fiio.com/phoneNote/showNoteContent.do?id=202501210934383987154) | `33554436` | `0xfe496f80` | `0x01FCC000` | `d9eb87ada56a9f0f1e3ce02f4656c8832b7618a28e15ecc2a7d2394ba568199d` |

### Notes

- FiiO's archives hold a second file for the 8 GB model (`HIFIEC51.IMG` in 5.1.0, `HIFIEC50.IMG` in 5.0.0). Both files have the same size. Never rename or use the 8 GB file on the 512 MB model.
- The community Windows package is a third-party tool. Use it only when file-copy rollback isn’t possible.
- Do **not** run full-size ECHO `rkdeveloptool-rknanod` sector writes (`81920`) on an ECHO MINI (512 MB), which uses SD NAND with half-area Slot 2 placement. See [echo-mini-512.md](echo-mini-512.md#install-updates--rollback).

## Snowsky ECHO MINI (8 GB)

### Recovery method

- Follow [EchoPod's Rockusb recovery guide](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/docs/device-recovery.md) for 8 GB units.

### Stock firmware

| Version | File | Exact bytes | Rockchip CRC | Repeated header | SHA-256 |
|---|---|---|---|---|---|
| **5.1.0** | [`HIFIEC51.IMG`](https://fiio-firmware.fiio.net/ECHO%20MINI/ECHO%20MINI%20V5.1.0.zip) | `33554436` | `0x931151a9` | `0x01FD4000` | `dca7860a0328ec1c460786c75ddf1856b38161b1bcccb798966ddd61b5bde326` |
| **5.0.0** | [`HIFIEC50.IMG`](https://forum.fiio.com/phoneNote/showNoteContent.do?id=202501210934383987154) | `33554436` | `0xa99bb536` | `0x01FD4000` | `a3eca66875a069abff9737b10229ce968e7718d76f25bf44209e17cdc7302656` |

FiiO's 4.0.0 file for this model is `HIFIEC40.IMG` (33,554,436 bytes). Check its SHA-256 against the value used by Gnarlyr Deck, `651e8a3080c246c0fb7d3acea080a0507bf15fcf094bf3557b59866eb65f8197`.

### Notes

- The 8 GB recovery steps come from EchoPod. Back up internal storage first, because they can erase it.
- ECHO MINI (8 GB) units exist in both 68 MiB and 60 MiB firmware-area layouts with half-area Slot 2 placement; never apply full-size ECHO sector offsets (`81920`). See [echo-mini-8gb.md](echo-mini-8gb.md).

## Fosi Audio DAP Neo

### Recovery method

- **When Gnarlyr still starts and mounts USB:** Remove `GNRNEO.IMG`, copy verified official `DP3_V162.IMG` to internal storage root, and safely eject both drives ([device-install.md](device-install.md#fosi-audio-dap-neo)).
- **When the player does not boot or mount USB (MaskROM):** Use the patched [`rkdeveloptool-rknanod`](#1-build-the-patched-rkdeveloptool-once) built above (direct USB data cable, no hub).
  1. Start with the DAP Neo off and USB disconnected. If the player is unresponsive after an update has finished, hold the recessed **Reset** for five seconds while unplugged, then release it. Never reset during an update.
  2. Hold **Volume Up** for five seconds, keep it held while plugging USB directly into the computer, then release it when detected. Leave Power untouched. [Fosi’s DAP Neo quick start guide](https://drive.google.com/drive/folders/1YuPINJJ24uX5cbZEz8jX4jL_YjAFs_dx?usp=sharing) also describes connecting with Volume Up held. The screen stays black in recovery.
  3. Run `rkdeveloptool-rknanod ld`. Fosi’s Windows guide calls the connection `LOADER`. With this patched tool, continue only if exactly one `2207:262d` device is listed as `Maskrom`. Stop if it reports `Loader` or no device.
  4. Confirm the model on the case. The USB ID is shared with other players. Check for chip `C262` and a capacity of **491,520 sectors**.

     ```sh
     rkdeveloptool-rknanod rci
     rkdeveloptool-rknanod rid
     rkdeveloptool-rknanod rfi
     ```

  5. If the model, chip and capacity all match, back up the 26 MiB firmware region twice. Use a new directory and compare both files.

     ```sh
     rkdeveloptool-rknanod rl 0 53248 neo-backup-a.bin
     rkdeveloptool-rknanod rl 0 53248 neo-backup-b.bin
     cmp neo-backup-a.bin neo-backup-b.bin
     ```

### Flash layout

Read the layout with `rkdeveloptool-rknanod rfi` / `rid`:

- **Internal storage:** `Flash Size: 240 MB` (`491,520` sectors; Block Size 512 KB, Page Size 8 KB; probably SD-NAND). The tool also prints `Flash ID: EMMC` and `Manufacturer: SAMSUNG`; neither identifies the chip. `SAMSUNG` is only its label for maker ID `00`.
- **Readable MaskROM LBA range:** `0 .. 483,327` (`0x0 .. 0x76000`, `247,463,936` bytes — `491,520` sectors minus the `0x2000` / `8,192`-sector IDB offset).

| Region | MaskROM LBA | Size | Notes |
|---|---|---|---|
| **Factory slot 1** | `0` (`0x0`) | `26,624` sectors (`13 MiB`) | Factory stock repeated header at `0xc94000` |
| **Factory slot 2** | `26624` (`0x6800`, byte `0xd00000`) | `26,624` sectors (`13 MiB`) | Identical to slot 1 on factory stock. Repeated header at `0x1994000`. |
| **Original `DAP Sys`** | MBR at `196608` (96 MiB) | FAT32 starts at `196672` (286,656 sectors) | 140 MiB drive |
| **Fosi 1.6.2 `DAP Sys`** | MBR at `401408` (196 MiB) | FAT32 starts at `401472` (81,856 sectors) | 40 MiB drive. The earlier partition table can survive. These layouts overlap. |

### Stock firmware

Fosi Audio ([support.fosiaudio.com/products/dapneo](https://support.fosiaudio.com/products/dapneo)) distributes `13,631,492`-byte `RKnanoFW` images (`13 MiB + 4-byte CRC`):

| Version | File | Exact bytes | Rockchip CRC | Repeated header | SHA-256 |
|---|---|---|---|---|---|
| **1.6.2** | `DP3_V162.IMG` | `13631492` | `0xc80b51c6` | `0x00cb8000` | `ff201296d01f485dc7379c2505b95c78451955d49a06e9e5418ce072fe877aa0` |
| **1.5.5** | `DP3_V155.IMG` | `13631492` | — | — | `4713a2eb4b523d49ad003ac2df159c1c596339aef1a9a060e6ea6bbbf18e1332` |
| **1.3.7** | `DP3_V137.IMG` | `13631492` | — | — | `fcc1cd3e35b46f1f8dbcb8da39fcc5eb3f1d469cdfade5e9c6ea3bd71ac6deef` |

### Notes

- With **Fosi 1.6.2** and `DP3_V598.IMG`, the stock updater placed two 5 MiB Gnarlyr payloads at LBAs `0` and `30720` (`0x7800`, byte `0xf00000`). Both fit within the 26 MiB backup above. The second overlaps the old factory copy, leaving the stock header at LBA `26624` and its repeated header intact. To identify the installed copies, compare the full 5 MiB at each location with the update file excluding its four-byte CRC trailer. Use the full comparison to check the backup and confirm startup separately on the player.
- Never write full-size ECHO sector offsets (`81920`) onto a DAP Neo. See [fosi-dap-neo.md](fosi-dap-neo.md#install-updates--rollback).
- These steps only read and back up the player. This guide has no manual write steps for the DAP Neo; never run the full-size ECHO `wl` commands on it.
