# Recovering a player through maskrom

## Choose your player

Confirm the model and internal storage before choosing a recovery route. Follow the [device approval rules](../../AGENTS.md) before entering MaskROM or accessing the owner's player.

| Player | Recovery route |
|---|---|
| **Snowsky ECHO (full-size)** | If Gnarlyr still starts and its drives mount, [restore FiiO's firmware by file copy](device-install.md#going-back-to-fiios-firmware). If it cannot start or expose its drives, use the [verified ECHO MaskROM procedure below](#snowsky-echo-full-size-only). |
| **Snowsky ECHO MINI (512 MB)** | A running Gnarlyr build accepts FiiO's `MINIV400.IMG` as a [file-copy rollback](echo-mini-512.md#firmware-files-and-recovery). That page also describes the separate community Windows recovery package, whose contents were checked offline. Gnarlyr has yet to verify that low-level recovery on hardware. |
| **Snowsky ECHO MINI (8 GB)** | [EchoPod tested its Rockusb recovery route](https://github.com/BasilSkyWalk/echopod/blob/v0.15.0/docs/device-recovery.md) on an 8 GB unit. Internal storage may be wiped. Back it up while the drive still mounts. Gnarlyr has no stock file-copy rollback for this variant. See the [8 GB target notes](echo-mini-unicorn.md). |
| **Fosi Audio DAP Neo** | **Gnarlyr's low-level MaskROM recovery is pending physical verification.** [NeoDial reports](https://github.com/BasilSkyWalk/NeoDial/blob/main/docs/going-back-to-stock.md) Rockusb entry with Vol+ + Vol− + OK and slots starting at sectors `0` and `30720`, each `26,624` sectors (13 MiB). See the [DAP Neo firmware and rollback notes](fosi-dap-neo.md#stock-firmware-files-and-rollback). |

## Snowsky ECHO (full-size) only

The button combination, patched tool, and raw sector offsets below apply only to the full-size ECHO. Use the model-specific route above for either ECHO MINI or the DAP Neo.

Maskrom writes go straight to internal storage, below the file system. A wrong command can leave the player unable to start until a later write succeeds. Follow the steps exactly, and don't run any command not listed here.

The procedure follows ReChord's Linux debrick guide, the livetrack.club debrick guide and Podium's recovery document. On the owner's ECHO (full size, 4 GB) it has been used from macOS many times: to read and back up both firmware slots, to install builds of this project, to put a known-good Gnarlyr build back after broken test builds, and to write FiiO's V2.0.0 back. The paperclip and key combination of step 2, the USB ID `2207:262d` and the commands in steps 3 and 4 are the ones that were run.

## What you need

- FiiO's official firmware for the full-size ECHO:
  - **V3.0.0 (`ECHOV300.IMG`, current):** from [ECHO V3.0.0.zip](https://fiio-firmware.fiio.net/ECHO/ECHO%20V3.0.0.zip) — `38,797,316` bytes (`75,777` sectors), SHA-256 `823d03d566c881ecc0b6ee68cd595763020300726738a63463ab342f72919cb0`.
  - **V2.0.0 (`ECHOV200.IMG`):** from [ECHO V2.0.0.zip](https://fiio-firmware.fiio.net/ECHO/ECHO%20V2.0.0.zip) — `39,845,892` bytes (`77,825` sectors), SHA-256 `c6a3b6c86b141c0a428771f8a611fbd44cc12d561acb033a98640b0bf24f8d57`.
- A data USB cable (not charge-only), plugged into a port on the computer itself, not a hub.
- A paperclip for the RST hole.
- The patched `rkdeveloptool` (below). Never use any other `rkdeveloptool` binary: the upstream tool doesn't know this device.

Internal storage may be wiped. If the player still shows its drive over USB, copy off anything you want to keep first.

## Escape hatch: `MASKROM.REQ`

Gnarlyr checks internal storage at every start for a file named `MASKROM.REQ` in the top folder. If it starts with the text `MASKROM REQ`, the player overwrites that text with zeros (so the request fires once) and reboots into the boot ROM's USB loader, the same state as step 2 below, with no paperclip and no key combination. To use it, put the file there while the player is still running (`echo "MASKROM REQ" > MASKROM.REQ` on the internal drive), eject, and restart the player. A file without that text, or an empty one, does nothing.

This is checked in the emulator. This project has not used it on a player yet; the paperclip route (step 2) is the one known to work.

## Escape hatch: Power and vol+

The same restart into the boot ROM's USB loader works without a file and without USB storage:

1. Plug the cable into the computer (a port on the computer itself). The player can be on, showing a message, or switched off on the cable (the dark charge screen). If the player is fully off, plugging the cable in starts it; that is enough.
2. Hold **Power** and **vol+** together for about 3 s.
3. After 3 s with both keys held and the cable powered, the player restarts into maskrom. Let go, then run `rkdeveloptool-echo ld` (step 3 below).

The screen goes black once the player is in the loader: Gnarlyr switches the backlight off just before the restart, because the panel would otherwise keep showing its last picture, which looks like a frozen player.

Gnarlyr checks the keys every 5 ms for as long as it runs, from the first key scan at start-up, including at messages, on the charge screen, on Home, Now Playing and the USB mode chooser, and during a USB session. While both keys are held with cable power, Power's own hold (switching off, or the charge screen, after 2 s) and the Power + vol+ next-track shortcut are ignored, so neither can get in before the 3 s restart; Power alone still switches off after 2 s, also when vol+ was touched briefly during the hold: Power's 2 s then count from the moment vol+ is let go. Without cable power, with only one of the keys, or with a key let go before 3 s, nothing happens. Two ladder keys can't be told apart on this player, so the combination uses Power plus one ladder key.

If the player starts Gnarlyr again instead of staying black, the restart didn't reach maskrom; the keys then do nothing until Power is let go. In a `device` build, connect it as a drive once: `/.gnarlyr/debug/report0.txt` then says `start.last_step=loader`, which tells the developer the restart was requested but the boot ROM didn't stay in the loader. Use the paperclip route (step 2 below). If nothing happens at all, Settings → About → Keys opens the key test in a `device` build: vol+ alone should read between 70 and 183. Power leaves it.

The emulator checks the timing, the restart request, the dark backlight at the restart, and that Power's hold and the next-track shortcut stay out of the way on Home, Now Playing, the USB mode chooser and during a USB session. On the player, an earlier build that checked the keys only at start-up failed once, and build `e1ee558` switched off at the 2 s Power hold before the 3 s check from app screens ([`known-issues.md`](known-issues.md)); the current check has not been tried on a player yet. FiiO's own firmware for this player writes the same loader request before it restarts. It needs a build that gets as far as its key scanning; otherwise use the paperclip.

## 1. Build the patched `rkdeveloptool` (once)

The upstream tool needs four changes for this device: a 5000 ms command timeout, 32 sectors per transfer, maskrom detection for USB ID `2207:262d`, and the chip version read from that device's `bcdDevice`. `../../tools/recovery/patch_rkdeveloptool.py` makes them on upstream revision `304f073752fd25c854e1bcf05d8e7f925b1f4e14`. It prints `ok: Echo changes applied`, and refuses a source it doesn't recognise or one that is already patched.

### macOS with CMake

Install the Xcode Command Line Tools (`xcode-select --install`) if needed, and make sure Git and Python 3 are on your PATH. With Homebrew, install the build dependencies with `brew install cmake libusb pkgconf`.

Run these commands from the root of your Gnarlyr checkout:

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

CMake checks the pinned revision and the patch before building `rkdeveloptool-echo` version 1.32 in `.local/build/recovery-tool`. The last command adds it to PATH for the current terminal. In Gnarlyr Companion, select the executable from that build folder. To rebuild later, rerun the CMake commands using the existing patched checkout.

### Linux

Install Git, Python 3, autotools, and `libusb-1.0` headers (Debian/Ubuntu: `sudo apt install git python3 build-essential autoconf automake libtool pkg-config libusb-1.0-0-dev`; Fedora: `sudo dnf install git python3 gcc-c++ autoconf automake libtool pkgconf-pkg-config libusb1-devel`). From the root of your Gnarlyr checkout:

```sh
git clone https://github.com/rockchip-linux/rkdeveloptool.git .local/references/rkdeveloptool
git -C .local/references/rkdeveloptool checkout --detach 304f073752fd25c854e1bcf05d8e7f925b1f4e14
python3 tools/recovery/patch_rkdeveloptool.py .local/references/rkdeveloptool
cd .local/references/rkdeveloptool && autoreconf -fi && ./configure && make -j"$(nproc)"
export PATH="$PWD:$PATH"
```

This builds `rkdeveloptool`. Either prefix recovery commands with `sudo` or add a one-time udev rule for maskrom device `2207:262d`:

```sh
echo 'SUBSYSTEM=="usb", ATTR{idVendor}=="2207", ATTR{idProduct}=="262d", MODE="0666"' | sudo tee /etc/udev/rules.d/99-snowsky-echo-maskrom.rules
sudo udevadm control --reload-rules && sudo udevadm trigger
```

### Other computers

These steps are from Podium's recovery document. This project has not tried them. They build the same patched source under its upstream name, `rkdeveloptool`; use that name in the commands below.

Windows: install [MSYS2](https://www.msys2.org) with the CLANG64 packages `mingw-w64-clang-x86_64-{clang,compiler-rt,autotools,libusb}` and `git`. Then, in an MSYS2 CLANG64 shell, from the `firmware` folder:

```sh
mkdir -p external && cd external
git clone https://github.com/rockchip-linux/rkdeveloptool.git
cd rkdeveloptool
git checkout 304f073752fd25c854e1bcf05d8e7f925b1f4e14
python ../../../tools/recovery/patch_rkdeveloptool.py .
autoreconf -fi
mkdir -p build-clang64 && cd build-clang64
../configure --prefix=/clang64
make AM_CPPFLAGS='-Wall -Wextra -Wreturn-type -fno-strict-aliasing -D_FILE_OFFSET_BITS=64 -D_LARGE_FILE $(LIBUSB1_CFLAGS)'
./rkdeveloptool -v
```

The `make` line drops upstream's `-Werror`. The tool needs `C:\msys64\clang64\bin` on the PATH when it runs.

macOS with autotools instead of CMake:

```sh
brew install libusb automake autoconf pkgconf
mkdir -p external && cd external
git clone https://github.com/rockchip-linux/rkdeveloptool.git
cd rkdeveloptool
git checkout 304f073752fd25c854e1bcf05d8e7f925b1f4e14
python3 ../../../tools/recovery/patch_rkdeveloptool.py .
./autogen.sh && ./configure && make CXXFLAGS="-g -O2 -Wno-vla-cxx-extension"
./rkdeveloptool -v
```

## 2. Enter maskrom

1. Unplug USB. Press the **RST** hole with the paperclip so the player is fully off. Don't use the Power button.
2. Hold **every button except Power**: ▶‖, ≡, ↩ and the volume rocker.
3. Still holding, plug the USB cable in. Let go after 2–3 seconds.
4. The screen stays completely black. That's expected.

### Windows only: bind maskrom to WinUSB (once per computer)

From Podium's recovery document; not tried by this project.

1. With the player in maskrom, Windows lists `USB\VID_2207&PID_262D` with no driver.
2. Run [Zadig](https://github.com/pbatard/libwdi/releases) (signed by Akeo Consulting) and allow the admin prompt.
3. Options → List All Devices. Pick the entry whose USB ID reads `2207` `262D` (it shows as "Unknown Device #1"). Check both numbers: replacing another device's driver breaks that device.
4. Set the target to WinUSB and click Install Driver.

Only maskrom mode uses this ID, so the player's normal USB drives are unaffected.

## 3. Check the connection

```sh
rkdeveloptool-echo ld
rkdeveloptool-echo td
```

Wait two seconds after `ld` lists the device before running `td`. Continue only if `ld` shows `Maskrom` and `td` says `Test Device OK.`

If the player still holds firmware you may want back, read the first 80 MiB (both firmware slots) twice, compare, and keep the file:

```sh
rkdeveloptool-echo rl 0 163840 backup-a.bin
rkdeveloptool-echo rl 0 163840 backup-b.bin
cmp backup-a.bin backup-b.bin
```

## 4. Write FiiO's firmware

FiiO's image goes into both firmware slots, Slot 2 first (sector `81920`, 40 MiB into storage) and then Slot 1 (sector `0`), whole and unchanged. Every write is read back and compared byte-for-byte before the next step.

Command and argument summary:

- `wl <start> <file>` writes `<file>` to the ECHO starting at 512-byte sector `<start>` (`81920` = Slot 2, `0` = Slot 1).
- `rl <start> <sectors> <file>` reads `<sectors>` × 512 bytes back into `<file>`.
- Because each FiiO image ends with a 4-byte CRC trailer past a whole MiB boundary, the last 512-byte sector holds 4 image bytes and 508 trailing bytes. Compare only the exact image byte length (`head -c <bytes> … | cmp - <image>` on macOS/Linux, or PowerShell's `ComputeHash(…, 0, <bytes>)`).
- `rd` restarts the ECHO out of maskrom into the firmware you wrote.

1. Check the image's exact byte size and SHA-256 before writing:
   - **V3.0.0 (`ECHOV300.IMG`):** `38,797,316` bytes (`75,777` sectors), SHA-256 `823d03d566c881ecc0b6ee68cd595763020300726738a63463ab342f72919cb0`.
   - **V2.0.0 (`ECHOV200.IMG`):** `39,845,892` bytes (`77,825` sectors), SHA-256 `c6a3b6c86b141c0a428771f8a611fbd44cc12d561acb033a98640b0bf24f8d57`.

2. Write Slot 2, read it back, and compare the image's exact bytes. Go on only if `cmp` prints nothing (or PowerShell prints `True`):

   **macOS / Linux — V3.0.0 (`ECHOV300.IMG`)** (use `rkdeveloptool` instead of `rkdeveloptool-echo` on Linux):

   ```sh
   rkdeveloptool-echo wl 81920 ECHOV300.IMG
   rkdeveloptool-echo rl 81920 75777 readback2.bin
   head -c 38797316 readback2.bin | cmp - ECHOV300.IMG
   ```

   **macOS / Linux — V2.0.0 (`ECHOV200.IMG`):**

   ```sh
   rkdeveloptool-echo wl 81920 ECHOV200.IMG
   rkdeveloptool-echo rl 81920 77825 readback2.bin
   head -c 39845892 readback2.bin | cmp - ECHOV200.IMG
   ```

   **Windows PowerShell — V3.0.0 (`ECHOV300.IMG`)** (for V2.0.0 replace `ECHOV300.IMG`, `75777`, and `38797316` with `ECHOV200.IMG`, `77825`, and `39845892`):

   ```powershell
   rkdeveloptool.exe wl 81920 ECHOV300.IMG
   rkdeveloptool.exe rl 81920 75777 readback2.bin
   $rb2 = ([BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([IO.File]::ReadAllBytes("readback2.bin"), 0, 38797316)) -replace '-','')
   $rb2 -eq (Get-FileHash -Algorithm SHA256 ECHOV300.IMG).Hash
   ```

3. Write Slot 1 the same way:

   **macOS / Linux — V3.0.0 (`ECHOV300.IMG`):**

   ```sh
   rkdeveloptool-echo wl 0 ECHOV300.IMG
   rkdeveloptool-echo rl 0 75777 readback1.bin
   head -c 38797316 readback1.bin | cmp - ECHOV300.IMG
   ```

   **macOS / Linux — V2.0.0 (`ECHOV200.IMG`):**

   ```sh
   rkdeveloptool-echo wl 0 ECHOV200.IMG
   rkdeveloptool-echo rl 0 77825 readback1.bin
   head -c 39845892 readback1.bin | cmp - ECHOV200.IMG
   ```

   **Windows PowerShell — V3.0.0 (`ECHOV300.IMG`):**

   ```powershell
   rkdeveloptool.exe wl 0 ECHOV300.IMG
   rkdeveloptool.exe rl 0 75777 readback1.bin
   $rb1 = ([BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([IO.File]::ReadAllBytes("readback1.bin"), 0, 38797316)) -replace '-','')
   $rb1 -eq (Get-FileHash -Algorithm SHA256 ECHOV300.IMG).Hash
   ```

4. Restart the player:

   ```sh
   rkdeveloptool-echo rd
   ```

   `rd` prints `Reset Device OK.`

5. The player starts FiiO's firmware. If it stays black, unplug USB, press RST, then press Power. Settings → About should show the version you wrote.

`wl` writes the image in small transfers and prints progress up to 100%. Don't unplug, and don't let the computer sleep, until it finishes.

Podium's recovery document writes the image once, with `wl 0 ECHOV200.IMG` and no read-back, and reports that this brought FiiO's V2.0.0 back on its author's ECHO. This project has not tried the single write.

Before you write, make sure no `ECHOVnnn.IMG`, `ECHOECHO.IMG` or `GNARLYR.IMG` file is left at the top level of internal storage if you can still see the drive. FiiO's firmware installs a file with one of its own names at its first start, and that would put the old image straight back.

## Rules

- Never run `db`: Podium's document says it fails on this boot ROM and can wedge USB. Never write anything except a whole FiiO image or the slot file of [`device-install.md`](device-install.md): no `ul`, `ef`, `wlx`, unpacked parts or RKAF tools.
- Never write outside the two firmware slots. The only write addresses in these documents are sector 81920 and sector 0.
- If a command fails or hangs (more than about a minute with no progress), the session is wedged. Press Ctrl+C, unplug, press RST, enter maskrom again and start over from `ld`.
- If `wl` fails twice the same way, try another USB port, cable or computer.
- A failed `wl` can leave the player unable to start until a later `wl` succeeds.

## If it goes wrong

| Symptom | Try |
|---|---|
| Nothing with `2207:262d` appears | Repeat step 2. Use a data cable and a port directly on the computer. |
| `ld` says `Loader`, not `Maskrom` | The patch didn't apply. Rebuild the tool. |
| `ld` lists nothing on Windows | Bind the device to WinUSB with Zadig (step 2). |
| `td` hangs or times out | Unplug, press RST, and start again. On Linux, disable USB autosuspend first. |
| A read-back differs | Write that slot again and compare again. Don't run `rd` until both slots compare equal. |
| The player won't start after `rd` | Press RST, wait 10 s, then press Power. |
