# YP4: install Rockbox, go back to stock

Both directions go through the boot ROM's USB download mode, which works whatever is in the
flash: a failed or interrupted write is repaired by running the command again. The bootloader
and the player's own settings are never written. The card is not touched by these commands.

You need this repository, auto-rockbox (`arb`), the smartlink_flash tool and an
`auto-rockbox.toml` with `[targets.yp4] smtlink` set. Charge the player first.

## Download mode

1. Connect the player to the PC. A loose cable is the usual cause of trouble.
2. Hold M and the centre key, press the reset pin, then let go of the keys.
3. The screen stays dark. `arb yp4 wait` says `rom 301a:2800`. (The stock firmware has the same
   USB ID but another serial number; `arb` tells them apart.)

To leave it without changing anything: `arb yp4 boot`.

## Once, before the first install: back up stock

In download mode, with the stock firmware still on the player:

    arb yp4 read-flash stock1.bin
    arb yp4 read-flash stock2.bin
    cmp stock1.bin stock2.bin

`read-flash` must say "a complete stock backup" and `cmp` nothing. Set `stock_image` to the
file in `auto-rockbox.toml`, and keep a copy on another machine. Do not publish it: it holds this
player's Bluetooth settings. `install` refuses to run without a good backup of the same player.

## Install

1. Build the release (in its build directory, configured for yp4): `make`, `make xipcodecs`,
   `make zip`.
2. Unpack `rockbox.zip` onto the card, so that it has a `.rockbox` folder at the top. The codecs
   must come from the same build as the firmware.
3. Download mode, then: `arb yp4 install --boot build/yp4-release/rockbox.elf`

It writes only what changed (about 25 s the first time, less for an update), checks it, and
starts Rockbox.

## Back to stock

Download mode, then: `arb yp4 stock`

It writes back everything that differs from the backup (about 45 s), checks it and starts the stock firmware.
The `.rockbox` folder can stay on the card. To be sure: download mode again, `arb yp4 verify
stock1.bin`; only protected sectors (the settings, 0x3fc000; the tool's scratch, 0x3fb000) may
differ. Then `arb yp4 boot`.

## If something goes wrong

- A command stops half-way, or the player stays dark: download mode again, repeat the command.
- "no ROM USB device": the keys were not down at the reset, or the cable; try again.
- "bootloader or partition table is not the backup's": the backup is of another player or firmware
  version. Nothing was written.
