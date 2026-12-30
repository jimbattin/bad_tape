# Updating the firmware

There are two ways to put a new Bad Tape firmware on the pedal:

- **[The editor](#with-the-editor)** (`editor.html`, from v1.5.0): one click, no buttons on the Seed. Works on a pedal that already runs Bad Tape, any version.
- **[The Daisy web programmer](#with-the-daisy-web-programmer)** (https://flash.daisy.audio/): for a new Seed, a Seed without the Daisy bootloader, or a pedal that does not answer over USB.

Both keep the saved power-up values and the presets: they live in flash past the firmware and are never erased. Both need Google Chrome (or another Chromium browser) on a desktop computer, and a USB cable to the Seed.

## Which file

Each [release](https://github.com/jimbattin/bad_tape/releases) has one firmware file per pedal:

|Pedal|File|Identity Reply|
|---|---|---|
|Cleveland Music Co. HotHouse|`bad_tape_hothouse.bin`|board 1|
|BurningBungalow (expression pedal jack, MIDI IN)|`bad_tape_burningbungalow.bin`|board 2|
|PedalPCB Terrarium (four on/on switches, one output)|`bad_tape_terrarium.bin`|board 3|
|GuitarML FunBox v1, v2 or v3 (**experimental**, not yet tried on the hardware)|`bad_tape_funbox.bin`|board 4|

The editor names the pedal's board when it is linked, and warns when a file is for another one.

## With the editor

1. Connect the pedal over USB and open `editor.html` in Chrome (straight from disk is fine). Wait until the toolbar reads **LINKED**.
2. Click **Upload firmware…** at the right end of the toolbar.

   ![The toolbar with the Upload firmware button](firmware-toolbar.png)

3. Choose the firmware file. The dialog shows the pedal's board and build, and what the file is: its size, its kind and the board it is built for.

   <img src="firmware-file.png" width="640" alt="The dialog with a BurningBungalow firmware file chosen for a BurningBungalow">

   A file for another board, a FunBox file (experimental), a benchmark or latency test image, or something that is not Bad Tape firmware gets a warning, and **Upload** stays disabled until you tick **Upload anyway**. Files that are not Daisy firmware at all are refused.

   <img src="firmware-mismatch.png" width="640" alt="The board-mismatch warning: a HotHouse file for a BurningBungalow">

4. Click **Upload**. The pedal restarts into its bootloader: its MIDI port disappears and the editor's link drops, which is expected.

   <img src="firmware-waiting.png" width="640" alt="Waiting for the pedal's bootloader">

   **The first time only**, Chrome must be allowed to use the bootloader: click **Connect…** and choose **Daisy Bootloader** in Chrome's list. Chrome remembers this, so later uploads start on their own.

5. The editor erases the space for the new firmware and writes it, which takes a few seconds. Keep the pedal connected and powered.

   <img src="firmware-writing.png" width="640" alt="Writing the firmware, with a progress bar">

6. The pedal restarts into the new firmware, and the dialog reports the build it now runs. The editor links again by itself, with your saved values and presets unchanged.

   <img src="firmware-done.png" width="640" alt="Uploaded. The pedal runs build 0d91ec2 (BurningBungalow).">

You can go back to an older release the same way: upload its file and use its own `editor.html` afterwards.

### If something goes wrong

- **The dialog keeps waiting for the bootloader.** Check that the toolbar's **Out** menu has the pedal's MIDI port (the restart command goes out on it). Or start the bootloader by hand: tap the Seed's **RESET**, then press **BOOT** while its LED pulses (it then blinks quickly and keeps waiting). Then click **Connect…** (the first time) or wait.
- **"UPLOAD FAILED"**: the pedal stays in its bootloader, LED pulsing. Click **Retry**. If the pedal was unplugged or restarted meanwhile, start the bootloader by hand as above, then **Retry**.
- **"NOT THE DAISY BOOTLOADER"**: Chrome was given the STM32's own bootloader ("DFU in FS Mode"), which starts when BOOT is *held* while tapping RESET, and cannot write Bad Tape. Tap RESET, then press BOOT *while the LED pulses*, and try again.
- **The upload finished, but the dialog says no Identity Reply came back**: the new firmware did not answer within 20 s. This is normal for the benchmark and latency images; with pedal firmware, power-cycle the pedal.
- **Windows** may need the WinUSB driver for "Daisy Bootloader" before Chrome can use it, as for the Daisy web programmer: see [Daisy's Zadig guide](https://docs.daisy.audio/tutorials/zadig).
- **Linux** needs read/write access to USB device `0483:df11` (the same udev rule `dfu-util` needs).

## With the Daisy web programmer

Bad Tape runs from the Seed's RAM and is loaded by the **Daisy bootloader**, which a Seed needs once before its first Bad Tape firmware. A Seed that has run Bad Tape already has it: skip to step 2.

1. **Install the Daisy bootloader (once per Seed).**
   1. Open https://flash.daisy.audio/ in Chrome and go to the **Bootloader** tab.
   2. Put the Seed into the STM32's own bootloader: hold **BOOT**, tap **RESET**, release **BOOT**.
   3. Choose **Bootloader version v6.4** (DFU USB Port: Built-in, Timeout: 2000ms) and click **Flash**. In Chrome's list, choose **DFU in FS Mode**.
   4. The Seed restarts into the Daisy bootloader and waits, its LED pulsing: go on to step 3.
2. **Start the Daisy bootloader.** Tap **RESET**, then press **BOOT** (alone) while the LED pulses. The LED blinks quickly and the bootloader keeps waiting for a firmware.
3. **Flash Bad Tape.** In the **File Upload** tab, choose `bad_tape_hothouse.bin`, `bad_tape_burningbungalow.bin`, `bad_tape_terrarium.bin` or `bad_tape_funbox.bin` and click **Flash**. In Chrome's list, choose **Daisy Bootloader**.
4. The Seed restarts into Bad Tape. From now on you can update it from the editor.

## From a source checkout

`daisy/tools/flash_when_ready.sh [FILE.bin]` (needs `dfu-util` and `uv`) restarts a running pedal into its bootloader over USB MIDI, then flashes the file with `dfu-util -a 0 -s 0x90040000:leave`. Without a file it flashes the build of `BOARD` (`hothouse` by default, `burningbungalow`, `terrarium` or `funbox`); with more than one Seed attached, `BT_USB_PORT=<bus-port>` picks the pedal. See [`daisy/README.md`](../daisy/README.md).
