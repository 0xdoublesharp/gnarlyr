# Installing Gnarlyr

Back up internal storage and charge the battery, then follow the steps for your player. For the owner's player, follow the [device approval rules](../../AGENTS.md).

| Player | Install summary |
|---|---|
| **[Snowsky ECHO](#snowsky-echo)** | File-copy first install (`ECHOECHO.img`), trial updates (`GNARLYR.IMG`), stock return, and MaskROM recovery. |
| **[Snowsky ECHO MINI (512 MB)](#snowsky-echo-mini-512-mb)** | File-copy install (`MINIV898.IMG`) and updates (`GNRM512.IMG`); accepts `MINIV510.IMG`, `MINIV500.IMG` or `MINIV400.IMG` for stock rollback. |
| **[Snowsky ECHO MINI (8 GB)](#snowsky-echo-mini-8-gb)** | Use `HIFIEC89.IMG` from FiiO firmware and `GNRM8GB.IMG` for updates. |
| **[Fosi Audio DAP Neo](#fosi-audio-dap-neo)** | Use `DP3_V598.IMG` from Fosi firmware and `GNRNEO.IMG` for updates. |

## Snowsky ECHO

### Before you start

- Back up everything on internal storage (`ECHO`) and charge the battery.
- On custom firmware, check the [switching instructions](#from-podium-or-other-custom-firmware) first.

<a id="first-install-copy-one-file"></a>

### First install

From FiiO stock firmware (V2.0.0, V3.0.0 or V3.1.0):

1. Download `ECHOECHO.img` from [GitHub Releases](https://github.com/0xdoublesharp/gnarlyr/releases) and verify its SHA-256 against `SHA256SUMS`. For a source build, run `python3 tools/firmware.py build --preset release`, copy `firmware/build/release/GNARLYR.IMG` as `ECHOECHO.img`, and verify both hashes match.
2. Connect the ECHO over USB storage and copy `ECHOECHO.img` to the root of internal storage, outside all folders. Keep the filename `ECHOECHO.img`.
3. Safely eject both player drives, unplug USB, and fully power off and back on with **Power**. Leave the player powered while it updates.
4. Wait for Gnarlyr to boot, check **Settings → About**, and let the first library scan finish before reconnecting USB.

After first install, you can manage music, settings, language packs, and updates with the [desktop app](https://gnarlyr.com/companion.html#desktop-install) or by standard USB file copy. In Gnarlyr Deck 1.1, use **Find my player**. On macOS you can eject from the app.

#### From Podium or other custom firmware

[Podium 4.6.5 and later](https://podium-echo.online/changelog) accept Gnarlyr directly on the full-size ECHO. Copy `ECHOECHO.img` as the only update image in the root of internal storage, eject both drives and leave USB connected until the update finishes. Podium settings do not carry over.

For older or unknown Podium versions, return to FiiO V2.0.0 first. For other custom firmware, follow its own return-to-stock instructions.

1. Download [ECHO V2.0.0.zip](https://fiio-firmware.fiio.net/ECHO/ECHO%20V2.0.0.zip) and copy `ECHOV200.IMG` alone to the root of internal storage (remove any other `.IMG` files).
2. Eject while keeping USB connected until the player reports `FiiO firmware installed`, then unplug and power-cycle.
3. Install Gnarlyr using the steps above. Music stays intact; Podium settings do not carry over.

#### Briefly shows Updating, then returns to FiiO

FiiO's FAT32 updater can fail its header check if `ECHOECHO.img` is fragmented on internal storage. On macOS, use the helper below to allocate a contiguous copy, verify the checksum after remounting, and eject both drives:

```sh
python3 tools/echo_debug.py first-install /path/to/ECHOECHO.img
```

Run from the checkout with the stock ECHO in USB storage mode and no other pending `.IMG` file on internal storage. When it prints `ready_for_restart`, unplug USB and power-cycle normally. If contiguous allocation fails, free some internal space and retry. The desktop app uses the same contiguous-copy method.

#### Why this name

- FiiO's updater checks `ECHOECHO.IMG` at the root of internal storage before the numbered files (`ECHOV100.IMG` to `ECHOV498.IMG`, or to `ECHOV998.IMG` since V3.1.0), so `ECHOECHO.img` always takes priority without claiming a FiiO version number.
- FiiO's installer checks the `RKnanoFW` signature (`0x1F8`) and trailing 512-byte header copy (`0x1F4`), then writes the 5 MiB slot (`0x500000` bytes) to Slot 2 (sector `81920`) and Slot 1 (sector `0`).
- Release `ECHOECHO.img` and `GNARLYR.IMG` are byte-identical. Gnarlyr's own updater identifies images by contents rather than filename.
- FiiO deletes the update file on failure as well as success, and its screen stays on "USB connected" after macOS ejects; unplugging USB starts the update.

### Updates

1. Connect the player, choose **Connect to computer**, and copy the new `GNARLYR.IMG` (or `ECHOECHO.img`) to the root of internal storage (`Gnarlyr`). On macOS:
   ```sh
   cp -X firmware/build/release/GNARLYR.IMG /Volumes/<internal drive>/
   rm -f /Volumes/<internal drive>/._GNARLYR.IMG
   shasum -a 256 firmware/build/release/GNARLYR.IMG /Volumes/<internal drive>/GNARLYR.IMG
   ```
2. Eject both drives. Gnarlyr shows `Checking GNARLYR.IMG`, `Installing update`, and `Update installed` (with a rotating 3D wireframe icosahedron in 1.1).
3. Unplug USB, hold **Power** for 2 seconds to shut down, then hold **Power** again to boot the new build.
4. Connect USB once more, write any small file to internal storage, and eject both drives. Gnarlyr shows `Saving this version as the backup` (also animated with the wireframe icosahedron in 1.1) and promotes the build into Slot 2 (with `tools/echo_debug.py install --restart`, a follow-up `set-time` or `run` command satisfies this step).

Updater behavior:

- Scans `GNARLYR.IMG`, then `ECHOECHO.IMG`, then `ECHOV998.IMG` down to `ECHOV100.IMG`, classifying files strictly by contents.
- Accepts only `GNARLYR`-branded images, Podium images branded exactly `PODIUM` (see [Switching to Podium](#switching-to-podium)), and official FiiO ECHO V3.1.0 or V3.0.0 (`38,797,316` bytes) and V2.0.0 (`39,845,892` bytes); rejects EchoPod, RECHO, other `PODIUM` look-alikes, ECHO MINI, DAP Neo, and all other images.
- Verifies shape, rows, entry vector, header copy, and CRC before flashing, reads back every written chunk, and deletes the file after install, rejection, or if that exact image is already in Slot 1.

#### The trial

Gnarlyr writes updates to Slot 1 only, keeping your last confirmed build in Slot 2 until a USB session completes a clean write to internal storage and ejects all drives while the cable remains connected. Trial state is tracked in `/.gnarlyr/trial.bin` (do not edit).

- **Counting attempts:** Every boot and every USB session increments the trial counter. A boot clears its attempt once the screen lights with text loaded and either runs for 20 seconds or shuts down cleanly; a USB session returns its attempt on clean eject. Dark boots, low-battery cutoffs, watchdog faults, missing language/extension modules, and 10-second forced restarts keep their attempt count.
- **Automatic rollback:** On the third unconfirmed attempt, the next boot (with ≥ 20% battery or USB power) copies Slot 2 back into Slot 1 before drawing anything, restarts, and displays `Update rolled back`. Holding **Power** for 10 seconds to restart a stuck build counts as an attempt, allowing three retries to roll back without MaskROM.
- **Diagnostics:** After rollback, `/.gnarlyr/trial_diag.bin` preserves the failed build's USB and eMMC snapshot (use a 10-second warm restart rather than a power cut to preserve storage-fault snapshots; layout in [architecture.md](architecture.md)).
- **Replacing a trial:** Installing another update during a trial replaces Slot 1 while keeping Slot 2 intact. Builds that crash before the startup trial check still require MaskROM.

#### Both slots at once (developer option)

To bypass the trial and flash both slots immediately, place `BOTHSLOT.REQ` starting with `BOTH SLOTS` at the root of internal storage (`printf 'BOTH SLOTS\n' > /Volumes/<internal drive>/BOTHSLOT.REQ`). Gnarlyr deletes the file after flashing. FiiO stock images and updates when Slot 2 is invalid also take the both-slot path, writing the unused/invalid slot first and reading back every chunk.

> [!WARNING]
> If the confirming copy into Slot 2 at the end of a trial is interrupted, Slot 2 is temporarily invalid. Reconnect over USB, write a small file to internal storage, safely eject every drive and wait for the backup to finish before installing another update so Slot 1 is never overwritten without a backup.

#### First install of a build with trial updates

An older build without trial support flashes both slots when upgrading. Verify the upgrade in the emulator first (`firmware/tools/prove_upgrade.py --old <installed> --new <candidate>`) and keep MaskROM ready.

<a id="going-back-to-fiios-firmware"></a>

### Return to stock

Copy official `ECHOV310.IMG` ([V3.1.0 zip](https://fiio-firmware.fiio.net/ECHO/ECHO%20V3.1.0.zip)) or `ECHOV300.IMG` ([V3.0.0 zip](https://fiio-firmware.fiio.net/ECHO/ECHO%20V3.0.0.zip)), both `38,797,316` bytes with fw size `0x024CC000`, or `ECHOV200.IMG` (`39,845,892` bytes, fw size `0x025CC000`, [V2.0.0 zip](https://fiio-firmware.fiio.net/ECHO/ECHO%20V2.0.0.zip)) unchanged to the root of internal storage with no `GNARLYR.IMG` or `ECHOECHO.IMG` present, then eject both drives. Gnarlyr verifies the size and header, flashes both slots (Slot 2 at sector `81920`, then Slot 1 at sector `0`), and shows `FiiO firmware installed`. Unplug, remove the microSD card, and power-cycle.

<a id="switching-to-podium"></a>

### Switching to Podium

Copy a Podium image, branded exactly `PODIUM`, to the root of internal storage and eject both drives. Gnarlyr checks the shape, header copy, entry vector, and CRC like any update, flashes both slots (Slot 2, then Slot 1) with no trial, shows `Update installed`, and deletes the file. Unplug and power-cycle to boot Podium. Only the full-size ECHO accepts a Podium image; every other player refuses it.

To switch back, [check the installed Podium version](#from-podium-or-other-custom-firmware). About 108 MB of Gnarlyr user files stay on internal storage while Podium runs.

## Snowsky ECHO MINI (512 MB)

### Before you start

- Confirm your player is the **512 MB SD NAND** model (not the 8 GB eMMC model), back up internal storage (`ECHO MINI`), and charge the battery.
- Review [echo-mini-512.md](echo-mini-512.md) and [ECHO MINI (512 MB) recovery](device-recovery.md#snowsky-echo-mini-512-mb). Do **not** run full-size ECHO MaskROM commands on an ECHO MINI.

### First install

1. Build the stock-facing image target (`python3 tools/firmware.py build --preset mini-512-release --target echo_mini_stock_image`) to produce `MINIV898.IMG`, byte-identical to `GNRM512.IMG`, and verify its SHA-256.
2. Copy `MINIV898.IMG` to the root of internal storage (`ECHO MINI`) with no other `.IMG` files present.
3. Safely eject both drives, unplug USB, and restart so FiiO's stock updater flashes the 5 MiB Gnarlyr image.

### Updates

Copy `GNRM512.IMG` (brand `GNRM512`) to the root of internal storage (`GNR MINI512`), verify its SHA-256, and safely eject both drives. Gnarlyr's 512 MB updater (`BOARD_UPDATER_PROFILE = 2`) checks `GNRM512.IMG`, `MINIV510.IMG`, `MINIV500.IMG` and `MINIV400.IMG` in that order, validates header, model, slot-fit, and CRC before writing, and deletes invalid images. Confirm the trial update on the next USB write and eject.

### Return to stock

Choose FiiO's `MINIV510.IMG` (5.1.0), `MINIV500.IMG` (5.0.0) or `MINIV400.IMG` (4.0.0). Check the [SHA-256 for your version](device-recovery.md#snowsky-echo-mini-512-mb). Remove `GNRM512.IMG` and any other update images from the root of internal storage, copy only the selected file there, and safely eject both drives. Never rename the 8 GB `HIFIEC` image. If the player does not boot or mount USB, see [recovery](device-recovery.md#snowsky-echo-mini-512-mb).

## Snowsky ECHO MINI (8 GB)

### Before you start

- Back up your files. To return to FiiO firmware later, use the [8 GB recovery steps](device-recovery.md#snowsky-echo-mini-8-gb).
- Confirm your player's storage size before downloading or building an image.
- Use the 8 GB files from the same release. Check the downloaded image against `SHA256SUMS`.

### First install

Delete any other `HIFIEC` image from the top level of `ECHO MINI` first, including a `HIFIEC90.IMG` left by another firmware. If one stays, the player may install it instead of Gnarlyr. Copy `HIFIEC89.IMG` there as the only update image. Eject the drives and wait for the update to finish.

### Updates

`BOARD_UPDATER_PROFILE = 3` accepts only `GNRM8GB.IMG` (brand `GNRM8GB`, internal drive label `GNR MINI8G`). Build and verify with `mini-8gb-device` and the Unicorn boot checks in [echo-mini-8gb.md](echo-mini-8gb.md#build--test).

### Return to stock

Back up your files, then follow [EchoPod's Rockusb steps](device-recovery.md#snowsky-echo-mini-8-gb), which can erase internal storage.

## Fosi Audio DAP Neo

### Before you start

- Back up internal storage (`DAP Sys`) and charge the battery.

### First install

1. Turn off the Neo, remove the microSD card and connect the player to your computer in USB storage mode.
2. In Gnarlyr Deck, choose **First-time setup** and follow the steps to copy, verify and eject. For a manual install, check `DP3_V598.IMG` against `SHA256SUMS` in the release. Copy it to the top level of `DAP Sys` as the only update image, verify the copy and eject the drive.
3. Unplug USB. If **Updating** appears, wait. Otherwise, hold the orange Power button to turn the Neo off, release it, wait a few seconds and hold Power again to start it.
4. Leave the Neo unplugged and do not press any buttons during **Updating**. If the player turns off when the update finishes, turn it on with Power alone. Once Gnarlyr starts, reconnect USB and choose **Connect to computer** to check the installed build. Put the card back with the player off.

### Updates

On a running DAP Neo Gnarlyr build, the updater (`BOARD_UPDATER_PROFILE = 4`) opens only `GNRNEO.IMG` and `DP3_V162.IMG`. Copy `GNRNEO.IMG` (5 MiB payload + 4-byte CRC, brand `GNRNEO`) to the root of internal storage (`GNR NEO`), verify its SHA-256, and safely eject both drives. See [fosi-dap-neo.md](fosi-dap-neo.md#build--test) for build and Unicorn verification commands.

### Return to stock

Remove any `GNRNEO.IMG`, copy official Fosi Audio `DP3_V162.IMG` (`13,631,492` bytes, SHA-256 `ff201296d01f485dc7379c2505b95c78451955d49a06e9e5418ce072fe877aa0`; [Fosi Audio support](https://support.fosiaudio.com/products/dapneo)) to the root of internal storage, and safely eject both drives. Gnarlyr validates header, repeated header (`0x00cb8000`), and CRC before flashing stock. For unresponsive units, see [device-recovery.md](device-recovery.md#fosi-audio-dap-neo).

## Recovery: install through MaskROM

**Full-size Snowsky ECHO only.** Use this when the ECHO will not start or mount USB storage.

1. Build the image and cut the 5 MiB (`0x500000` bytes / `10,240` sectors) slot payload in a work folder outside the repository:
   ```sh
   python3 tools/firmware.py build --preset release
   head -c 5242880 firmware/build/release/GNARLYR.IMG > slot.bin
   shasum -a 256 slot.bin
   ```
   (Use `--preset device` for developer rows in **Settings → About**.)
2. Follow [device-recovery.md](device-recovery.md#snowsky-echo) to build `rkdeveloptool-rknanod`, enter MaskROM, verify `ld`/`td`, verify `RKnanoFW` at sectors `0` and `81920`, back up the first 80 MiB (`163840` sectors), and write `slot.bin` with read-back verification (`10240` sectors) to **Slot 2 (`81920`)**, then **Slot 1 (`0`)**, followed by `rkdeveloptool-rknanod rd`.

## What to check after an install

- **Start-up:** Splash and Home read `Gnarlyr`, listing **Music**, **My Mixes**, **Recap**, **USB mode**, **Clock**, **Books**, and **Settings** (with **Now Playing** above and **Up Next** below My Mixes once a track is loaded).
- **Version:** **Settings → About → Firmware** matches the built version and commit.
- **Controls & power:** Buttons match [user-guide.md](user-guide.md#buttons) (or [DAP Neo wheel controls](fosi-dap-neo.md#controls--input)); tapping Power toggles the screen, and holding Power for 2 s shuts down (or enters the charge screen on USB).
- **USB & storage:** Connecting USB shows **Computer found** and mounts both drives. Internal storage holds `/.gnarlyr/settings.bin` and `eq_slots.bin`; inserting a card creates `/.gnarlyr/` (`library.db`, `covers.bin`, `build.tmp`, and save files).
- **Audio:** Start at low volume, then set your level.

## If something goes wrong

| Symptom | Next step |
|---|---|
| Black screen, USB drives mount | Copy a working image via the updater |
| Black screen, no USB drives | Recover via [device-recovery.md](device-recovery.md#choose-your-player) for your exact player |
| `Update not installed` | Invalid image for this player; verify checksum or rebuild and recopy |
| `Update failed` | Recopy the image and retry before powering off |
| `USB missing: reinstall update` | USB module missing from both slots; reinstall via MaskROM (ECHO) or player recovery |
| `Update rolled back` | Trial build did not confirm; fix the build and recopy |
| Stuck during a trial | Hold **Power** for 10 seconds to restart. After three failed attempts, the next boot with at least 20% battery or USB power restores the backup |
| Boots normally, no USB drives (ECHO) | Plug into computer and hold **Power + Vol+** for 3 s to enter MaskROM ([device-recovery.md](device-recovery.md#snowsky-echo)) |
| `STALL` or `FAULT` screen | Record the displayed values, then hold **Power** for 2 s |
