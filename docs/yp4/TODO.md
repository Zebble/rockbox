# YP4 backlog

## Phase 0: identify / triage (before any port code)
- [x] RAM: 1 MiB at 0x800000 (2026-12-14, yp4-triage/)
- [x] Cortex-M4F; stock runs XIP at 0xc00000 (cache + clock still open)
- [x] Flash layout + CRCs mapped (2026-12-14, hardware.md "Layout")
- [x] M+USB entry is the ROM strap (pad 1.9, LIKELY M): survives FIRM writes (2026-12-14, hardware.md "Boot chain")
- [x] M = pad 1.9 active low, measured (2026-12-14, padwatch.sh); pad 1.7 button still unknown
- [x] Bootloader checks neither FIRM CRC (ROM does check boot header + bootloader CRCs)
- [ ] Which panel this unit uses (GC9307 vs ST7388 path), resolution
## Phase 1: way in / way back
- [x] Restore proven: 0x200000 erased + rewritten = dump; full 4 MiB = dump except stock's newer PSMP (2026-12-14)
- [ ] Tools: after `init`, read_mem/write_mem program flash 0x3FB000; keep it erased, never store data there
- [ ] Writer refuses [0,0x10000) and [0x3FC000,4M) (PSMP, per-device)
- [x] Charger = PMU 0x17 bit 2, measured (2026-12-14, chargetest.sh); found OFF in ROM mode after M+plug
- [ ] yp4 Target: charger guard on every connect (clear 0x17 bit 2 / limit), battery via one-shot read
- [ ] Software path into recovery (magic word + reset); recovery watchdog
## Phase 2: dev loop
- [x] `yp4` Target in auto-rockbox (branch yp4): ROM USB transport with SL6806 serial check,
      C service payload (INFO/READ32/WRITE32/PMU/RESET), charger guard + battery, flash via ROM commands
      inside [0x10000, 0x3FB000), verify, stock, boot, rom. Tested 2026-12-14: state, pmu, battery OK
- [x] Reason-7 USB download characterised: INQUIRY only, vendor commands fail and wedge it (2026-12-14). Not a return path
- [x] (solved, see Phase 3) a software way into direct ROM USB (vendor commands) from our own firmware.
      Analyst: which ROM routine/state serves download with the vendor handler (ROM 0x3d750? userfn?); then test from a payload
- [x] arb yp4 verify on hardware: 7 s for 1024 sectors; only 0x3FB000 (tool scratch) and 0x3FC000 (PSMP) differ
- [x] arb yp4 boot on hardware: stock is back on USB in ~8 s (serial 20221008000002)
- [x] dev build (YP4_DEV, 2026-12-15): dev block = top 64 KiB of SRAM (0x8F0000; dev-yp4.h,
      host devblock.py): run config (return=), log ring, timed return to ROM USB.
      `arb yp4 run IMAGE SECONDS` and `arb yp4 log` work: 8 s run back in 8.0 s, 10.8 s round trip
- [x] keys (2026-12-15): adc-yp4.c, pmu-yp4.c, button-yp4.c; all 7 keys measured and read by Rockbox.
      Key scripts work (`--keys "U D L R M B S"`, M and B are new letters)
- [ ] dev build: webcam frames (--shots), framebuffer read
- [x] SD reads (2026-12-15): sd-yp4.c on host B, SDHC 64 GB, 4.9 MB/s at 12 MHz, 4 lines
- [x] SD writes (2026-12-15): ~3.1 MB/s; `--set sdtest=write` checks them in the gap before partition 1
- [ ] SD speed: source 8 (PLL/2) clock and high-speed switch, as stock (rate of source 8 unknown)
- [ ] FAT32 card for the full build: this card's partition is type 0x07 (exFAT/NTFS), which Rockbox can't read
- [ ] SD hotswap and headphone detect (pads 1.6, 1.5)
- [ ] the dev shell on USB serial (the USB driver is in; USB_ENABLE_SERIAL is not set up)
## Phase 3: first driver
- [x] Panel bring-up from ROM USB (arb yp4 lcd, 2026-12-14): GC9307 240x296 lit, bars upright, colours and
      byte order right; backlight = pad 1.3 high. PIO only
- [x] FIRST MILESTONE 2026-12-14: Rockbox bring-up image (bootloader-type build, build/yp4-boot,
      bootloader/yp4.c) loaded into SRAM by `arb yp4 load`, runs from 0x810000: version text on the
      GC9307 and the tick counting (user saw it). Clean lcd-yp4.c (PIO), SysTick tick, udelay on the
      1 MHz counter, backlight pad 1.3. Stand-ins: RAM disk, no keys, no battery reading
- [x] LCD DMA push (2026-12-15): full screen 17.8 ms (PIO 94.6 ms), plain RGB565 framebuffer
- [ ] LCD: wait for the DMA on its IRQ (now polled), backlight PWM
- [x] Software return to ROM USB (2026-12-14): drop SOFTCONN, ROM context, loop on the ROM probe 0x3cbec.
      3/3 returns, ~2 s. Strap-pad drive does NOT work (ROM re-muxes pad 1.9)
- [x] Crash return (2026-12-17, upstream's method): run option crashlog=1 sets boot reason 7 (PMU 0x14
      bit 0 first, then 0x13 bits 1:0; cleared the other way round before any normal return, reboot
      or power-off), so the watchdog's reset lands in the stock bootloader's USB download with SRAM
      kept. There `init` must come first (`arb yp4 ram`, Rom.read_mem_init); then the log reads.
      MEASURED: hang=irqoff came back with the whole log. A fault returns to ROM USB by itself.
      Leaving the bootloader's mode with our launch payload did NOT work (USB gone, reset pin needed)
- [ ] Main (apps) build from SRAM: fits? (1 MiB SRAM, no XIP setup yet)
- [ ] Keys: ladder ADC (channels 0, 2, 3, 9) and M on pad 1.9
- [ ] Webcam on the screen for the test loop; LCD scenario: framebuffer on camera matches readback

## Later: Bluetooth audio (last driver, the largest)
- [ ] Bluetooth A2DP with SBC first. The YP3 (SL6801) port streams A2DP/SBC from Rockbox (bt-*-yp3.c);
      SBC encoder and A2DP/AVDTP carry over. The SL6806 radio (init, calibration, HCI transport)
      needs its own clean-room facts.
- [x] Facts that set the codec ceiling (2026-12-15, hardware.md "Bluetooth"): 192 MHz max; stock's
      controller has EDR 2 Mbps, LE Audio only as stubs. The ROM holds the SL6801-family controller.
- [x] EM large enough for the ROM controller (measured >= 32 KiB, 2026-12-15)
- [x] Shared driver on the SL6806 ROM controller (2026-12-15): BT_ROM()/BT_RAM() region macros
      (YP3 objects byte-identical), bt-target.h per chip, IRQ 26 + line 56 trampolines. HCI answers
- [x] Radio: shared bt-rf, three SL6806 values (2026-12-15); calibration 4.8 s; PSMP read (the flash
      window was 1 MiB: SFC+0x24 now 0x50)
- [x] Radio on air (2026-12-15): found by a PC's inquiry, paged, ACL link up, L2CAP data received
- [ ] Link quality: compare the stock I/Q choice (bt-rf-diff Q4) once a reference exists
- [x] Install and return to stock (install.md), round trip tested 2026-12-17: `arb yp4 stock` wrote
      338 sectors in 41 s and stock ran; `verify` then found only 0x3fb000 (scratch) and 0x3fc000
      (stock's settings) different; `install` wrote 297 sectors in 23 s and Rockbox ran again.
      Both commands refuse to write without an intact backup of the same bootloader
- [x] Release build (2026-12-17), the default; dev is `make EXTRA_DEFINES=-DYP4_DEV`. No log or
      run config, 82 KB more audio buffer; faults show a panic for 10 s, then restart. Modules
      differ: release codecs in /.rockbox/codecs, dev codecs in /yp4dev/codecs. Put on with
      `arb yp4 install --boot`. Checked by hand on the player: keys, wired, Bluetooth, USB
- [x] Battery level wrong for seconds after start: the retries for the PMU lock always met the key
      scan, which holds it every other tick (power-yp4.c, pmu_lock_wait)
- [x] Bluetooth volume too low or jumping, setup messages lost or repeated: the tick outranked the
      radio's interrupt (hardware.md, "SysTick must be the least urgent")
- [x] ROM command-interface hook (re-yp4 bt-hook-facts): slot 0 = handle released, harmless
- [x] Host stack (HAVE_BLUETOOTH, 2026-12-15): fits easily (heap ~370 KiB); pairing and A2DP/SBC
      to a PC measured clean (one gap at the stream's start)
- [x] A2DP 4-minute runs: rate exact; ~2 gaps of 60-110 ms per 4 min at the PC, the player never
      behind; TX power now stock SL6806's (0x18), no clear difference
- [x] A real headset (Pro X): 3 minutes of music, no dropouts; the PC's gaps are the PC's
- [x] Connect times (Pro X): reconnect 0.66 s, fresh pairing 1.2 s
- [ ] Intermittent: one fresh pairing stalled 30 s (0x22 LMP response timeout, then the controller
      refused Disconnect 0x0c and was restarted). Catch it again with bttrace=1
- [ ] Intermittent: AVRCP refused once (L2CAP 4); HFP "rfcomm: no credits, 6 bytes dropped"
- [x] The Bluetooth menu by keys (menulog=1): power on, the headset connects, Resume Playback
      streams to it; the menu rebuilds on connect; playback after Bluetooth no longer OOMs
- [ ] Unmatched on the SL6806: the FEC-refusal and slave encryption-pause link patches (handlers
      not identified); Read_Page_Scan_Activity has no ROM handler (would leak a command credit)
- [ ] Tidy-up: move the shared bt-* files out of sl6801/yp3 and drop the yp3 names
- Codec options beyond SBC, best first (the M4 encodes; the headset must support the codec):
  - [x] SBC dual channel, bitpool to 47 per channel (BT_SBC_HIGH_RATE, "SBC XQ"), 2026-12-17.
        Joint stereo if the sink refuses it or sets the configuration itself. MEASURED with the
        Pro X: accepted, its highest bitpool 46 = 540 kbps; reached 25 s after the start, then
        80 s with no waits or restarts and 5 of 9 controller buffers free at worst; clean by
        ear. Not yet tried at range or with other sinks.
  - [ ] aptX (classic): cheap ADPCM-style encoder; open encoder exists (libopenaptx). Original
        patents expired, but shipping it is a less clear licence question than SBC. Fewer headsets.
  - [ ] LDAC: Sony's encoder is open (Apache 2.0, AOSP). Heavier to encode; the 990 kbps mode
        needs a strong link and EDR 3 Mbps. A stretch at this clock; measure first.
        MEASURED 2026-12-17 (AOSP libldac, 44.1 kHz stereo, encoder alone, % of the CPU for
        303/606/909 kbps): FPU build from SRAM 20/21/21; FPU from flash 43/46/44; integer from
        flash 64/67/65. -O3 doesn't help. Integer output = the PC's, byte for byte.
        Memory: ~23 KB code+tables (in SRAM for that speed) + 23 KB state + stack. The file
        buffer with Bluetooth on is 59 KB and playback needs 52 KB of it, so ~46 KB has to
        come from elsewhere first. Sony's NOTICE asks for certification in products.
  - AAC: real-time encoding too heavy here. Passthrough of AAC files would skip Rockbox's
    volume/EQ (DSP). Not planned.
  - LC3 / LE Audio: only if the controller supports LE Audio; LC3 itself is cheap to encode.

## Later: speaker
- [ ] The board has unpopulated speaker pads. Check for a fitted vs empty amplifier footprint
      (photo of the board near the pads); analyst: stock's speaker/amp-enable pad and settings.
      Never connect a speaker straight to the headphone output.

## Full build (started 2026-12-14)
- [x] Links and boots from SRAM to the main menu (build/yp4, `arb yp4 run build/yp4/rockbox.elf`;
      `arb yp4 fb build/yp4/rockbox.elf` reads the screen back after the run)
- [x] Panics and faults return to the host on their own (log keeps the text and a stack scan;
      `--set crash=panic` main build, `--set crash=fault` bring-up image)
- [x] Code and constants run from flash (2026-12-14): flash 0x20000+ (FIRM slot, stock
      overwritten with the user's OK), data in SRAM; heap 387 KiB. `arb yp4 run` writes the
      changed sectors (~11 s for all 92) and the ROM's `init` turns the window on; crt0 sets
      SFC+0x24 = 0x30 from SRAM so the window serves above 128 KiB. Files opens and lists the card.
- [x] Flash speed (2026-12-14): quad 0xeb at 48 MHz, set at reset from SRAM (flash-sl6806.c);
      window reads ~6x the single-line 12 MHz rate
- [ ] Flash at 64 MHz (stock's): misreads with SFC+0x24 = 0x30/0x40/0x50; try SFC+0x00 = 0x41
- [x] SRAM cache block at 0x30000800 (xip-facts Q9): a read cache, on at reset (2026-12-15)
- [x] Boot without USB (2026-12-14): the stock bootloader starts Rockbox from the FIRM slot,
      on USB or battery; panics, faults and power_off reboot into it when no host started the run
- [x] Power-off: PMU 0x21 |= 3 (any key boots it again; measured 2026-12-15); hold centre
      ~2.5 s to shut down, power-off waits for the key's release
- [x] Power-off with USB in: VBUS starts the player again within seconds, so with VBUS
      detected (CHARGING_MONITOR) Rockbox refuses power-off while USB power is in (2026-12-15)
- [x] Battery voltage (PMU one-shot) and charging on USB power, off at full / 4250 mV
      (power-yp4.c; wall charger MEASURED steady, 2026-12-15)
- [x] Discharge curve (2026-12-15, battlog): 3.5 h of playback from full to 3300 mV, PMU cut-out
      ~6 min later; low-battery shutdown on at 3300 mV (power-yp4.c)
- [x] Charge curve (2026-12-15): 86 min from flat on a wall charger; charging resumes at
      <= 4151 mV as stock (at 4100 it sat at ~4130 mV, 92-95%, for 11 h on the charger)
- [ ] Check the battery mV against a meter
- [ ] Flat battery on a PC port: a panic at plug-in, then a reboot/panic loop (screen
      flashing), 2026-12-15; text not seen. LIKELY the unconfigured port's ~100 mA. Reproduce
      when nearly flat with a camera on the panic log
- [ ] PC port, intermittent: VBUS fades (0x2A 0x4C -> 0x48 -> 0x08) seconds after the
      charger goes on, in dev runs and on a normal boot, so charging cycles and power-off is
      allowed with the cable in (a wall charger is steady). Not reproduced 2026-12-15 with the
      charger already on at boot (0x17 = 0x14), at 50 mA (ichg=89) or 150 mA, 45 s each; most
      fades followed the charger turning on from off (one did not fade). Next: a run that
      turns the charger off at boot, then on, at both currents. 2026-12-17: a loose cable gave
      the same log (out, in again, twice in one run), and no USB power at all on a normal boot
      until the cable/port was changed. May explain some or all of the fades: repeat only if
      they come back with a good cable
- [x] Long centre press: no release event after 0.94 s; the level (0x2A bit 1) ends it, and
      power_off() is safe from the tick (the hang + "Incorrect CPU mode" panic, 2026-12-15)
- [x] Watchdog (2026-12-15, wdt-sl6806.c): code 6 (5.28 s), config 0x2001, fed from the tick,
      stopped before power-off, reboot, return to ROM and the panic wait. hang=irqoff resets
      into Rockbox through the stock bootloader. IRQ mode is no use: a hang with interrupts off
      never takes it, so a dev run on a hang ends as "no return" with the player in Rockbox
- [x] Plugins (2026-12-17): 491 built, all in the 128 KB shared with the codecs. Starting one stops
      music. Back quits and M is the menu; the game packs (arduboy, pokitto, gamebuino, ...) use
      hold SELECT+UP. `make zip` leaves out the data files some need (anarch, terrario, pokitto,
      ...): lay the card out with `tools/yp3/rocks.sh build/yp4-release OUT`. Dev run option
      `plugin=PATH [PARAMETER]` starts one (a dev build needs dev .rock files: exact module API)
- [ ] Plugins out: too big for the arena or needing an overlay (rockboy, zxbox, goban, pictureflow,
      doom/duke3d/quake/wolf3d, pacbox, sgt-loopy, sgt-pearl), no RTC (gotchi), others (fire,
      rocklife, rockpaint)
- [ ] Terrario is out (SUBDIRS): in 2 of 4 runs after "New game" the player reset within 80 s, no log.
      Not it: stack (~1 KB), writes outside the world (fixed, clean under ASan on a PC with the
      game's own heap and drawing). Find it: it may be a fault other plugins can hit
      2026-12-17, crashlog=1: caught once (1 of 2 runs): FAULT INVSTATE, pc = &player, lr 0xbc5d (ROM
      ms delay). Read from SRAM: the main thread was in rb->yield() (switch_thread frame at 0x852008);
      something jumped into the boot ROM's middle with that SP, and the ROM code popped six words
      (r3-r8 of switch_thread's frame; r8 = &player) and returned to it. Thread records intact,
      stacks not full, the plugin's code and rodata in SRAM identical to the file. So likely NOT the
      game: an exception return or jump in the task switch. After a rebuild (fault handler logs
      r4-r11, DWT trap: code in ROM below 0x20000 raises DebugMonitor), 0 crashes in 47 real runs
      (trap on and off, 40-90 s, varied worlds): rarer with the new layout, not fixed. Watch
      for faults with pc/lr in ROM elsewhere too

- [ ] Pokitto data: the upstream repositories are not fetched here (pokitto/tools/fetch_upstream.sh), so
      darkritual, spacecab, abbaye, galaxyfighter, leword, roadtrip, scopa and stackshift lack
      pictures or levels (taken off the card) and nine more have no sound
- [ ] Plugins tried on the player so far: about 20 of 491 (one or two per pack, and the text viewer)
- [x] `make zip` builds: the codecs that don't fit are out of the YP4's list (codecs/SOURCES)
- [x] AAC (LC) runs from flash (XIP, flash 0x100000-0x1bb000; arb writes the area with the core):
      stereo 256k and mono 64k play in real time, PCM ring 75-88% full (2026-12-15)
- [ ] Codecs still out (bigger than the arena, no XIP slot yet): wma, wmapro, mpc, asap, cook,
      raac, aac_bsf, vgm, nsf, sgc, hes. HE-AAC SBR (CODEC_AAC_SBR_DEC) needs the YP3's lent
      playback memory (HAVE_CODEC_EXTRA_BUFFER, the two-ring carving) or a bigger arena
- [x] Audio driver: 44.1 kHz to the headphones, clean 1 kHz tone (2026-12-15)
- [x] Music from the card plays clean (24-bit FLAC, 2026-12-15)
- [ ] Audio: hardware volume (C+0x138 step size), other rates (48 kHz family), jack detect / speaker
- [ ] Memory: 175 KB for audio with the default theme; check longer tracks, MP3, track changes
- [x] Flash read cache at 0x30000800: on at reset, 36x faster code from flash (2026-12-15)
- [x] USB mass storage (2026-12-17, usb-yp4.c with the YP3's MUSB driver; hardware.md, USB): card
      read, written and compared on a PC; on a normal boot too, with music playing before and after
- [ ] USB at high speed (stock does; the driver runs full speed, ~1 MB/s)
- [ ] User timer, debug screens
- [x] Rounded display corners measured (2026-12-14): radius ~60-64 px, no column offset
      (hardware.md, Panel)
- [x] UI clear of the corners (2026-12-14): LCD_SB_INSET_* / LCD_UI_INSET_* (config/yp4.h) inset
      the built-in status bar and UI viewport, the panic screen and the bring-up text
- [ ] Themes and the WPS: a theme's own viewports ignore the insets; the built-in WPS untested

