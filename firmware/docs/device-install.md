# Installing Gnarlyr

Back up internal storage, charge the battery, and confirm the [recovery route for your player](device-recovery.md#choose-your-player) before installing. For the owner's player, follow the [device approval rules](../../AGENTS.md).

| Player | First install and updates |
|---|---|
| **Snowsky ECHO (full-size)** | **1.0.x Stable.** Follow the file-copy instructions below. MaskROM steps on this page apply only to ECHO. |
| **Snowsky ECHO MINI (512 MB)** | **1.1.0-alpha Preview.** See [echo-mini-512.md](echo-mini-512.md) for the `MINIV898.IMG` stock-facing build target, hardware checks, and `MINIV400.IMG` rollback. |
| **Snowsky ECHO MINI (8 GB)** | **1.1.0-alpha Preview.** `GNRM8GB.IMG` is an offline/emulator image ([echo-mini-unicorn.md](echo-mini-unicorn.md)). Stock `HIFIEC` first install is unverified. |
| **Fosi Audio DAP Neo** | **1.1.0-alpha Preview.** [fosi-dap-neo.md](fosi-dap-neo.md#build-and-verify) builds `GNRNEO.IMG` for Gnarlyr updates and accepts official `DP3_V162.IMG` for stock rollback. The planned `DP3_V898.IMG` first-install alias still needs CMake wiring, and low-level MaskROM recovery awaits physical verification. |

Everything below applies to the **full-size Snowsky ECHO** only.

## First install: copy one file

From FiiO stock firmware (V2.0.0 or V3.0.0):

1. Download `ECHOECHO.img` from [GitHub Releases](https://github.com/0xdoublesharp/gnarlyr/releases) and verify its SHA-256 against `SHA256SUMS`. For a source build, run `python3 tools/firmware.py build --preset release`, copy `firmware/build/release/GNARLYR.IMG` as `ECHOECHO.img`, and verify both hashes match.
2. Connect the ECHO over USB storage and copy `ECHOECHO.img` to the root of internal storage, outside all folders. Keep the filename `ECHOECHO.img`.
3. Safely eject both player drives, unplug USB, and fully power off and back on with **Power**. Leave the player powered while it updates.
4. Wait for Gnarlyr to boot, check **Settings → About**, and let the first library scan finish before reconnecting USB.

After first install, you can manage music, settings, language packs, and updates through [Gnarlyr Companion](https://gnarlyr.com/companion.html) (including **Find my Echo** and verified in-app eject on macOS) or by standard USB file copy.

### From Podium or other custom firmware

Return to FiiO V2.0.0 first. Podium's updater accepts only `PODIUM`-branded images and FiiO's unchanged `ECHOV200.IMG` (39,845,892 bytes), rejecting `ECHOECHO.img`.

1. Download [ECHO V2.0.0.zip](https://fiio-firmware.fiio.net/ECHO/ECHO%20V2.0.0.zip) and copy `ECHOV200.IMG` alone to the root of internal storage (remove any other `.IMG` files).
2. Eject while keeping USB connected until the player reports `FiiO firmware installed`, then unplug and power-cycle.
3. Install Gnarlyr using the steps above. Music stays intact; Podium settings do not carry over.

### Briefly shows Updating, then returns to FiiO

FiiO's FAT32 updater can fail its header check if `ECHOECHO.img` is fragmented on internal storage. On macOS, use the helper below to allocate a contiguous copy, verify the checksum after remounting, and eject both drives:

```sh
python3 tools/echo_debug.py first-install /path/to/ECHOECHO.img
```

Run from the checkout with the stock ECHO in USB storage mode and no other pending `.IMG` file on internal storage. When it prints `ready_for_restart`, unplug USB and power-cycle normally. If contiguous allocation fails, free some internal space and retry. (Gnarlyr Companion uses the same contiguous-copy method.)

### Why this name

- FiiO's updater checks `ECHOECHO.IMG` at the root of internal storage before `ECHOV100.IMG`–`ECHOV498.IMG`, so `ECHOECHO.img` always takes priority without claiming a FiiO version number.
- FiiO's installer checks the `RKnanoFW` signature (`0x1F8`) and trailing 512-byte header copy (`0x1F4`), then writes the 5 MiB slot (`0x500000` bytes) to Slot 2 (sector `81920`) and Slot 1 (sector `0`).
- Release `ECHOECHO.img` and `GNARLYR.IMG` are byte-identical. Gnarlyr's own updater identifies images by contents rather than filename.
- Note that FiiO deletes the update file on failure as well as success, and its screen stays on "USB connected" after macOS ejects; unplugging USB starts the update.

## Later updates: Gnarlyr's own updater

1. Connect the player, choose **Connect to computer**, and copy the new `GNARLYR.IMG` (or `ECHOECHO.img`) to the root of internal storage. On macOS:
   ```sh
   cp -X firmware/build/release/GNARLYR.IMG /Volumes/<internal drive>/
   rm -f /Volumes/<internal drive>/._GNARLYR.IMG
   shasum -a 256 firmware/build/release/GNARLYR.IMG /Volumes/<internal drive>/GNARLYR.IMG
   ```
2. Eject both drives. Gnarlyr shows `Checking GNARLYR.IMG`, `Installing update`, and `Update installed`.
3. Unplug USB, hold **Power** for 2 seconds to shut down, then hold **Power** again to boot the new build.
4. Connect USB once more, write any small file to internal storage, and eject both drives. Gnarlyr shows `Saving this version as the backup` and promotes the build into Slot 2 (with `tools/echo_debug.py install --restart`, a follow-up `set-time` or `run` command satisfies this step).

Updater behavior:

- Scans `GNARLYR.IMG`, then `ECHOECHO.IMG`, then `ECHOV498.IMG` down to `ECHOV100.IMG`, classifying files strictly by contents.
- Accepts only `GNARLYR`-branded images and official FiiO ECHO V3.0.0 (`38,797,316` bytes) or V2.0.0 (`39,845,892` bytes); rejects Podium, EchoPod, ECHO MINI, and all other images.
- Verifies shape, rows, entry vector, header copy, and CRC before flashing, reads back every written chunk, and deletes the file after install, rejection, or if that exact image is already in Slot 1.

### The trial

Gnarlyr writes updates to Slot 1 only, keeping your last confirmed build in Slot 2 until a USB session completes a clean write to internal storage and ejects all drives while the cable remains connected. Trial state is tracked in `/.gnarlyr/trial.bin` (do not edit).

- **Counting attempts:** Every boot and every USB session increments the trial counter. A boot clears its attempt once the screen lights with text loaded and either runs for 20 seconds or shuts down cleanly; a USB session returns its attempt on clean eject. Dark boots, low-battery cutoffs, watchdog faults, missing language/extension modules, and 10-second forced restarts keep their attempt count.
- **Automatic rollback:** On the third unconfirmed attempt, the next boot (with ≥ 20% battery or USB power) copies Slot 2 back into Slot 1 before drawing anything, restarts, and displays `Update rolled back`. Holding **Power** for 10 seconds to restart a stuck build counts as an attempt, allowing three retries to roll back without MaskROM.
- **Diagnostics:** After rollback, `/.gnarlyr/trial_diag.bin` preserves the failed build's USB and eMMC snapshot (use a 10-second warm restart rather than a power cut to preserve storage-fault snapshots; layout in [architecture.md](architecture.md)).
- **Replacing a trial:** Installing another update during a trial replaces Slot 1 while keeping Slot 2 intact. Builds that crash before the startup trial check still require MaskROM.

### Both slots at once (developer option)

To bypass the trial and flash both slots immediately, place `BOTHSLOT.REQ` starting with `BOTH SLOTS` at the root of internal storage (`printf 'BOTH SLOTS\n' > /Volumes/<internal drive>/BOTHSLOT.REQ`). Gnarlyr deletes the file after flashing. FiiO stock images and updates when Slot 2 is invalid also take the both-slot path, writing the unused/invalid slot first and reading back every chunk.

> [!WARNING]
> If the confirming copy into Slot 2 at the end of a trial is interrupted, Slot 2 is temporarily invalid. Finish a confirming USB session (connect, write a file, eject) before installing another update so Slot 1 is never overwritten without a backup.

### First install of a build with trial updates

An older build without trial support flashes both slots when upgrading. Verify the upgrade in the emulator first (`firmware/tools/prove_upgrade.py --old <installed> --new <candidate>`) and keep MaskROM ready.

## Going back to FiiO's firmware

Copy official `ECHOV300.IMG` (`38,797,316` bytes, fw size `0x024CC000`, [V3.0.0 zip](https://fiio-firmware.fiio.net/ECHO/ECHO%20V3.0.0.zip)) or `ECHOV200.IMG` (`39,845,892` bytes, fw size `0x025CC000`, [V2.0.0 zip](https://fiio-firmware.fiio.net/ECHO/ECHO%20V2.0.0.zip)) unchanged to the root of internal storage with no `GNARLYR.IMG` or `ECHOECHO.IMG` present, then eject both drives. Gnarlyr verifies the size and header, flashes both slots (Slot 2 at sector `81920`, then Slot 1 at sector `0`), and shows `FiiO firmware installed`. Unplug, remove the microSD card, and power-cycle.

For ECHO MINI or DAP Neo rollback, use the [recovery selector](device-recovery.md#choose-your-player).

## Recovery: install through MaskROM

**Full-size Snowsky ECHO only.** Use this when the ECHO will not start or mount USB storage.

1. Build the image and cut the 5 MiB (`0x500000` bytes / `10,240` sectors) slot payload in a work folder outside the repository:
   ```sh
   python3 tools/firmware.py build --preset release
   head -c 5242880 firmware/build/release/GNARLYR.IMG > slot.bin
   shasum -a 256 slot.bin
   ```
   (Use `--preset device` for developer rows in **Settings → About**.)
2. Follow [device-recovery.md](device-recovery.md#snowsky-echo-full-size-only) to build `rkdeveloptool-echo`, enter MaskROM, verify `ld`/`td`, verify `RKnanoFW` at sectors `0` and `81920`, back up the first 80 MiB (`163840` sectors), and write `slot.bin` with read-back verification (`10240` sectors) to **Slot 2 (`81920`)**, then **Slot 1 (`0`)**, followed by `rkdeveloptool-echo rd`.

## What to check after an install

- **Start-up:** Splash and Home read `Gnarlyr`, listing **Music**, **Mixtapes**, **Recap**, **USB mode**, **Clock**, and **Settings** (with **Now Playing** above and **Up Next** below Mixtapes once a track is loaded).
- **Version:** **Settings → About → Firmware** matches the built version and commit.
- **Controls & power:** Buttons match [user-guide.md](user-guide.md#buttons); tapping Power toggles the screen, and holding Power for 2 s shuts down (or enters the charge screen on USB).
- **USB & storage:** Connecting USB shows **Computer found** and mounts both drives. Internal storage holds `/.gnarlyr/settings.bin` and `eq_slots.bin`; inserting a card creates `/.gnarlyr/` (`library.db`, `covers.bin`, `build.tmp`, and save files).
- **Audio:** Test 3.5 mm output at low volume first, then check open items in [known-issues.md](known-issues.md).

## If something goes wrong

| Symptom | Next step |
|---|---|
| Black screen, USB drives mount | Copy a working image via the updater |
| Black screen, no USB drives | Recover via [ECHO MaskROM](device-recovery.md#snowsky-echo-full-size-only) |
| `Update not installed` | Invalid image for this player; verify checksum or rebuild and recopy |
| `Update failed` | Recopy the image and retry before powering off |
| `USB missing: reinstall update` | USB module missing from both slots; reinstall via MaskROM |
| `Update rolled back` | Trial build did not confirm; fix the build and recopy |
| Stuck during a trial | Hold **Power** for 10 s; three restarts roll back automatically |
| Boots normally, no USB drives | Plug into computer and hold **Power + Vol+** for 3 s to enter MaskROM ([device-recovery.md](device-recovery.md#snowsky-echo-full-size-only)) |
| `STALL` or `FAULT` screen | Record the displayed values, then hold **Power** for 2 s |
