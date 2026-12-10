# Recovering a player through MaskROM

Back up internal storage if the drive still mounts, confirm your exact player model below, and follow the [device approval rules](../../AGENTS.md) before entering MaskROM on the owner's player.

## Choose your player

| Player | Recovery route |
|---|---|
| **Snowsky ECHO (full-size)** | If Gnarlyr starts and mounts USB, [restore FiiO firmware by file copy](device-install.md#going-back-to-fiios-firmware). Otherwise use the [verified ECHO MaskROM procedure below](#snowsky-echo-full-size-only). |
| **Snowsky ECHO MINI (512 MB)** | Running Gnarlyr accepts FiiO `MINIV400.IMG` for [file-copy rollback](echo-mini-512.md#firmware-files-and-recovery). That guide also notes the community Windows recovery package (low-level recovery awaits physical verification). |
| **Snowsky ECHO MINI (8 GB)** | [EchoPod documents Rockusb recovery](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/docs/device-recovery.md) for 8 GB units (may wipe internal storage). Gnarlyr has no stock file-copy rollback for 8 GB; see [echo-mini-unicorn.md](echo-mini-unicorn.md). |
| **Fosi Audio DAP Neo** | **Gnarlyr low-level MaskROM recovery awaits physical verification.** [NeoDial reports](https://github.com/BasilSkyWalk/NeoDial/blob/main/docs/going-back-to-stock.md) Rockusb entry via **Vol+ + Vol− + OK** with 13 MiB (`26,624`-sector) slots at sectors `0` and `30720`. See [fosi-dap-neo.md](fosi-dap-neo.md#stock-firmware-files-and-rollback). |

## Snowsky ECHO (full-size) only

> [!CAUTION]
> The button combination, patched tool, and sector offsets below apply **only** to the full-size Snowsky ECHO. MaskROM writes directly to raw eMMC below the filesystem; run only the commands listed here.

## What you need

- **Official FiiO ECHO firmware** (choose one and verify its size and SHA-256):

| Version | File | Exact bytes | Sectors | SHA-256 |
|---|---|---|---|---|
| **V3.0.0** (current) | [`ECHOV300.IMG`](https://fiio-firmware.fiio.net/ECHO/ECHO%20V3.0.0.zip) | `38797316` | `75777` | `823d03d566c881ecc0b6ee68cd595763020300726738a63463ab342f72919cb0` |
| **V2.0.0** | [`ECHOV200.IMG`](https://fiio-firmware.fiio.net/ECHO/ECHO%20V2.0.0.zip) | `39845892` | `77825` | `c6a3b6c86b141c0a428771f8a611fbd44cc12d561acb033a98640b0bf24f8d57` |

- A data USB cable plugged directly into a computer port (not a hub).
- A paperclip for the **RST** hole.
- The patched `rkdeveloptool` built in step 1 (never use unpatched upstream `rkdeveloptool`).

Internal storage may be wiped; copy off anything you want to keep if USB still mounts.

## Software escape hatches (when Gnarlyr still runs)

- **`MASKROM.REQ` file:** Write `MASKROM REQ` into `MASKROM.REQ` at the root of internal storage (`echo "MASKROM REQ" > MASKROM.REQ`), eject, and restart. Gnarlyr zeros the file (one-shot) and reboots into the boot ROM USB loader.
- **Power + Vol+ hold:** Plug USB directly into the computer (player on, on a message, or on the charge screen) and hold **Power + Vol+** together for 3 seconds. Gnarlyr turns the backlight off and reboots into MaskROM (`2207:262d`); proceed to step 3. While cable power is present and both keys are held, Power's 2-second shutoff and the Power+Vol+ track skip are suppressed.

Both software escape hatches are verified in the emulator; the hardware paperclip method in step 2 is the proven fallback on physical units. If `Power + Vol+` boots back into Gnarlyr on a `device` build, check `start.last_step=loader` in `/.gnarlyr/debug/report0.txt` or verify Vol+ reads `70–183` under **Settings → About → Keys**, and use step 2 instead.

## 1. Build the patched `rkdeveloptool` (once)

`tools/recovery/patch_rkdeveloptool.py` patches upstream revision `304f073752fd25c854e1bcf05d8e7f925b1f4e14` for the ECHO (5000 ms timeout, 32 sectors per transfer, MaskROM USB ID `2207:262d`, and chip version from `bcdDevice`).

### macOS with CMake

Requires Xcode Command Line Tools (`xcode-select --install`), Git, Python 3, and Homebrew `brew install cmake libusb pkgconf`. From the repository root:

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

### Linux

Install Git, Python 3, autotools, and `libusb-1.0` headers (Debian/Ubuntu: `sudo apt install git python3 build-essential autoconf automake libtool pkg-config libusb-1.0-0-dev`; Fedora: `sudo dnf install git python3 gcc-c++ autoconf automake libtool pkgconf-pkg-config libusb1-devel`). From the repository root:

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

### Windows (MSYS2) and macOS autotools

Untested by this project (adapted from Podium's recovery guide); both produce `rkdeveloptool`:

- **Windows (MSYS2 CLANG64):** Install `mingw-w64-clang-x86_64-{clang,compiler-rt,autotools,libusb}` and `git`, clone and patch the pinned revision above, then run `autoreconf -fi && mkdir -p build-clang64 && cd build-clang64 && ../configure --prefix=/clang64` and `make AM_CPPFLAGS='-Wall -Wextra -Wreturn-type -fno-strict-aliasing -D_FILE_OFFSET_BITS=64 -D_LARGE_FILE $(LIBUSB1_CFLAGS)'`. Keep `C:\msys64\clang64\bin` on `PATH`.
- **macOS autotools:** `brew install libusb automake autoconf pkgconf`, clone and patch the pinned revision, then run `./autogen.sh && ./configure && make CXXFLAGS="-g -O2 -Wno-vla-cxx-extension"`.

## 2. Enter MaskROM

1. Unplug USB and press the **RST** hole with a paperclip (do not press Power).
2. Hold **every button except Power** (`▶‖`, `≡`, `↩`, and the volume rocker).
3. While holding all buttons, plug the USB cable directly into the computer. Release after 2–3 seconds.
4. The screen stays completely black.

### Windows only: bind MaskROM to WinUSB (once)

With the ECHO in MaskROM (`USB\VID_2207&PID_262D`), run [Zadig](https://github.com/pbatard/libwdi/releases), enable **Options → List All Devices**, verify the exact USB ID `2207` `262D`, set target to **WinUSB**, and click **Install Driver**. Normal USB storage drives are unaffected.

## 3. Check connection and back up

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

## 4. Write firmware with read-back verification

Write **Slot 2 (`81920`) first**, then **Slot 1 (`0`)**, comparing every written byte against the source before moving on. If internal storage was still accessible beforehand, remove any `ECHOVnnn.IMG`, `ECHOECHO.IMG`, or `GNARLYR.IMG` from its root so FiiO doesn't re-flash an old image on first boot.

Because FiiO images end with a 4-byte CRC past a 1 MiB boundary, read-back captures 508 trailing bytes in the final sector; compare only the exact `$BYTES` length. (For flashing a 5 MiB Gnarlyr `slot.bin` from [device-install.md](device-install.md#recovery-install-through-maskrom), set `IMG=slot.bin`, `BYTES=5242880`, and `SECTORS=10240`.)

### macOS / Linux

Set the variables for your verified image (`TOOL=rkdeveloptool` on Linux):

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

### Windows PowerShell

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

## Rules

- **Never run `db`:** It fails on this boot ROM and can wedge USB. Never run `ul`, `ef`, `wlx`, unpacked parts, or RKAF tools.
- **Only write firmware slots:** The only valid write sectors in this guide are `81920` (Slot 2) and `0` (Slot 1).
- **Hung command (> 1 min with no progress):** Press `Ctrl+C`, unplug, press **RST**, re-enter MaskROM, and start again from `ld`.
- **Repeated `wl` failure:** Try another USB port, cable, or computer. A partial write leaves the player unbootable until a clean write completes.

## If it goes wrong

| Symptom | Try |
|---|---|
| `2207:262d` does not appear | Repeat step 2 using a data cable plugged directly into the computer |
| `ld` shows `Loader` instead of `Maskrom` | Patch did not apply; rebuild `rkdeveloptool` |
| `ld` lists nothing on Windows | Bind `2207:262D` to WinUSB with Zadig (step 2) |
| `td` hangs or times out | Unplug, press **RST**, retry; on Linux disable USB autosuspend |
| Read-back mismatch | Rewrite that slot and re-verify; never run `rd` until both slots match |
| Won't start after `rd` | Unplug, press **RST**, wait 10 seconds, then press **Power** |
