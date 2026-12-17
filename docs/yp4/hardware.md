# YP4 (SmartLink SL6806): hardware facts

**Triage verdict (2026-12-14): Rockbox fits, with more room than the YP3.**
1 MiB SRAM (YP3: 512 KiB) + 4 MiB NOR run in place at 0xc00000, Cortex-M4F.

NOT FROM A DATASHEET. Each entry says how it is known: measured, read from
stock (address/string), or GUESS (and what it rests on).

## Identity
- Player: "YP4", white plastic, keys M / Back / d-pad, FM radio, Bluetooth. (seen)
- Stock fw: yp4 v1.3.3, BT v1.0.1, SD v1.0.0; BT name "P20 Player_XXX" (suffix per device; this unit's kept off the repo). (stock UI)
- SoC: SmartLink SL6806. (boot ROM inquiry/serial, smartlink_flash README)
- USB: 301a:2800 in ROM download mode (hold M + plug USB) AND in card-reader
  mode (inquiry `SSTLINK DDVICE 2.02`). Modes must be told apart by inquiry/
  serial, never by ID alone. (measured / smartlink_flash README)
- Boot ROM: SL6806 ROM routine table differs from SL6801 (memcpy 0xc8e vs
  0xb2a, USB_DESC 0x800df8 vs 0x800de8). (smartlink_flash payload/sl6806_sys.h)

## Flash
- SPI NOR, 4 MiB, CPU window 0xc00000 (flash offset 0 = 0xc00000). Dumped
  twice, sha256 match, backup off-machine; dump never published (PSMP holds
  per-device Bluetooth settings). (measured)
- Every check word below is CRC16-CCITT (poly 0x1021, init 0xFFFF, no
  reflection), the same CRC the ROM's check_flash command computes. (computed
  over the dump; all five matched)

### Layout (read from stock dump, 2026-12-14)
| Flash range | What | Notes |
|---|---|---|
| 0x000000-0x00005F | boot header, magic "HLKJ" | words: load 0x81fc00, entry 0x820001, src 0x60, len 0xef6c, crc 0xc0d4, 2, 0x502, ptable 0xf000 |
| 0x000060-0x00EFCB | stock bootloader (FreeRTOS SD/PC updater) | copied to SRAM 0x81fc00, vector table first (SP 0x83e870, reset 0x820001); CRC 0xc0d4 matches |
| 0x00F000-0x00F05F | partition table | word0 = 5 entries, word1 = 3, word2 = 0x30; entries at 0xF010, 16 bytes: tag, offset, size, CRC16<<16 |
| 0x010000-0x1BAF43 | FIRM (stock app) | 0x30-byte header, then code run in place from 0xc10030 |
| 0x1BB000-0x1DAFFF | gap, zero-filled | 128 KiB |
| 0x1DB000-0x2855EB | PICS | stock images |
| 0x286000-0x3DF198 | FONT | stock fonts |
| 0x3DF199-0x3F8FFF | gap, zero-filled | ~103 KiB |
| 0x3F9000-0x3FA570 | TONE | stock sounds |
| 0x3FB000-0x3FBFFF | erased (0xFF) | |
| 0x3FC000-0x3FFFFF | PSMP: settings | no CRC (field = 4); sector 0x3FC000 holds the BT name and settings, rest erased. PER-DEVICE |

- FIRM header (flash 0x10000): [hdr_len 0x30, timestamp, 0, 0, load 0x804c00,
  run 0x804c01, len 0x1000, CRC16 of flash [0x10030,+0x1000) = 0xd1de]. Field
  names from the bootloader's own log format "firmware_header_len; timestamp;
  loadToRam; runFromRam; loadLength". The bootloader copies loadLength bytes
  from FIRM+0x430 (NOT +0x30) to loadToRam and jumps to runFromRam, as the
  YP3 (EARLY_COPY 0xE430 = FIRM 0xE000 + 0x430). FIRM+0x30 holds a vector
  table (SP 0x82d604, reset 0x804c01); +0x430 starts with startup code. The
  header CRC (0xd1de, over +0x30..+0x1030) is NOT checked. (analyst Q4,
  bootloader 0x820514; +0x30/+0x430 contents checked against the dump)
- Stock FIRM code addresses run in place at 0xc00000+offset (pointer
  statistics in CPU and memory). (read from stock)
- Bootloader features (its log strings): SD update from `0:\update.up`,
  "update from pc" flag, "forced_restore", PMU-held flags
  (HAL_pmu_sd_update_flag_set, HAL_pmu_uart_update_flag_set), "crc cmp".
  (read from stock, strings only)
- write_mem goes through the ROM's memcpy, which GARBLES peripheral
  registers (a 4-byte write came back as a byte pattern, e.g. 0x15555455 ->
  0x15151515). Use yp4-triage/poke32.py (one 32-bit STR stub run from
  0x800e80) for registers. (measured)
- **Flash 0x3FB000 is the dump tool's scratch sector.** On the SL6806,
  read_mem/write_mem/simple_exec load their stub with the ROM's WRITERAM at
  0x3fb000. After the tool's `init` (needed for flash reads/writes), every
  such call ALSO erases and programs flash 0x3FB000 with the stub (one
  read_mem on an erased sector left the read stub's 16 bytes there). Before
  any `init` in a ROM session it did not (sector re-read all 0xFF after many
  read_mem calls). The sector is blank in stock and outside every
  partition, so nothing breaks, but: never put our data there (run config,
  bundles), and re-erase it to match the dump. (measured 2026-12-14)
- **Restore path proven (2026-12-14)**: sector 0x200000 (PICS) read = dump,
  erase_flash -> all 0xFF, write_flash from the dump -> = dump (the writer
  checks each sector by device CRC16). Then all 4 MiB read twice, identical,
  = the original dump except PSMP sector 0x3FC000: 127 bytes of settings
  records appended (offsets 0x655-0x949, non-FF 2224 -> 2351), written by
  stock between the original dump and this session, not by our tools.
  Reference read kept locally: smartlink_flash/stock_full_2026-12-14b.bin
  (read-only; private, holds PSMP). Full read takes ~6 s.

### Writer guard (proposed, as the YP3's WRITABLE)
- Never write [0x0, 0x10000): boot header, bootloader, partition table.
- Never write [0x3FC000, 0x400000): PSMP, per-device.
- Dev images go in [0x10000, 0x3FB000), stock restorable from the dump;
  0x3FB000 is the dump tool's scratch sector (see above).
- No free range beside stock is big enough for a Rockbox core (largest gap
  128 KiB), so the first dev image replaces FIRM. Before that, answer the
  open questions below.

### Boot chain and ways back (clean-room analyst, 2026-12-14)
Facts gated from an isolated static analysis of the ROM (dumped 512 KiB at
0x0-0x7FFFF, via read_mem) and the stock bootloader. Addresses are the
evidence; ROM addresses are CPU addresses, bootloader ones SRAM (0x81fc00 =
flash 0x60). CONFIRMED = the analyst saw the read/compare; LIKELY = inferred.

- Boot ROM: 512 KiB at 0x0-0x7FFFF, zeros above. (measured)
- Entering download mode (user, 2026-12-14): hold M and plug in USB. When
  that does not bring up ROM USB (e.g. after a hang), keep holding M and
  also press and hold Centre (the PMU power key): it then comes up. LIKELY
  the power key forces a power-on/reset while M selects download.
  Most reliable (user, 2026-12-14): with USB plugged in, hold M + Centre
  and press the reset pin; it comes up every time.
- **The M + USB download entry is in the boot ROM**, so no flash write can
  remove it. At reset the ROM reads pads 1.9 and 5.5 (pulled, code 8, LIKELY
  pull-up), after ~1 ms; either low = strap asserted (active low). CONFIRMED
  (ROM 0x3cc86-0x3ccb2). It then waits up to 500 ms for release and runs its
  probe: UART loaders (~20 ms each), then, if pad 2.5 reads high, USB detect
  (up to 300 ms) and USB download. CONFIRMED (0x3cbec, 0x3d6e8, 0x3d750).
- VBUS is not part of the strap decision, only of the USB probe. With no
  host traffic USB download gives up after 2 s and boots flash. Once traffic
  is seen it stays. Analyst said it then waits (no timeout) for pad 1.9 to
  read high before serving (0x3c6b0): WRONG on this path. With M held ~10 s
  through plug-in, a read sent 1.0 s after plug-in returned in 18 ms
  (yp4-triage/mkey_test.sh). Seen afterwards in ROM mode: pad 1.9 on mux 3
  (UART0 TX, as the analyst said), all other bank 0-5 pads mux 0xF (analog),
  so every GPIO input reads 0 until a pad is switched to mux 0.
- **M = pad 1.9, active low. CONFIRMED by measurement 2026-12-14**: pad 1.9
  switched to GPIO input (mux 0, dir 0, pull as left: A=2 B=2) read 1 at rest
  and 0 during both M presses (1.8 s, 1.7 s); Back and every d-pad
  direction left it at 1. Pad 5.5 (mux 0, pull code 8) stayed 1 for every
  key: no key on 5.5. (yp4-triage/padwatch.sh)
- Pad 1.9 is the key ladder's ADC input (FIRM: ADC channel 0 = pad 1.9).
  (Superseded by "Keys and the key ADC" below: bands are strict <.)
  Channel 0 ladder: code 0x4D at ADC <= 0x3E8 (lowest voltage, reads as
  logic low), 0x49 <= 0xAF0, 0x40 (Vol+ in stock's table) <= 0xF3C. M reads
  logic low on 1.9 (measured), so M is LIKELY code 0x4D; Back and the d-pad
  never pull 1.9 to logic low (on higher ladder steps or channels 2/3/9).
  Pad 5.5 is a UART0 pad in FIRM: LIKELY a test
  pad. Channel 9 = pad 1.0 (0x42 <= 0x320, 0x4B <= 0xAF0, 0x4C <= 0xF3C);
  channel 2 = pad 1.2, channel 3 = pad 1.1. GPIO inputs: pad 1.6 (stock "sd
  key", LIKELY SD detect), pad 1.5 ("jack key", LIKELY headphone detect),
  both active low with pull-up. CONFIRMED pads/thresholds (FIRM 0xd3579e,
  0xd116fc).
- ROM header check: magic "HLKJ" and header CRC16 at +0x5C over bytes
  0x00-0x5B (stock 0x22EA, recomputed: matches); bootloader image CRC16 at
  +0x14 (0xC0D4) checked before the jump. Header searched at flash 0, then
  0x1000. Any failure: the ROM loops in its probe (USB download reachable),
  no partial boot. CONFIRMED (0x3d088, 0x3cffc, 0x3d2ae). Header +0x2C bit 0
  (stock 1) = ROM UART0 logging. Progress/error code at 0x40000100 (0x1011
  bad magic, 0x1013 bad header CRC, 0x1053 bad image CRC, 0x1234 jump).
- Two ROM bypasses (meaning unknown): 0x4000000C nonzero -> jump via the
  word at 0x30000600 (LIKELY second-core start); 0x400F0060 nonzero -> skip
  the strap, boot flash. CONFIRMED that they exist (0x68, 0x3cc80).
- Bootloader order: (1) pad 1.7 held low ~2 s (5 reads, 500 ms apart) ->
  SD restore from `0:\restore.up`; (2) PMU boot reason 7 -> USB download
  (ROM USB stack, forever); (3) reason 6 -> SD update `0:\update.up`, then
  PMU reset; (4) load FIRM. If FIRM returns -> USB download. It checks
  neither the FIRM header CRC nor the partition-table CRC. CONFIRMED
  (0x8244dc, 0x820588, 0x820636). Partition table address from boot header
  +0x20 (0x3000 if 0 or unaligned).
- PMU bridge 0x400F7000 (same layout as SL6801): +0x104 command (0x40000060
  write / 0x40000061 read, | index<<8, bit 31 busy), +0x108 write data,
  +0x10C read data, +0x110 status. Boot reason = ((PMU[0x13] & 3) << 1) |
  (PMU[0x14] & 1); 7 = USB download, 6 = SD update; the bootloader clears it
  before acting. PMU reset: PMU[0x20] |= 0x80. Power-off: PMU[0x21] |= 3.
  The ROM itself reads no PMU flag. CONFIRMED (0x829fe0, 0x8223fc).
- Watchdog 0x40083000, SL6801 layout, refresh key 0x28000001 at +0x10. ms
  timer: 64-bit counter at 0x40082104/0x40082108. CONFIRMED (ROM 0xbc84, 0xbbb8).
  MEASURED 2026-12-14 in ROM USB: 0x40082104 counts at 1.000 MHz (10.63 M
  ticks in 10.63 s): a microsecond counter, not ms (ms = ticks / 1000).
  Clock registers in ROM USB: 0x40080064 = 0x08, 0x40080074 = 0x08 (LCD bit
  15 clear in both), 0x4008010c = 0, 0x40080030 = 0x70; LCDC regs all 0.
- Pad descriptor encoding as YP3_PIN: bank[19:16] pin[15:11] mux[10:7]
  level[6] dir[5:4] pull[3:0]. Bank bases 0x40081000, 0x40081040, 0x400f6080,
  0x400810c0, 0x40081100, 0x400f6000 (banks 0-5); per bank input +0x10, set
  +0x34, clear +0x38. CONFIRMED (ROM table 0x65004).

- **Boot reason 7 + PMU reset, measured 2026-12-14** (arb yp4 rom, payload
  OP_RESET from ROM USB, twice): the player leaves USB and is back in ~2 s
  as 301a:2800, serial 20220320000001 (the stock bootloader serving the
  ROM's USB stack). In that mode standard SCSI INQUIRY answers ("SMTLINK
  DEVICE 2.00", as in direct ROM mode), but every vendor command tried
  fails (flash_id: unexpected response; read_flash: 0 bytes; write_mem:
  unexpected status) and the first failing one wedges the mode: nothing
  answers until a hand reset. Consistent with the bootloader starting the
  ROM USB stack with usb_set_userfn(0) (no vendor-command handler). So
  reason 7 is NOT a return path for our tools; it serves some other (stock
  PC updater) protocol, unknown.
- Analyst (static, read from ROM, 2026-12-14; partial report, NOT yet
  measured): vendor dispatch is fixed in ROM and the same in both modes;
  the userfn hook (word 0x800F84) is 0 in both. CDB[0] must be exactly
  0xC0 (0xC1..0xFF = invalid command). Sub-command 4 calls a ROM
  branch-to-self and hangs in every mode. SRAM 0x8045D9 holds the pad 2.5
  level read by the strap path; ROM 0x4d84 turns it into the bulk max
  packet (1 -> 0x200, 0 -> 0x40) while the data paths work in 0x40 pieces.
  LIKELY cause of the reason-7 failure: the bootloader sets 0x8045D9 = 1,
  so that mode runs with 512-byte bulk packets. Test: compare the bulk
  wMaxPacketSize (lsusb -v) in the M-strap mode and in the reason-7 mode.
  MEASURED 2026-12-14: identical descriptors in both modes (USB 1.10, mass
  storage SCSI bulk-only, EP 0x81/0x01, wMaxPacketSize 64). The descriptors
  do not support the 512-byte theory; whether the ROM's internal
  packet-size word differs is untested (no payload can run in reason-7
  mode). Cause of the reason-7 failure still unknown.
- Consequence for the dev loop: the only way into the direct ROM USB mode
  measured so far is the M strap at reset. A dev build's return must either
  start the ROM's download path itself with the ROM's own vendor handler
  (open question for the analyst: which ROM routine and state), or the bench
  needs M held electrically. Neither is known to work yet.

- **Boot reason 0 + PMU reset, measured 2026-12-14** (arb yp4 boot from M
  mode): the player left USB and came back after ~8 s as stock: 301a:2800,
  serial 20221008000002, product "USB2.0 Device". Same IDs as ROM USB, a
  different serial: the serial check is what tells them apart. Stock UI
  on screen (seen by the user).

- **Software return to ROM USB, MEASURED 2026-12-14** (sl6806_return_to_rom,
  system-sl6806.c): first try, strap pad 1.9 driven low as a GPIO output
  and a jump to the ROM reset vector: the ROM booted flash (stock). In ROM
  USB pad 1.9 is on mux 3, so the ROM sets the pad up itself and our drive
  is lost; 0x400F0060 read 0 (not the bypass). Working: IRQs off, NVIC
  cleared, USB POWER.SOFTCONN (0x40040001 bit 6, set in ROM USB: POWER
  read 0x41) cleared for 0.5 s, VTOR = 0x800000 (the ROM's SRAM table),
  MSP = ROM vector 0 (0x806000), CONTROL = 0, IRQs on, then call the ROM's
  probe 0x3cbec in a loop. A new ROM device (serial 20220320000001)
  enumerates ~2 s later; state, load and verify (flash commands) all work
  there. Repeated 3 times in a row. The image must stay intact while the
  probe runs (it lives at 0x810000+, the ROM below 0x806000).
- MUSB-style USB controller at 0x40040000 (FADDR byte 0 = the host's
  address, POWER byte 1). (measured)

Ways back, in order of robustness:
1. M + USB at power-on (ROM strap; survives any flash content).
2. A broken boot header or bootloader CRC -> the ROM stays in its probe.
3. Our firmware: PMU reason 7 + PMU reset -> bootloader USB download (needs
   the stock bootloader intact), or a FIRM that returns.
4. Stock bootloader SD restore (pad 1.7 held ~2 s, `restore.up`).

### Open questions (flash / boot chain)
- What drives pad 1.7 (bootloader SD restore; no key found on it). Unknown: 0x400F0060 and 0x4000000C after a PMU/watchdog reset, pull
  code 8, pad 2.5 and 5.5 on the board, USB status bits 16/17 at 0x40040300.
## SD host (clean-room analyst + measured, 2026-12-15)
Analyst fact sheet re-yp4/out/sd-facts.md (addresses and full sequences).
**MEASURED working 2026-12-15** (sd-yp4.c, reads): a 64 GB SDHC card comes
up in 40 ms, sector 0 is a valid MBR, 1 MiB reads in 210 ms (4.9 MB/s) at
12 MHz on 4 lines. Writes MEASURED working (sdtest=write, in the gap
before the first partition, left as zeros): 1 block 0.68 ms, 63 blocks
10.2 ms (~3.1 MB/s), read back identical.
- Two identical DesignWare-MMC-like hosts. The card is on **host B,
  0x40004000** (MEASURED: CMD8 echoes 0x1AA there; `arb yp4 sd-probe b`):
  gate id 0x2B (0x40080074 / 0x40080064 bit 11), card clock selector
  0x40080084, IRQ 45, pads 3.1-3.6 mux 0xB. Host A (0x40003000, gate id
  0x24, selector 0x40080080, IRQ 44, pads 1.12-1.17 mux 2) is the stock
  bootloader's; unused here.
- Pads (bank 3, mux 0xB): 3.4 drive 3 pull A2/B0; 3.5 drive 2 A2/B2;
  3.1, 3.2, 3.3 drive 3 A2/B2; 3.6 drive 3 no pull. Pin roles unknown
  (GUESS 3.6 CLK, 3.4 CMD). No card power switch.
- Card clock selector: bit 0 on, bit 4 source (0 = 24 MHz crystal, 1 =
  clock id 8 = PLL/2, rate unknown; needs 0x40080030 bit 5), divider d:
  d <= 16 -> [19:16] = d - 1, else [19:16] = d/8 - 1 and bit 8. Change:
  off, source and divider, short wait, on; then redo the controller set-up.
  Used: crystal /64 (375 kHz) to identify, crystal /2 (12 MHz) to transfer.
  Stock transfers at source 8 /4 (/2 after a high-speed switch).
- Controller set-up: +0x00 |= 7, wait bits 2:0 clear; +0x00 [31:30] = 1
  (identify) or 3 (transfer); +0x04 = 0x80200000 (update clock), wait bit
  31 clear; +0x34 = 4; +0x4C FIFO thresholds 0x20070008 (identify) or
  0x1003000C (transfer); +0x64 = 0xFFF; +0x100 |= 2; +0x14 = 0xFFFFFF40;
  +0x18 bit 0 clear (1-line); +0x00 = mode. 4 lines: +0x18 bit 0 after
  ACMD6.
- Registers: +0x04 command (bit 31 START), +0x08 argument, +0x0C block
  size, +0x10 byte count, +0x14 timeout, +0x18 bus width, +0x2C interrupt
  mask, +0x34 events (write 1 to clear: bit 2 command done, 3 data done, 6
  response CRC, 8 response timeout, 9 data timeout, 14 auto-stop done;
  errors 0xBFC2; bit 13 = the card's busy time after a write ended, which
  can arrive during the next command (MEASURED: a CMD13 after an auto-stopped
  write saw it): not an error there; bit 16 set on every reply, meaning
  unknown), +0x38..+0x44
  response (+0x44 most significant), +0x48 status ([16:11] last response
  index), +0x80/+0x84/+0x88/+0x8C/+0x90 descriptor DMA (control |= 0x83,
  poll demand, first descriptor, status bit 1 RX done / bit 0 TX done,
  interrupt enables = 3), +0x200 data FIFO.
- Command words (START included): CMD0 0x8000A400, CMD2 0x800025C2, CMD3
  0x80002543, ACMD6 0x80002546, CMD7 0x80002547, CMD8 0x80002548, CMD9
  0x800025C9, CMD13 0x8000254D, CMD16 0x80002550, CMD17 0x80002351, CMD18
  with auto-stop 0x80003352, CMD24 0x80002758, CMD25 with auto-stop
  0x80003759, CMD55 0x80002577, ACMD41 0x80002569 (arg 0xC0100000).
- Descriptor (16 bytes): up to 8 blocks: w0 = 0x10, w1 = bytes, w2 =
  buffer, w3 = the descriptor's own address; OR 0x80000000 (owned by the
  host) into w0 after the command, then +0x84 = 1. Before: +0x00 |= 4
  (wait clear), +0x80 |= 0x83, +0x90 = 3, +0x88 = descriptor, +0x2C = 0x300
  (| 0x4008 multi-block, | 8 single write), +0x00 |= bit 25. Read done:
  +0x34 bit 3 (and 14 with auto-stop) and +0x8C bit 1. After: clear +0x00
  bit 25 and +0x80 bit 7.

## LCD DMA (clean-room analyst + measured, 2026-12-15)
Analyst fact sheet re-yp4/out/dma-facts.md (FIRM addresses there).
**MEASURED working 2026-12-15** (lcd-yp4.c): picture correct, a full-screen
update 17.8 ms by DMA (94.6 ms by PIO), ~56 frames/s.
- General DMA at 0x40001000, 8 channels of 0x40 bytes (the SL6801's
  layout), channel n raises IRQ 60 + n, no global registers. Clock gate id
  0x21: set 0x40080074 bit 1, then 0x40080064 bit 1, wait for 0x40080064
  bit 1 to read 1 (MEASURED: without the second write it never does; in
  ROM USB 0x74 bit 1 is already set, 0x64 bit 1 is not).
- Channel words: +0x00 control (config bits in mask 0x633BF3BF, bit 30
  enable, bit 29 LIKELY pause), +0x04 source, +0x08 destination, +0x0C
  count ([17:0] bytes, top byte two burst-like fields), +0x20 interrupt
  mask (bits 1:0 enable the two status interrupts), +0x24 status (write 1
  to clear; bit 1 complete, bit 0 half). Width codes 0/1/2 = 8/16/32 bits;
  bits 7 and 19 LIKELY address increment.
- LCD channel (stock uses the first free, 0): config 0x002091A0 (memory,
  16-bit, incrementing, to request 9, 32-bit, fixed), count top byte 0x73,
  interrupt mask 0x00080002, destination the FIFO 0x400D9030.
- LCDC for a DMA pixel transfer: +0x20 [21:20] = pixel size (1 = 2 bytes;
  then the controller sends a pixel's high byte first: MEASURED, stock and
  we stream plain little-endian RGB565), set for the frame and cleared
  after; window and RAMWR by PIO first. Per chunk: +0x28 = pixels - 1;
  +0x20 data-only write (bit 1, [3:2] = 2); wait +0x14 bits 30:29 clear;
  +0x10 [16:8] = 1, bit 31, bit 19 (+0x10 = IRQ 74 enables, bit 19 FIFO
  from DMA); start the channel; +0x20 bit 18, then bit 0. Done = +0x14 bit
  31 (write 1 to clear). Chunks of up to 0x10000 bytes, each a multiple of
  8 bytes (a 480-byte row always is).

## USB device (clean-room analyst + measured, 2026-12-17)

usb-yp4.c (board side) with the YP3's driver (sl6801/yp3/usb-drv-yp3.c, usb-pio-yp3.c).

- The SL6801's MUSB core: base 0x40040000, same register map, IRQ 41 (controller) and 42 (DMA),
  DMA channel 0. Stock and the ROM differ from the SL6801 only in the set-up below.
- Gate 0x23: 0x40080074 bit 3, then 0x40080064 bit 3, then poll the latter. PHY clock 0x47:
  0x4008001c bit 16 (24 MHz crystal). No PMU rail. 0x40080084 is the SD clock here: not USB.
- 0x40000000 bits 0, 2, 6 cleared. Pads 1.10/1.11 on mux 0xF, no pulls.
- PHY words in the +0x300 page: +0x344 bits 1:0 and +0x324 bit 1 cleared; +0x310 bit 0 set
  (device role), then 50 ms; +0x334 bit 0 and +0x314 bit 0 set right before SOFTCONN. Touch them
  only with the gate and the clock on.
- POWER.HSEN cleared: full speed, 64-byte bulk. MEASURED: the PC reports 12 Mbit/s. Stock's
  firmware sets HSEN (high speed); not tried.
- MEASURED state left by ROM USB (M + plug): +0x314 0xd, +0x334 3, +0x310 0x10000d, +0x324
  0x18000000, +0x344 0, 0x40000000 = 0x20, 0x4008001c = 0x10000, POWER 0x41. The driver saves
  these and puts them back before the return to ROM USB, which then works.
- MEASURED on a Linux PC: FLAC files read back and decode clean, ~1 MB/s; 25 files (584 KB)
  written in 3.4 s, identical after a remount; the player attaches again after a power dropout.
- Cable presence is PMU 0x2A bit 2, polled with each battery sample (Power, below).
- Mass storage takes 33 KB of heap. With a song loaded that came out of the playback buffer, which
  stayed small: the file ring (40 KB) was below the guard (52 KB), FLAC's request could never be
  met and the codec waited forever. Playback now allocates its buffer again at each start from
  stopped (playback.c, AUDIO_BUFFER_REGROW).
- Run config: usb=storage | usb=1 (charge only); unplug=N takes the "cable" out after N s and then
  starts play=; plug=N with it puts the cable in after N s, with play= playing from boot.

## Keys and the key ADC (clean-room analyst + measured, 2026-12-15)
Analyst fact sheet re-yp4/out/keys-facts.md (FIRM addresses there).
Measured with `arb yp4 adc` (ROM USB) and the bring-up image (button-yp4.c).
- ADC at 0x40096000 (as the SL6801). Clock: set 0x40080078 bit 20, then
  0x40080068 bit 20, wait for 0x40080068 bit 20 to read 1. Bring-up:
  +0x10 = 0, +0x18 = 0, +0x0C = 0, +0x04 = 0x2A800, +0x00 = 0x80180000,
  wait; per key channel: config +0x20+ch*0x10 = 0x0FFF33A0, 4-bit mode
  field (+0x10 ch0-7, +0x18 ch8-11) = 0xE, set +0x0C bit ch and +0x00 bit
  ch; pads to mux 0xF, drive 0, pulls 0. Sample: +0x24+ch*0x10, 12 bits,
  converts continuously (no trigger). IRQ 20 (status +0x14/+0x1C, write
  back to clear) not needed: keys are polled. MEASURED working.
- Ladders, key = the first band the sample is BELOW (strict <; the earlier
  "<=" was wrong): ch0 (pad 1.9): < 0x3E8 M, < 0xAF0 Back, < 0xF3C Up.
  ch9 (pad 1.0): < 0x320 Down, < 0xAF0 Left, < 0xF3C Right. Idle 0xFFF in
  Rockbox (0xFDA/0xFFF in ROM USB). MEASURED: M 0x023-0x046, Back
  0x801-0x824, Up 0xD60-0xD7F, Down 0x021-0x045, Left 0x800-0x828, Right
  0xD62-0xD9F. Channels 2 and 3 (pads 1.2, 1.1) unused (float ~0x550).
- Centre of the d-pad = the PMU power key, not on the ADC. PMU 0x31 bit 6
  (0x40) = pressed, bit 4 (0x10) = released, write the bits back to clear.
  MEASURED. MEASURED 2026-12-15: a press held past 0.94 s gives 0x20 (long
  press), at 1.92 s 0x04, and then NO release event; the key's level is PMU
  0x2A bit 1 (set while down, clears on release, both holds). 0x3F changes
  with the press time (LIKELY the PMU's press counter). Bits 6:2 are events
  (stock enables 0x7c): clear them all, or 0x04 is read again every scan. A longer press in ROM USB reset or switched the player off
  (LIKELY the PMU's own long-press power-off; the player then needed M +
  plug in). Stock: long press 740 ms, repeat from 1000 ms every 260 ms.
- GPIO detects, mux 0 with pull A=2 B=2 (pull-up), active low: pad 1.6 SD
  card in (MEASURED low with a card in), pad 1.5 headphones in. Pad 1.7 is
  read only by the stock bootloader (SD restore when held ~2 s); no key
  seen on it (all seven keys accounted for).

## Power: charger, battery, VBUS (clean-room analyst + measured, 2026-12-14)
PMU indices go through the bridge at 0x400F7104 (above). Evidence = FIRM CPU
addresses (0xc0xxxx) unless noted. Measured with yp4-triage/pmu.py (a
bridge stub run from the ROM buffer) and chargetest.sh, in ROM USB mode.
- **Measured 2026-12-14**: the bridge works as described (command readback
  matches, status 0). Found in ROM mode after M + plug-in: 0x13=0x28,
  0x14=0x34, 0x15=0x87 (analyst expected stock 0x84), 0x16=0x9D, 0x17=0x10
  (charger OFF), 0x2A=0x4C (VBUS bit 2 set, bit 6 set), 0x30=0x08 (vbus-in
  event pending), 0x47=0x00. Stock's charger settings were still in place.
- **0x17 bit 2 = charger, CONFIRMED by measurement**: battery 4047 mV off ->
  4161/4175/4175 mV at 5/15/30 s on (~+120 mV step under charge current) ->
  4061 mV 10 s after off.
- Battery read CONFIRMED by measurement only as stock's one-shot: 0x47=0x01,
  0x30 bit 0 sets (sample done), 0x47=0x11, read 0x2E, 0x47=0, write 0x30=1
  (clears bit 0 only; bit 3 stayed). Setting 0x47 bit 4 alone (no bit 0)
  reads 0. 0x2E bit 7 was set once while charging (0xE1); meaning unknown,
  mask it (raw & 0x7F).
- Charger on/off: PMU 0x17 bit 2 (set = on), read-modify-write, as SL6801.
  Stock: on at PMU init if 0x2A bit 2, on at "vbus in", off at "vbus out" and
  "battery full". (0xcb581c, 0xcb5e8a, 0xd0fbb4) Other 0x17 bits at init:
  bit 4 set, bit 0 cleared, bit 3 undefined in stock. Roles unknown.
- Charge current: PMU 0x16, bits 6:0 code, bit 7 range: 1 -> (code+1)*5 mA,
  0 -> (code+1)*2 mA. Stock: 0x9D = 150 mA. (0xcb5858, 0xd3c890)
- PMU 0x15 = 0x84 in stock, LIKELY termination current 10 mA (same
  encoding as the 2 mA range). (0xcb56ea)
- PMU 0x14 written whole, stock 0x34: bits 6:5 from {4000,4250,4600,4800} mV
  (stock 4250, LIKELY charge voltage), bits 4:3 = (mV-3100)/100 (stock 3300;
  role unknown), bits 2:1 = 2. CAUTION: bit 0 is a boot-reason bit
  (bootloader), so a whole-register write clears it. (0xcb56c6)
- PMU 0x13 = (old & 7) | 0x28, 0x1C = (old & 4) | 0x23 at stock init; roles
  unknown. (0xcb56fc, 0xcb5764)
- Battery: set PMU 0x47 bit 4, read 0x2E, clear bit 4; mV = 2800 +
  14.173 * (raw & 0x7F), same as SL6801 (not checked against a meter). One-
  shot variant: 0x47 = 0x01, poll 0x30 bit 0 (LIKELY sample done), set bit 4,
  read 0x2E, 0x47 = 0, write 0x30 = 1. (0xcb58b8, 0xcb58fe) No SAR ADC used.
- VBUS: PMU 0x2A bit 2 = present; bit 2 clear + bit 6 set = "vbus mid".
  (0xcb5b2a) No charging/charge-done status bit is read by stock.
- Events: 0x30, 0x31, 0x4A; read, write the value back to clear. 0x30: bit 1
  battery full, 3 vbus in, 4 vbus out, 7 vbus mid in, 6 vbus mid out; 0x4A
  bit 0 vbus undervoltage; 0x31 bits 4-6 power key. Masks (inverted): 0x19
  for 0x30, 0x1A for 0x31, 0x4B for 0x4A. (0xcb5a80, 0xcb5a20)
- **Corrections, 2026-12-15 (re-yp4 power-facts.md)**: 0x14 bits 6:5 are "r_vil" (4000/4250/
  4600/4800 mV, stock 4250; LIKELY the VBUS input DPM limit), not the charge voltage. 0x15:
  stock computes 0x84 (0x87 seen on the device). Stock masks "vbus mid in/out" and vbusuv and
  never acts on them; it switches the charger only on the vbus in/out events (no delay, no
  other register), off at battery full, and on again from a 2 s timer when VBUS is in and the
  battery <= 4151 mV. Stock's first PMU write at boot: 0x03 bits 4:3 = 1 (4150/4400/4750/4900
  mV scale, meaning a GUESS); MEASURED 0x03 = 0x14 before (field 2), no effect on VBUS.
- MEASURED 2026-12-15 (power-yp4.c, VBUS = 0x2A bit 2 polled with each battery sample): on a
  wall charger USB power reads in and charging stays on, steady; unplugged it reads out. On a
  PC port: 0x2A fades 0x4C -> 0x48 (vbus mid, a "vbus out" event) -> 0x08 ("vbus mid out")
  with the cable in, seconds after the charger goes on, in dev runs AND on a normal boot
  (MEASURED with the log on the panic screen; an earlier "charges steadily" was the first
  seconds). Some runs stay "in". A loose cable logs the same (2026-12-17) and may be the cause of
  some or all; otherwise UNKNOWN (port current limit, the host's port power,
  the PMU's input settings). Battery reads 4100-4190 mV here.
- MEASURED 2026-12-15, the hang and panic on a long centre press: with USB power faded to
  "out", the hold powered off; the long press's release was never seen (above), so Rockbox's
  safety net (button.c, POWEROFF_COUNT * 10 repeats) called power_off() from the tick, whose
  sleep() switched threads inside SysTick: the tick stopped (frozen screen) and a thread
  later hit queue_wait in exception 15 ("Incorrect CPU mode ... 0x0f"). Fixed: the key's
  level decides its release, and power_off() never sleeps outside a thread.
- ROM never uses the PMU command interface; the bootloader writes only PMU
  0x00, 0x0A, 0x0D, 0x0F, 0x13, 0x14, 0x20, 0x21, 0x4D, 0x79. So in ROM USB
  mode the charger is however stock (or a PMU reset) left it, and nothing
  supervises it. LIKELY. Reset default of 0x17 bit 2: unknown.

## Codecs from flash (XIP, 2026-12-15)

As on the YP3 (firmware/target/arm/sl6801/xip-codecs/): codecs too big for the 128 KiB arena
keep code and rodata in a flash area, flash 0x100000-0x1bb000 (CPU 0xd00000, inside the FIRM
slot; the core is limited to 0x20000-0x100000, it uses ~431 KB). `make xipcodecs` builds
lib/rbcodec/codecs/xip/codecs.flash; arb writes it with the core (changed sectors only) and on
install. AAC: 97 KB of flash, 40 KB RAM image + 60 KB bss in the arena, 28 KB heap. The YP3's
playback and codec fixes apply through SL_PORT_FIXES (both configs).

## Audio (clean-room analyst + measured, 2026-12-15)

Analyst sheet: re-yp4/out/audio-facts.md (static, stock FIRM). The codec block, audio PLL, gates and analog
section match the SL6801's; the data path does not.

- Codec at 0x40009000 ("C+n"), IRQ 30; gate 0x25 (codec), gate 0x20 (codec RAM, on only while
  C+0x400..0x5ff is cleared with 0x40000020 bit 2 set); clock id 0x13 = 0x40080088 bit 0; 0x400f70d8 bit 1
  set at init (meaning unknown). Reset strobe: C+0x000 bit 28 for 1 ms.
- No data port and no general DMA: the codec fetches samples from RAM itself. Per transfer: C+0x10c =
  address, C+0x108[31:16] = bytes (multiple of 4, at most 65532), C+0x104 = ((3*bytes/4) << 16) | 1.
  C+0x108 bit 4 = enable, bit 2 = 16-bit samples; status bits are cleared by writing the word back.
  Stop: C+0x120 = 0x80000777, C+0x104 |= 4, clear C+0x108 bit 4. MEASURED 2026-12-15:
  - bit 8 = transfer done: 22.4 ms into a 23.2 ms transfer; 16 bytes: 2 us.
  - Starting the next transfer on bit 8 (polled) leaves no gap: 20 x 1764 bytes took 199.2 ms for 200 ms
    of audio; 20 x 4096, 463.6 ms for 464.4 ms.
  - bit 10 fires once (5 ms into a 4096-byte transfer) and not again in a chain: not usable for queuing.
- Audio PLL 0x40080010/14: f = 24 MHz * (N + 1 + F/2^17) / 4; 44.1k family N=2 F=0x186c2 (22.5792 MHz),
  48k family N=3 F=0x3126 (24.576 MHz); enable 0x40080010 bits 31:30, lock bit 28. DAC rate code
  C+0x100[11:8] (44.1k = 8, 48k = 7), channel mask [22:20] = 3 (headphone L/R), handshake C+0x114 bit 1.
- Headphone outputs: ch0/ch1, powered up only after the DAC runs on silence (pop avoidance); trims from
  the efuse word 0x4009902c (gate 0x58). Digital volume C+0x138/0x158/0x178 bits 8:0 (0 = unity; step
  size unmeasured). Analog gain C+0x30 stays 0.
- Jack detect pad 1.5 (low = plugged). A speaker amp enable on pad 3.0 (high = on) exists in stock's
  model; whether the YP4 has a speaker is unchecked.
- MEASURED 2026-12-15: a 1 kHz tone at 44.1 kHz plays clean on the headphones (by ear), 101 transfers/s
  of 1764 bytes; the IRQ handler takes 0.18 ms.
- MEASURED 2026-12-15: a 24-bit FLAC from the card plays clean (by ear) for a minute: no PCM starvation,
  each transfer starts at most 68 us after the last one's audio ends. The driver copies each chunk into
  its own pair of 2 KiB bounce buffers first: the PCM core may reuse a buffer as soon as it is asked for
  the next, and the next is needed while the codec still reads the current (without the copy: noise).
- MEASURED 2026-12-17, choppy sound and dead keys in Now Playing: a 96 kHz/24-bit FLAC (3.4 Mbit/s)
  played from its album folder. The file buffer (59 KB with Bluetooth on) never reaches the
  low-buffer watermark, and each low-buffer event tried to load the next track again: audio
  thread 60% of the CPU, song 7% slow. No retry now until the decoding track is all in
  (playback.c): audio thread 0%, next track follows with no gap. A one-song playlist
  doesn't show it: test with a folder.
- Now Playing with a theme's peak meter redraws all the time: idle ~8-17% against 74% in the
  menus. Most of it is yielding while the LCD DMA runs, so other threads get the CPU.
- Memory: the PCM ring must be set (TARGET_PCM_BUFFER_SIZE 32 KiB); the default (one second, 176 KB)
  is more than the 175 KB the audio buffer gets with the default theme.
- Code speed from XIP flash: a loop over 882 samples took 5.7 ms (about 400 cycles per sample at
  64 MHz) with the codec idle; 169 us once the flash cache is on (Flash cache, below).

## Flash cache (clean-room analyst + measured, 2026-12-15)

- The block at 0x30000800 is a read cache in front of the flash window. Stock's order (xip-facts Q2/Q9),
  from SRAM, no waits: 0x30000804 clear bit 2, bits 28:20 = 0x1ff (4 KiB), clear bit 3; 0x30000800 clear
  bit 1, then = 1; 0x30000804 clear bit 1, set bit 0. Reads back cfg 0x1ff00001, ctrl 1.
- MEASURED (xip=bench, 10 x 2048 samples from flash): 162.5 ms off, 4.5 ms on, about 36x; about
  14 cycles per sample at 64 MHz.
- On at reset (crt0, after the quad setup); off again before returning to the ROM, whose flash writes
  then run uncached. Writing the slot and running the new image afterwards works (measured).
- Window size: SFC+0x24 bits 6:4, 128 KiB << n. ROM init 0 (128 KiB), stock bootloader 0x30 (1 MiB),
  stock firmware 0x50 (4 MiB). MEASURED 2026-12-15: at 0x30 every read from flash 0x100000 up returns
  0xff (the flash itself verified intact by sector CRC); at 0x50 all of it matches the dump; the read
  cache makes no difference. Start-up writes 0x50.

## Bluetooth (clean-room analysts + measured, 2026-12-15)
- Stock runs its own software BR/EDR + BLE controller inside FIRM on CPU0; "BT v1.0.1" is its host
  stack's version, not a separate image. HCI between them is in software only. (analyst, bt-facts)
- Hardware is the SL6801 family plus a BLE core: BT baseband core 0x40020000 (IRQ 26), BLE core
  0x40028000/0x40029000 (IRQ 29), exchange memory (EM) 0x40030000, RF 0x40010000/0x40011000. The RF
  register-file table and the eFuse RF trim rule match the YP3 port's. (analyst)
- The boot ROM holds a dormant BR/EDR controller (ROM 0x12000..0x37fc0), the same design and nearly
  the same build as the SL6801 ROM controller the YP3 port runs: YP3 ROM addresses map at -0xdffc
  (one at -0xe000), RAM at -0xe0 (BSS) / +0x28 (data). No HCI layer, no start-up code: the host
  supplies both, as on the YP3. Its RAM is 0x800608..0x800697 (ROM-initialised) and
  0x80129c..0x804548, below our image (0x810000). (analyst, bt-rom-facts)
- EM is at least 32 KiB: 0x40030000..0x40037fff holds two address-unique patterns with no errors
  or mirroring, after the BT clocks are on (gate 0x22, clock 0x29, selector 0x1d). The ROM
  controller's layout needs up to 0x4003640c (0x400369d0 with its LE part): it fits. (measured,
  dev-yp4.c `xmem=probe`)
- The ROM controller and the radio run on the YP4 through the shared YP3 driver (sl6801/yp3/bt-ctrl,
  bt-hci, bt-rf; addresses through BT_ROM()/BT_RAM(), chip values in sl6806/yp4/bt-target.h, glue in
  bt-yp4.c). The radio differs from the YP3's in three values only (analyst, re-yp4 bt-rf-diff): PSMP
  at 0xffc000, freq_drift into 0x400f7090 [11:4], RF 0x280 = 0x0f0ea000. Measured 2026-12-15
  (dev-yp4.c `bt=version`): bring-up with full calibration 4.8 s; AHB 32 MHz so the RF timebase
  0x01100000 is right; PSMP walks, bt_addr (6 bytes) and freq_drift (2) found and programmed;
  HCI_Reset, Read_Local_Version (HCI 6, rev 0x270f, LMP 6), Read_BD_ADDR (set) and Read_Buffer_Size
  (ACL 1021 x 9, SCO 255 x 4) answer with status 0; NVIC line 56 idle beforehand and works as the
  scheduler line.
- On air (measured 2026-12-15, dev-yp4.c `bt=scan`: inquiry + page scan as "yp4-rockbox-test", accepting
  connections, PC BlueZ adapter at desk range): the PC's scan finds the name; `bluetoothctl connect`
  pages it, Connection_Complete status 0, Max_Slots_Change, then the PC's first L2CAP signalling
  (Information Request, Connection Request for SDP) arrives as ACL data; with no host to answer, the
  PC disconnects (reason 0x13).
- Command-interface hook slots (analyst, re-yp4 bt-hook-facts): slot 0 is "ACL handle released" (r0 =
  the handle, 0x80 | link), called on every link teardown after the ROM has queued
  Disconnection_Complete and before its own clean-up; the return value is ignored. The stub (log
  only) leaks nothing. Slots 3..7 are Host_Number_Of_Completed_Packets, Write_Voice_Setting,
  Host_Buffer_Size, Set_Event_Filter, Set_Event_Mask (the stub logs Set_Event_Mask at start-up:
  r0 = a pointer, from ROM 0x343d3); with the stub they report success and change nothing.
- The generic host stack runs on it (HAVE_BLUETOOTH). A2DP to a PC (arb bt-peer pcsink, BlueZ,
  NoInputNoOutput agent; dev-yp4.c `bt=a2dp btpeer=ADDR`), measured 2026-12-15: stack on in 90 ms
  with a cached calibration (4.8 s without), connect + SSP pairing + AVDTP set-up 3.4 s, SBC 16
  blocks 8 subbands joint stereo, bitpool raised 35 -> 51 as the link allowed, 5 frames per packet.
  The PC's recording of a 1 kHz -20 dBFS tone: -23.0 dB RMS, 100% purity, 14 s, one 75 ms gap 0.5 s
  in (the stream's start: 92 ms behind, then 0).
- A2DP, 4-minute runs (225 s recorded, desk range, PC laptop adapter), measured 2026-12-15: the tone's
  median is exactly 1000.0 Hz (the +0.16% of a 15 s run is the PC's resampler settling over its
  first seconds); the player sends 689 packets per 10 s throughout (44.1 kHz) and waited for
  controller buffers in only one 10 s interval per run. Gaps the PC records: at TX power 0x12 (the
  YP3's) 85 and 107 ms (plus two of 1 ms); at 0x18 (stock SL6806's, now used) 75 and 63 ms. No
  clear difference; the player is never behind, so they arise on air or in the PC (its adapter
  shares the antenna with Wi-Fi on many laptops; PipeWire buffers little). To compare: the YP3 or
  stock YP4 in the same place, and a real headset.
- A2DP to a real headset (Pro X, measured 2026-12-15, dev-yp4.c `bt=a2dp btsrc=play` with a 192 kHz
  FLAC playing): 3 minutes, no dropouts by ear; the player never behind, no waits after the
  first 10 s, 5-7 of 9 controller buffers free, bitpool 46 (the headset's highest). Bluetooth
  on during playback needs the playback buffer to shrink (TARGET_AUDIO_BUFFER_RESERVE, as on the
  YP3; upstream's 256 KiB is more than the YP4's ~168 KB buffer, so bt_power() failed). Connecting
  took 33 s: the first attempt's security set-up failed (0x22, LMP response timeout), the
  controller refused the Disconnect (0x0c), the stack restarted it, then the headset connected to
  us, paired, opened HFP and A2DP. The headset refused AVRCP (L2CAP result 4).
- Bluetooth from the menus (2026-12-15, keys `D D S 800 D D S 800 S`, run config menulog=1): the
  power item turns it on, auto-connect brings the Pro X back, Resume Playback then streams to it.
  Playback started after Bluetooth panicked (audio_reset_buffer OOM) with 154 KB free: the free
  space was a hole below Bluetooth's pinned top blocks and buflib_allocatable() counted it without
  the block header. The YP3's two buflib fixes now apply to every HAVE_CORE_ALLOC_TOP target.
- SysTick must be the least urgent interrupt (2026-12-17). At its reset priority (0) the tick's SBC
  encoding held off the Bluetooth core's IRQ 26, and with two or more ACL packets queued the
  controller sent some twice or not at all: of 45 echo requests sent while streaming, 1-10 got no
  answer and 0-11 more than one. The Pro X then often refused AVRCP (result 4: its own attempt hung
  on a lost SDP packet), so its volume stayed where it was. With SHPR3 SysTick = 0xff, as on the
  YP3: 720 echo requests in 4 runs, each answered once; AVRCP and HFP open every time.
- Connect times with the HCI trace (dev-yp4.c bttrace=1: codes, statuses, IO capabilities; never an
  address or a key), Pro X, measured 2026-12-15: reconnect with the stored key 0.66 s to streaming
  (page 280 ms, authentication 44 ms, encryption 63 ms); fresh pairing (btforget=1) 1.2 s: SSP Just
  Works, both sides IO capability 3 (NoInputNoOutput), auth requirements 4, pairing done 0.38 s after
  the page; AVRCP opened and the headset reported its volume. The 30 s stall of the first session
  (Authentication_Requested ended by 0x22) did not recur: intermittent, cause not known.
- Stock A2DP: SBC only, joint stereo, 8 subbands, 16 blocks, bitpool 35, 44.1 kHz; the SBC encoder is
  in the ROM (0x5b0b0 create, 0x5b80c encode). EDR 2 Mbps in stock's features, 3 Mbps unknown.
  CPU ceiling 192 MHz at 1080 mV. (analyst)

## Panel (clean-room analyst fact sheet, 2026-12-14)
- **MEASURED 2026-12-14 (arb yp4 lcd, ROM USB, payload/lcd.c): the panel
  works with these facts.** Pads, clock steps, controller words, pin select,
  reset pulse and init table as below, PIO only: all 90 init transfers and
  the 35,520 pixel transfers completed (PIO full screen ~0.7 s incl. USB);
  bars visible. From SRAM (Rockbox lcd-yp4.c, PIO, CPU 64 MHz, measured
  2026-12-15 in the dev log): lcd_init 261 ms (incl. the reset and init
  delays), a full-screen lcd_update 94.6 ms by PIO; 17.8 ms by DMA (below).
  Backlight: pad 1.3 as GPIO output HIGH = on (dark before,
  bars visible after; seen by the user). +0x20 [21:20] = 0, pixels sent
  high byte first.
  Picture check (user, screen held normally): bands red, green, blue, white
  top to bottom and the yellow 0xffe0 square at the top left, so MADCTL 0x48
  gives the upright orientation with (0,0) top left, colour order is right
  and RGB565 high-byte-first is right.
Trust: "stock" = read from stock firmware by the analyst; GUESS = inferred.
Analyst notes (dirty side): scratchpad lcd/ (not in any repo).

- **The visible display has rounded corners** (user, 2026-12-14): the panel
  itself, not only the case. MEASURED (bring-up `lcd=corners`, colour bands
  along each edge, photos): all four corners alike; the edge row/column is
  visible from ~56-63 px from the corner, the row/column 6 px in from ~44
  px; fits a circle of radius ~60-64 px. Hidden width at depth y for r = 64:
  y 0: 64, 6: 37, 12: 27, 20: 18, 32: 9, 48: 2 px. Column 0 and row 0 are
  visible mid-edge: no offset (the cut-off panic text was the corners).
  The UI insets (config/yp4.h) follow from r = 64: status bar 4 px down and
  44 px in, UI viewport 14 px in and 20 px from the top and bottom edges.
- Panel: GC9307, 240 x 296, column/row offsets 0. Stock installs it as a
  fixed choice; its ID read (DCS 0xDC, 4 bytes) is printed, not compared.
  The ST7388 code is bootloader-only, for a different 320 x 385 panel. (stock)
- Controller: LCDC at 0x400d9000, the SL6801's LCDC register layout
  (SL6801 base 0x40095000; see lcd-yp3.c's register comments). (stock)
  - +0x08 bit 0 = 1 (the YP3 uses 0; GUESS: serial interface mode).
  - +0x00 = 0. +0x04: bit 3 = 1; bits 1, 2, 5, 6 = 0.
  - +0x20: [11:10] = 3, [21:20] = 1 at init, bits 4, 16, 17 = 0, [15:12] = 0.
    [21:20] = pixel size, 1 = 2 bytes, for DMA pixels; 0 for commands (see
    LCD DMA: then the controller sends a pixel's high byte first, MEASURED).
  - +0x20 bit 18: set while CS stays low across chunks of one transfer. GUESS.
  - Pin select: +0x40 = 0xbbbbbbbd, +0x44 = 0xbbbbc1b0.
  - +0x80/+0x84/+0x88: a descriptor engine (+0x88 = list, +0x84 bit 0 = go).
    GUESS; not needed for PIO.
  - IRQ 74, DMA request 9 (as the SL6801), FIFO 0x400d9030 = DMA destination.
- Clock (stock): clear bit 15 of 0x40080064 and of 0x40080074; 100 us; clear
  both again; 100 us; set 0x40080074 bit 15, then 0x40080064 bit 15
  (GUESS: reset, then gate). Then clock 0x3f at 0x4008010c: clear 0xf10,
  set 0x210 (source bit 4, [11:8] = 2: clock 8 / 3), then set bit 0.
  Clock 8 = clock 0x40 / 2. Rate ~32 MHz if clock 0x40 is 192 MHz (GUESS).
  Whether clock source 8 is on in ROM USB is unknown (the YP3 had to switch
  it on, CLK_ROOT bit 5; this init never does).
- Pads (stock): bank 4 pins 0, 8, 10, 11 = mux 7 (bus); off = mux 0xf.
  Signal names GUESS from the pin-select fields: 4.0 SCK, 4.8 SDA, 4.10 D/C,
  4.11 CS. No pin-enable register and no PMU write on the LCD path.
- Reset: bank 4 pin 15, GPIO (mux 1), active low. Pulse: high, 10 ms, low,
  10 ms, high, 120 ms. (stock) A camera driver in stock also drives 4.15.
- Backlight: PWM block 0x40084000, channel 0 at +0x20 (+0x20 per channel);
  duty: wait for +0x00 bit 28 clear, write +0x04 = period << 16 | duty;
  period 48000, duty = percent x 480, default 60 %. Clock gate 0x44. Pad
  bank 1 pin 3, mux 4 (GUESS: the PWM driver's default pad). Polarity unknown.
- Init (stock, 1 data byte per write; cmd | data):
  fe | ef | 36 48 | 3a 05 | 84 40 | 86 98 | 89 13 | 8b 80 | 8d 33 | 8e 0f |
  b6 00 00 24 | e8 13 00 | ec 33 00 f0 | ff 62 | 99 3e | 9d 4b | 98 3e |
  9c 4b | c3 2a | c4 14 | c9 34 | f0 1d 21 0c 0b 06 43 | f1 56 78 94 2c 2d af |
  f2 1d 21 0c 0b 06 43 | f3 56 78 94 2c 2d af | 2a 00 00 00 ef |
  2b 00 00 01 27 | 2c | 44 00 0a | 11, 120 ms | 29 | 2c; then 36 48 again.
  No 0x35 (TE) and no 0x21 (inversion).
- Pixels: COLMOD 05 (RGB565), high byte first on the wire; the FIFO sends
  a word low byte first. MADCTL 0x48 = MX | BGR. Full screen: CASET 0..0xef,
  RASET 0..0x127.
- Sleep: 28, 10 ms, 10, 120 ms. Wake: 11, 120 ms, 29, 10 ms.

## CPU and memory (Phase 0 triage, 2026-12-14, via ROM read_mem/write_mem)
- MEASURED 2026-12-14 in ROM USB: CPU clock 64.0 MHz (SysTick on the
  processor clock against the 1 MHz counter, twice). No DWT cycle counter
  (DWT_CTRL 0x4f000001: NOCYCCNT). VTOR = 0x800000 (the ROM's table), MSP
  ~0x805f40, the payload runs in IRQ 41 (IPSR 0x39).
- MEASURED: write_mem to SRAM 0x810000: 256 KiB in 0.8 s, read back equal.
- MEASURED: running an image from SRAM works (arb yp4 load, payload
  OP_LAUNCH): IRQs off, NVIC lines off, exception return to thread mode on
  the MSP at the image's entry. The image set VTOR to its own table at
  0x810000, ran SysTick at 1 kHz with interrupts on and redrew the panel
  every second (user saw the colours cycle). ROM USB is gone after that
  until M + plug-in.
- Core: CPUID 0x410FC241 = Cortex-M4 r0p1. (measured, SCB 0xE000ED00)
- FPU: MVFR0 0x10110021 = single-precision FPv4-SP present -> M4F. (measured)
- In ROM mode: VTOR 0x800000; ICSR VECTACTIVE 0x39 (payloads run inside the
  ROM's USB IRQ, exception 57). ROM vectors at 0x0: SP 0x806000, reset 0x41. (measured)
- SRAM: 0x800000-0x8FFFFF = 1 MiB. Noise (H~7.98 bits/byte) from 0x806000 to
  0x8FFFFF; word write/readback/restore OK at 0x880000 and 0x8FFFFC, no alias
  512 KiB below. 0x900000+ reads 0 and ignores writes, no fault. (measured)
- ROM-owned RAM: 0x800000-0x805FFF is structured/zero (ROM data, stack below
  0x806000, USB scratch 0x800df8.., 0x800e80 256-byte write buffer). Leave alone.
- DWT: CTRL reads 0x4F000000 (NOCYCCNT set?) -> no cycle counter; time with
  SysTick/timers instead. GUESS (one read, CYCCNT word read the same value).
- Flash window: NOR mapped 1:1 at 0xc00000-0xFFFFFF, stock executes from it.
  2978 of 18419 odd stock pointers in that range land on a PUSH/STMDB at
  ptr-0xc00000, vs ~150 for bases 0xc10000/0xbf0000. (read from stock, statistics)
  Whether XIP fetches are cached: unknown (YP3 linker notes "uncached XIP").
- MEASURED 2026-12-14: in ROM USB, a ROM read_mem of 0xc00000 returns
  nothing and the ROM's USB stops answering after it (needs M + plug-in).
  The window is not usable as the ROM leaves it: never read it before the
  flash controller and window are set up.
- Flash controller (SFC) at 0x30000000, analyst sheet re-yp4/out/xip-facts.md.
  Mapping is 1:1 (CPU 0xc00000 + flash offset); the window works only while
  SFC+0x20 bit 25 is set. In ROM USB everything reads 0 (SFC+0x00, +0x20,
  clock 0x400800a0). MEASURED.
- MEASURED: after the host's USB `init` (cmd 0x81): SFC+0x00 = 0x01, SFC+0x20 =
  0x02a09503 (single-line 0x03, window on), 0x400800a0 = 0x101 (divider 2),
  0x30000204 = 0. Window reads then match the flash at 0xc00000, 0xc10000,
  0xc13d00, but read 0 (ROM read_mem) or 0xFF (our code) at 0xc20000,
  0xc7c000, 0xcb4b7c, 0xd00000: only low flash (< 0x20000?) is mapped. The
  controller's command reads are right there. Code linked at 0xc20000 hangs
  at its first fetch (blank screen).
- **MEASURED: SFC+0x24 = 0x30 opens the window above 128 KiB.** With 0 (the
  ROM init's value) window reads above ~0x20000 return 0 (or 0xFF); with
  0x30, 0xc20000 reads the flash exactly, at dividers 2, 4, 8 and 16. The
  stock bootloader writes 0x30 there before jumping to FIRM (xip-facts Q8);
  FIRM writes 0x50. What the field means is unknown (not a sample delay:
  low addresses read right either way).
- MEASURED window speed (bring-up image, CRC of 256 KiB at 0xc20000): single
  0x03 (0x02a09503, clock 0x400800a0 = 0x101): 1.60 s = 164 KB/s, correct.
  Quad 0xeb (0x02a6bdeb, as stock): 0.81 s but WRONG data (0x33333333
  patterns: IO2/IO3 read high; QE not set or pads not muxed). Back to
  single: correct again. No flash status write made.
- MEASURED: flash chip JEDEC ID 0x166085 (4 MiB), status 1 = 0, status 2 = 0
  (QE clear), read by the controller's indirect commands (xip-facts Q9). The
  ROM init leaves pads 0.4/0.5 on function 15 (0x40081000 = 0x00ff2222);
  stock sets 0x00222222 before quad. With the pads set and QE still clear,
  quad 0xeb reads all 0xFF. The flash clock after init is the 24 MHz
  crystal / 2 = 12 MHz (stock: 384 MHz / 6 = 64 MHz for quad).
- **MEASURED: quad reads at 48 MHz** (flash-sl6806.c, at reset from SRAM):
  pads 0.0-0.5 to function 2 (0x40081000 low 24 bits = 0x222222); QE set
  (WREN, poll SR1 WEL, WRSR 0x01 with SR1 and SR2 = 0x02, poll SR2 bit 1);
  window off; divider 4 while the source is still the crystal; then source
  field 3 (PLL1, 192 MHz in ROM USB) with the clock left on; a status read
  answers; window = 0x02a6bdeb. 64 KiB CRC from the window: 202 ms quad at
  12 MHz, 112 ms at 24, 67 ms at 48 (single-line 12 MHz: ~400 ms).
- MEASURED: QE does not survive power-off on this chip (reads 0 after a
  replug; the write completes in 4 us): set it every boot, as stock does.
- MEASURED: 64 MHz (PLL1 / 3) misreads in quad with SFC+0x24 = 0x30, 0x40
  or 0x50. Stock also sets SFC+0x00 = 0x41 there: not tried.
- MEASURED: switching the source with the clock gated (bit 0 clear) or with
  the window on stalls the bus; so does source field 1 (clock id 8, off
  after the ROM's PLL set-up).
- MEASURED: the ROM's flash commands (`init` included) rewrite only the
  divider of 0x400800a0, not the source: returning to ROM USB with the PLL
  source left the flash at PLL / 2 = 96 MHz, and a program pass then failed
  verify on every sector (the rest of the flash was unharmed, checked against
  the backup). Rockbox restores source 0, divider 2 and single-line reads
  from SRAM before it returns (sl6806_flash_rom_state).
- The settings sector 0x3FC000 grows by appended records between dumps
  (bytes only go from erased to written, repeating older records' data):
  LIKELY the stock bootloader logs a record at boot.
- MEASURED: after a replug the controller is off (its registers and
  0x400800a0 read 0): any window read or command stalls the bus. `arb yp4
  run` therefore always sends the ROM's `init` before launching.
- **MEASURED 2026-12-14: native boot works.** The unmodified stock
  bootloader starts Rockbox from the FIRM slot (`arb yp4 install`, and
  every `arb yp4 run` of a main build): header at flash 0x10000 (load
  0x810000, entry, length), the SRAM part at 0x10430, code at 0x20000+.
  It boots on USB power, keeps running when USB is unplugged, and a
  battery-only cold boot (reset pin, no keys) stays up: no power latch is
  needed (PMU 0x21 bit 0, which FIRM sets first, is not required).
- MEASURED: after the stock bootloader the CPU runs at 192 MHz (SysTick
  against the 1 MHz counter) and PLL1 at 384 MHz (0x40080000); download
  mode: 64 / 192 MHz. The bootloader gates all peripheral clocks off and
  clock 8 (0x40080030 bits 4-6) too; Rockbox turns on download mode's set
  (system-sl6806.c) and derives the flash divider from PLL1.
- MEASURED: reboot through the bootloader into Rockbox: boot reason 0
  (PMU 0x13 bits 1:0 and 0x14 bit 0 clear), then PMU 0x20 |= 0x80.
- MEASURED 2026-12-15: power-off = PMU 0x24 bits 1:0 = 0 (power-on hold 1000 ms, as stock),
  then PMU 0x21 |= 3 (power-yp4.c). The screen goes dark, USB drops; ANY key (ladder keys too,
  not only the PMU key) starts a fresh boot. Confirmed a real power-off, not the backlight
  timing out or a reboot: with the backlight forced on and a "STILL ON" notice drawn just
  before the write, and the code stopping there instead of rebooting, the screen went dark at
  once and USB dropped with no new device (no bootloader USB mode). PMU reasons after a reset-pin boot: power-on
  0x27/0x28 = 20 00, power-off 0x29/0x2d = 07 00 (meanings unknown; logged at boot).
- MEASURED 2026-12-15, power-on triggers after that power-off: USB power (VBUS) starts the
  player within seconds, whether present at the power-off or plugged in later; on battery it
  stays off (30 s watched). The PMU key held through the power-off also starts it, on
  release, so power_off() waits for the key's release first. The PMU's own long press
  (5-7 s held) cuts power and starts again on release, a hard reset; Rockbox's hold-to-shut-
  down (HAVE_SW_POWEROFF, ~2.5 s) acts first. Hold, release, dark, stays dark: confirmed.
- Watchdog, MEASURED 2026-12-15 (dev-yp4.c wdt=measureN[f|a|e|r], config 0x2004 with IRQ 0
  masked, so it only pends): AON+0x84 = 0x8000 (32768: LIKELY the 32.768 kHz slow clock),
  +0x88 = 0, CAL = 0x00800000. Once expired it stays expired, through stop, feed, enable off/on,
  feed while running and even the reset pin; a 1 to +0x04 clears it, but only after ~10 ms (a few
  slow-clock cycles): armed at once, the old expiry stays (the earlier "odd codes pend at once").
  Times to pending (wdt=time, interrupts on): code 0 19 ms, 1 0.34 s, 2 0.66 s, 3 1.32 s,
  4 1.98 s, 5 2.64 s, 6 5.28 s, 7 10.5 s, 8 21.1 s, 9 nothing within 30 s. Fed every tick
  (0x28000001 to +0x10) it never pends. Config 0x2004 stays expired, no second stage or reset
  in 15 s. Config 0x2001 resets the chip on expiry: the stock bootloader then starts the FIRM
  slot (Rockbox), and the expiry is gone at the next boot. (The earlier dark ending of a 20 s
  per code, interrupts-off run is LIKELY that reset with an older FIRM.)
- Gate 0x22 and 0x40000024 bit 1 (written by FIRM before its first high
  fetch) changed the wrong values read at 0xc20000 but did not fix them.
- MEASURED: our own set-up from ROM USB state (divider 16, 0x30000204 bit 8,
  then a window read) hung the bus: no fault, no return.
  Not read in ROM mode: the SL6801 needs its XIP map register set first.
- Second core: likely (stock string "cpu1 lcd status"; YP3 SL6801 has two). GUESS.

## Returning to the ROM from any state (MEASURED 2026-12-14)
- From an exception handler the ROM's USB interrupt can't preempt: exception
  return into thread mode at the ROM loop works (fault test: back in 1.5 s).
- A SysTick that came due while interrupts were off (a panic's 10 s wait)
  stays pending; once the ROM loop enables interrupts it fires through the
  ROM's table and the return never comes. Clear ICSR PENDSTCLR/PENDSVCLR
  (0xE000ED04 bits 25, 27) first: then a panic is back in 12 s.

## Unknown / to measure
- XIP cache; clock rate (PLL as ROM leaves it).
- Flash layout / boot chain, stock bootloader range.
- Tuner part (no part-name string in stock), codec, PMU/charger enable bit.
