# Installing Gnarlyr

Choose the instructions for your player and confirm its [recovery route](device-recovery.md#choose-your-player) before installing. Charge the battery and back up internal storage. For the owner's player, follow the [device approval rules](../../AGENTS.md).

| Player | First install and updates |
|---|---|
| **Snowsky ECHO (full-size)** | Stable 1.0.x. Use the file-copy instructions below. The raw MaskROM steps on this page are ECHO-only. |
| **Snowsky ECHO MINI (512 MB)** | See the [512 MB developer target](echo-mini-512.md) for the `MINIV898.IMG` stock-facing build target, build-specific physical checks, and `MINIV400.IMG` stock rollback. |
| **Snowsky ECHO MINI (8 GB)** | `GNRM8GB.IMG` is an [offline and emulator test image](echo-mini-unicorn.md). FiiO's stock updater expects `HIFIEC` filenames. This checkout defines no stock-install alias, and first install from stock is unverified. |
| **Fosi Audio DAP Neo** | The [DAP Neo developer target](fosi-dap-neo.md#build-and-verify) builds `GNRNEO.IMG` for Gnarlyr-to-Gnarlyr updates and accepts official `DP3_V162.IMG` for stock rollback on a running player. The planned `DP3_V898.IMG` first-install alias still needs CMake wiring. **Gnarlyr's low-level MaskROM recovery has yet to be physically verified on hardware.** |

The remaining instructions apply only to the full-size Snowsky ECHO.

## First install: copy one file

From FiiO's firmware (2.0.0 or 3.0.0):

1. Download `ECHOECHO.img` from [Gnarlyr Releases](https://github.com/0xdoublesharp/gnarlyr/releases) and verify it against `SHA256SUMS` from the same release. For a source build, run `python3 tools/firmware.py build --preset release` from the repository root. Use `firmware/build/release/GNARLYR.IMG` as the source for the copy to `ECHOECHO.img`, then compare the SHA-256 of both files.
2. Connect the player, choose USB storage if asked, and copy `ECHOECHO.img` to the top level of its internal drive, outside any folders. Keep the downloaded filename.
3. Eject both player drives, unplug USB, and fully turn the player off and on with Power. Leave it powered while it updates.
4. Wait for Gnarlyr to start and check Settings → About. Let the first library scan finish before reconnecting USB.

After this first install, the companion app can copy music, change settings, load languages and prepare later firmware updates. Gnarlyr Companion offers **Find my Echo** to detect the player's drives and supports verified in-app eject on macOS. Manual drive selection and eject are also available. Ordinary USB copying also remains available.

### From Podium or other custom firmware

Go to FiiO's 2.0.0 first. Podium's updater (`updater_check` in Podium 4.5.9) accepts only images branded `PODIUM` and FiiO's 39,845,892-byte ECHO image; it deletes anything else it finds under an update name and shows "ECHOECHO.IMG isn't a valid image for this player". Podium's FAQ gives the same route ("Another custom firmware: go to FiiO's first"): copy FiiO's unchanged `ECHOV200.IMG` to the top level of internal storage with no other image there, eject with the cable in, wait for "FiiO firmware installed", then unplug and switch off and on. Then install Gnarlyr as above. This project has not tried the route from Podium on a player; it follows Podium's source and FAQ. Podium's settings are not carried over.

### Briefly shows Updating, then returns to FiiO

Use a fresh copy of the image. On macOS, the helper below makes the copy in one contiguous allocation, checks its checksum before and after remounting, and ejects both drives:

```sh
python3 tools/echo_debug.py first-install /path/to/ECHOECHO.img
```

Run it from a source checkout with the stock full-size ECHO connected in USB storage mode. Remove any other pending update image first. When it reports `ready_for_restart`, unplug and fully power off/on normally. If contiguous allocation fails, free some space and try again. The helper preserves other files and does not format storage. It is optional; the normal installation needs only the downloaded image.

### Why this name

FiiO's 2.0.0 looks for `ECHOECHO.IMG` at the top level of internal storage first, at every start (`0x0307ec4e`; 3.0.0 does the same at `0x0307ef1e`, opening it at `0x0307ef7a`). Only when it is absent does it try `ECHOV100.IMG` to `ECHOV498.IMG`, where the highest number present wins. `ECHOECHO.IMG` is therefore always the file it takes, whatever other `ECHOVnnn.IMG` files are on the drive, and the name claims no FiiO version number.

The filename is fixed by FiiO's updater. `ECHOECHO.img` works on the player's case-insensitive filesystem; `ECHO2GNAR.img` is not a recognized update name. Release downloads keep `ECHOECHO.img` so users can copy them directly.

FiiO's installer (module 8, `0x0307f79c`; in 3.0.0 the same code at `0x0307fa6c`) checks two things: `RKnanoFW` at offset `0x1F8`, and a copy of the first 512 bytes at the offset in the fw-size word (`0x1F4`). It checks no CRC, brand, version or model. It then copies `(fw size + 0x104000)` rounded down to a whole MiB into slot 2, header sector last, and copies slot 2 into slot 1 the same way. For a Gnarlyr image that is exactly the first `0x500000` bytes, the same 5 MiB slot contents and the same slots (sector 81920, then sector 0) that maskrom writes. The image header is laid out like Podium's, which installs the same way. `firmware/tools/tests/test_make_image.py` checks these properties on every build.

The release's `ECHOECHO.img` and `GNARLYR.IMG` are the same file. Gnarlyr's own updater reads both names and tells its own images from FiiO's by their contents, so either name works for a later update.

FiiO's FAT32 `FileOpen` (`0x03058fae`) leaves the file descriptor's contiguous-file flag at `+0x260` uninitialized (the exFAT branch sets it; the FAT32 branch does not). When bit 1 (`& 2`) is stale in RAM, `FileSeek(0x44C000)` (`0x03059786`) skips walking the FAT chain and computes `start_cluster + offset`, failing the header-copy comparison at `0x0307f894` on any fragmented file.

On macOS, UserFS `msdos` silently ignores `F_ALLOCATECONTIG` in `F_PREALLOCATE` and still scatters new files into low free holes while reporting success. Both `tools/echo_debug.py first-install` and Gnarlyr Companion avoid this by scanning the volume's highest occupied FAT32 cluster (`st_ino`), holding an open temporary `F_PREALLOCATE` pad file over the fragmented prefix (metadata-only, no data written), copying `ECHOECHO.img`, and checking post-close `lstat().st_ino` to verify that `ECHOECHO.img` landed strictly past every existing file before unlinking the pad and removing `._ECHOECHO.img`. FiiO deletes the update file after failures too, so a missing image alone does not confirm installation; check the running firmware. Note also that FiiO's screen stays on "USB connected" after macOS ejects both drives; unplugging USB exits USB mode and triggers the update.

## Later updates: Gnarlyr's own updater

File-copy updates have run on the owner's player, including the transition to the canonical `GNARLYR` identity. Builds with trial updates install the new build on trial, described next.

1. Connect the player. It shows "Computer found", and two drives appear: internal storage and the SD card.
2. Copy the new image to the top level of internal storage and check it. On macOS: `cp -X firmware/build/release/GNARLYR.IMG /Volumes/<internal drive>/`, then `rm -f /Volumes/<internal drive>/._GNARLYR.IMG` and `shasum -a 256` on both copies.
3. Eject both drives. The player shows "Checking GNARLYR.IMG", then "Installing update" with a percentage, then "Update installed".
4. Unplug and hold Power: the player turns off. Hold Power again to start the new build.
5. Connect again, write a file to internal storage (any small file; macOS often writes on its own, but not always), and eject both drives. The player shows "Saving this version as the backup" and copies the new build into slot 2. With `tools/echo_debug.py install --restart`, the next command that ejects (`set-time`, `run`) does this, since it writes the time file or the script first.

What the updater does:

- It reads `GNARLYR.IMG`, then `ECHOECHO.IMG`, then `ECHOV498.IMG` down to `ECHOV100.IMG`, and installs the first one it finds. It decides what a file is from its contents, never its name: a Gnarlyr image under `ECHOECHO.IMG` installs as a Gnarlyr update, on trial, and FiiO's image under any of these names installs as FiiO's firmware.
- It accepts only images with the `GNARLYR` brand and FiiO's own ECHO images: 3.0.0 (38,797,316 bytes) and 2.0.0 (39,845,892 bytes). It refuses Podium, EchoPod, ECHO MINI and every other image.
- It checks the image's shape, rows, entry vector, header copy and CRC before writing, and skips an image that is already in slot 1.
- It writes a Gnarlyr image into slot 1 only and reads every chunk back. Slot 2 keeps the build that was running, the known-good build.
- It deletes the file after a successful install, when the file is not a valid image and when it is already installed.

### The trial

The new build is on trial until a USB session with it ends with every drive ejected after the computer wrote to internal storage: at least one write finished with its sectors stored, and no write in the session failed or was refused, on either drive. Then it copies itself into slot 2 and the trial ends; the copy runs only while the cable is still in, so if the cable is pulled before the copy starts, the trial stays on until the next such session. It copies only when slot 1 holds a complete build (valid header and header copy) and the USB code that ran is slot 1's. When slot 1 is not complete, for example after an install into slot 1 was cut off by a power loss or a failed write, the player leaves slot 2 alone and ends the trial: the build in slot 2 keeps running, and the next update installs on trial as usual. A session in which macOS could only mount the drives read-only, or that wrote nothing, leaves the trial running; it counts as an attempt only if it ended without an eject. The record is `/.gnarlyr/trial.bin` on internal storage; leave it alone.

- Every start of the trial build counts one attempt, and every USB session counts one more as it starts. A session that ends with the drives ejected gives its attempt back once the start settles (20 s after lighting the screen, with its text loaded) or the player switches itself off after lighting the screen; a session that ends any other way (the cable pulled without ejecting, a hang or a restart) keeps it, and later sessions of that start add none. A start that lit the screen and after which the player runs for 20 s with its text loaded is not counted, and neither is a start that lit the screen with its text loaded and then ends with the player switching itself off (Power held for 2 s and let go, auto off, the sleep timer). A start that never lit the screen, however long it runs, a switch-off for a low battery, and Power held until the 10 s restart still count, so a build that runs without a picture is still rolled back. A start on an empty battery (below 3.4 V without a cable) shows the low-battery notice and switches off without counting or writing anything; so a build that wrongly reads its battery as empty is not rolled back on battery power, but it runs normally on a cable and can be updated over USB.
- A trial build that starts without its text (no language pack could be read) or without its extension module counts as failed at once: it restarts by itself, with no message and no key press, and the next start rolls back. If its storage stops working after the start was counted, it restarts by itself until the fourth start rolls back.
- A trial build that faults is restarted by the watchdog, and that start counts.
- At 3 attempts the next start copies slot 2 back into slot 1 before anything is drawn (the screen stays dark for some seconds), restarts, and the previous build says "Update rolled back". The record is removed only after that start's settings continuity pass, so after a start cut off before the pass, the next start runs the pass and shows the message. Below about a fifth of the charge (20 % on the battery gauge, about 3.66 V) without a cable the copy waits: that start shows the low-battery notice and switches off without writing anything, and the next start with 20 % or more, or with a cable, rolls back.
- While the trial build is stuck, for example in a USB session that never connects, holding Power for 10 s restarts the player. Three such tries roll the update back with no paperclip.
- The rollback is done by the firmware copying slot 2; it doesn't depend on how the boot ROM chooses a slot. A build that crashes before its start-up code reaches the trial check, or that can't read or write internal storage at the trial check, can't count its starts; that still needs maskrom.
- A new update installed during a trial replaces the trial build in slot 1; slot 2 is untouched.

After a rollback, the restored firmware keeps `/.gnarlyr/trial.bin` until the settings continuity pass succeeds. If that pass fails, the next boot retries it.

After a rollback, `/.gnarlyr/trial_diag.bin` on internal storage holds the failed build's last trial record with its USB and eMMC diagnostics; read it with `xxd` (layout: `docs/architecture.md`, Trial diagnostics). To keep the snapshot of a session that broke storage, restart the stuck build by holding Power for 10 s rather than letting the battery or a power cut end it: the snapshot survives a warm restart, not a power cut.

`docs/architecture.md` (Firmware slots and the boot ROM, Trial updates) has the details and the evidence about the boot ROM.

### Both slots at once (developer option)

To write both slots the old way with no trial, also put a file `BOTHSLOT.REQ` that starts with the text `BOTH SLOTS` at the top level of internal storage: `printf 'BOTH SLOTS\n' > /Volumes/<internal drive>/BOTHSLOT.REQ`. The updater deletes it after the install. With both slots holding a new build there is no backup on the player: a broken build then needs maskrom. FiiO's image is always written into both slots, and so is any image while slot 2 holds no valid firmware. The updater writes slot 2 first and then copies it into slot 1. When slot 1 holds no valid firmware and slot 2 does, as after an install into slot 1 that was cut off, it writes slot 1 first and then copies slot 1 into slot 2, so the only valid copy is never the one being overwritten. Every chunk is read back in both orders.

Known limitation: if the copy into slot 2 that ends a trial is cut off, slot 2 holds no valid firmware until the next confirming session finishes the copy. An update installed before that takes the both-slot path above and overwrites the confirmed build in slot 1, so a broken update then leaves no build to roll back to. Finish the backup copy (connect, write a file, eject) before installing the next update.

Installing FiiO's image this way is the file-copy way back to FiiO's firmware ("Going back to FiiO's firmware" in the user guide); both slots then hold FiiO's firmware.

### The first install of a build with trial updates

The updater that runs is the one already installed. A build without trial updates writes the new build into both slots, so the install of the first build with trial updates is not protected by it. Prove it in the emulator first (`firmware/tools/prove_upgrade.py --old <installed> --new <candidate>`), and have maskrom ready.

## Going back to FiiO's firmware

The same idea in reverse: copy FiiO's `ECHOV300.IMG` or `ECHOV200.IMG`, unchanged, to the top level of internal storage under Gnarlyr and eject. Gnarlyr's updater recognises FiiO's image by its contents, shows "Installing FiiO firmware" and writes it into both slots. `updater_check` (`platform/device/logic/updater.c`) knows each image by its size and fw size together: 3.0.0 is 38,797,316 bytes with fw size `0x024CC000`, 2.0.0 is 39,845,892 bytes with `0x025CC000`. Any other size, or a fw size that belongs to the other version, is deleted with "… isn't a valid update". FiiO's zips are at https://fiio-firmware.fiio.net/ECHO/ECHO%20V3.0.0.zip and https://fiio-firmware.fiio.net/ECHO/ECHO%20V2.0.0.zip. The user guide has the steps ("Going back to FiiO's firmware"). For other players, see the [model-specific recovery selector](device-recovery.md#choose-your-player).

Gnarlyr writes both slots where its layout finds them, slot 2 first. On the full-size ECHO slot 2 is at half of the IDB's firmware area, sector 81920 (40 MiB). The position 3.0.0's fw size gives, the fw size plus `0x104000` rounded down to a MiB, is 37 MiB. FiiO's slot check (2.0.0 `0x0307FBC0`, 3.0.0 `0x0307FEA4`, the same code) starts there and steps a MiB at a time to the first header, so 3.0.0 finds slot 2 at 40 MiB. FiiO's installer (module 8; 2.0.0 `0x0307F79C`, 3.0.0 `0x0307FA6C`, the same code) writes slot 2 at the larger of the current slot 2 and that position, so a later `ECHOECHO.IMG` install over 3.0.0 also writes slot 2 at 40 MiB, where Gnarlyr's own search falls back.

## Recovery: install through maskrom

**Full-size Snowsky ECHO only.** For an ECHO that no longer starts or shows its drives over USB, the MaskROM steps below have been used on the owner's ECHO (full size, 4 GB) from macOS several times: to install an early build based on Podium 4.5.5, to write FiiO's 2.0.0 back ([`device-recovery.md`](device-recovery.md)), and to put a known-good Gnarlyr build back after broken test builds.

Maskrom writes the image straight into both firmware slots, below the file system. A wrong command can leave the player unable to start until a later write succeeds. Run only the commands listed here.

Each slot holds the image's first `0x500000` bytes (10,240 sectors of 512 bytes). On the full-size ECHO the slots start at rockusb sector 0 and sector 81920 (40 MiB).

`rkdeveloptool-echo` is the patched tool from [`device-recovery.md`](device-recovery.md), step 1. Keep the slot file, the backup and the read-backs in a work folder outside the repository.

1. Build the image and cut the slot contents:

   ```sh
   python3 tools/firmware.py build --preset release
   head -c 5242880 firmware/build/release/GNARLYR.IMG > slot.bin
   shasum -a 256 slot.bin
   ```

   The first command runs from the repository root. Use `--preset device` for the build with the developer rows.

2. Enter maskrom ([`device-recovery.md`](device-recovery.md), step 2).

3. Check the connection. Wait two seconds after `ld` lists the device before `td`:

   ```sh
   rkdeveloptool-echo ld
   rkdeveloptool-echo td
   ```

   Continue only if `ld` shows `Maskrom` and `td` says `Test Device OK.`

4. Read both slot headers. Both files must show `RKnanoFW` at offset `0x1F8`; if either doesn't, stop: the slots are not where this document says.

   ```sh
   rkdeveloptool-echo rl 0 1 head1.bin
   rkdeveloptool-echo rl 81920 1 head2.bin
   ```

5. Back up both firmware slots (the first 80 MiB). Read twice and compare, and keep the file until the new build runs:

   ```sh
   rkdeveloptool-echo rl 0 163840 backup-a.bin
   rkdeveloptool-echo rl 0 163840 backup-b.bin
   cmp backup-a.bin backup-b.bin
   ```

6. Write slot 2, read all of it back and compare. Go on only if `cmp` prints nothing:

   ```sh
   rkdeveloptool-echo wl 81920 slot.bin
   rkdeveloptool-echo rl 81920 10240 readback2.bin
   cmp slot.bin readback2.bin
   ```

7. Write slot 1 the same way:

   ```sh
   rkdeveloptool-echo wl 0 slot.bin
   rkdeveloptool-echo rl 0 10240 readback1.bin
   cmp slot.bin readback1.bin
   ```

8. Restart the player. It prints `Reset Device OK.` and the player starts the new build:

   ```sh
   rkdeveloptool-echo rd
   ```

Don't unplug, and don't let the computer sleep, during a write. If a command fails or hangs, follow Rules and "If it goes wrong" in [`device-recovery.md`](device-recovery.md). If a comparison fails, write that slot again; slot 1 still holds the previous firmware until step 7.

## What to check after an install

- **Start-up:** the splash and the Home title say "Gnarlyr", with Music, Mixtapes, Recap, Clock, USB Mode and Settings (and Now playing above them once a track is loaded). Without a library, Music says "No library".
- **Settings → About → Firmware:** the version and the commit you built.
- **Keys:** each button does what the Buttons table in [`user-guide.md`](user-guide.md) says.
- **Power:** a tap turns the screen off and on. Holding it for 2 s switches the player off; with a cable in, it shows the charge screen instead, and holding Power again turns the player back on.
- **USB:** "Computer found" appears and both drives mount.
- **Files:** settings live on internal storage (`/.gnarlyr/settings.bin` and `eq_slots.bin`, created on the first start). On the first start with a card, the player creates `/.gnarlyr` on it with `library.db` (4 MB), `covers.bin` (80 MB), `build.tmp` (24 MB) and its small save files, then scans the card and builds the covers. If there is no room it says "Storage is full".
- **Sound:** playback on 3.5 mm at a low volume first, then the items listed under "Not proven on a player" in [`known-issues.md`](known-issues.md).

## If something goes wrong

| Symptom | Next step |
|---|---|
| Black screen, but the drives appear over USB | Copy a fixed image with the updater |
| Black screen and nothing over USB | Maskrom ([`device-recovery.md`](device-recovery.md)): write FiiO's firmware back, or a fixed build as above |
| "Update not installed" | The file isn't a valid image for this player; rebuild it and copy it again |
| "Update failed" | Copy the file again and retry before turning the player off |
| "USB missing: reinstall update" | The USB code could not be loaded from either slot; install again through maskrom |
| "Update rolled back" | The trial build did not confirm; the previous build is back in both slots. Fix the build and copy it again |
| Stuck during a trial, for example in a USB session | Hold Power for 10 s; the third restart rolls the update back |
| No USB drives, but the player starts | With the cable in the computer, hold Power and vol+ for about 3 s: the player restarts into maskrom ([`device-recovery.md`](device-recovery.md)) |
| A STALL or FAULT screen | Note the values shown, then hold Power for 2 s |

## Timing a cold start

Use an installed developer image with a verified build tag and the full-size ECHO recovery route available. Installation is a separate approved action. Timing starts with the player completely powered off and the cable removed; leaving charge mode is a separate measurement.

1. Keep the library and startup-screen choice fixed. Record the track count, output, Bluetooth choice, resume state and whether this is the first start after an update. A fresh or changed card may need a scan.
2. Film the Power key and display together at 120 fps or faster. Hold Power from completely off. Count frames from the press to the first lit screen, then to Home or Now Playing accepting a key. Record the release too, so a required hold can be distinguished from screen delay.
3. With a paused track restored, press Play and record the time to sound through the selected output at a safe volume. Repeat with the other output separately. Use an audio recording aligned to the video for the audible boundary.
4. Connect USB after the measurement and read the existing debug report through `python3 tools/echo_debug.py report`. Keep the report on Scratch. Confirm its build tag and inspect the eight `boot.*_us` fields. Subtract successive markers for firmware phase costs; the interval before `boot.clock_us` is outside that clock's coverage. `boot.audio_us` marks digital transfer startup, so compare it with the recorded sound.
5. Repeat at least five cold boots with the indexed 4,000-track library, then with no library. Keep first-use scans separate from routine indexed boots. Report the median and range of each boundary.
6. Separately switch off with a cable attached. Check that Hold needs two seconds and Press leaves charging on a tap; verify that connecting a charger or computer still follows the existing charge and USB choices. Return to Hold if accidental presses are undesirable.

The emulator timing command is documented in the architecture's Cold-start path. It cannot measure the interval from the physical key through ROM loading, nor establish that a shorter press keeps the player powered. No timing command above installs firmware.
