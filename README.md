# ASUS ZenBook Pro Duo UX582 — Linux speaker fix

Gets **both** internal speakers (Cirrus Logic CS35L41 amps, Harman Kardon tuning) working on Linux on the ASUS ZenBook Pro Duo 15 OLED **UX582ZM** (audio subsystem ID `10431A8F`).

Without this, the speakers are silent and `dmesg` shows:

```
cs35l41-hda spi0-CSC3551:00-cs35l41-hda.0: Failed property cirrus,dev-index: -22
cs35l41-hda spi0-CSC3551:00-cs35l41-hda.0: error -EINVAL: Platform not supported
```

With it, both amps load ASUS's speaker-protection firmware and calibration:

```
cs35l41-hda ...hda.0: CS35L41 Bound - SSID: 10431A8F, BST: 0, VSPK: 0, CH: L, FW EN: 1, SPKID: 0
cs35l41-hda ...hda.1: CS35L41 Bound - SSID: 10431A8F, BST: 0, VSPK: 0, CH: R, FW EN: 1, SPKID: 0
```

## What was wrong

1. **The kernel doesn't know this laptop.** ASUS's ACPI table describes the two amps but omits the `_DSD` properties the `snd-hda-scodec-cs35l41` driver needs. For other ASUS models the kernel fills these in from a built-in table; `10431A8F` isn't in it.
2. **The pins are listed in an unexpected order.** This is why earlier attempts only got the left speaker working. In the amp's `_CRS` (SSDT `SPKRAMPS`, `\_SB.PC00.SPI1.SPK1`):

   | `_CRS` entry | Pin | Actually is |
   |---|---|---|
   | `GpioIo[0]` | `0x17` | **chip select of the right amp** (active low) |
   | `GpioIo[1]` | `0x131` | **shared reset** for both amps |
   | `GpioIo[2]` | `0x12E` | speaker ID |
   | `GpioInt` | `0x12F` | interrupt |

   Treating `0x17` as reset and `0x131` as chip select (the natural reading) leaves the right amp unreachable: `Failed waiting for OTP_BOOT_DONE`, with SPI reads returning all zeros. I confirmed the real wiring by reading the chip ID register directly (`tools/amp-probe`). The right amp answers `0x35a40` only when pin `0x17` is driven low, and driving `0x131` low silences both amps.

The fix is one entry in the driver's property table:

```c
{ "10431A8F", 2, INTERNAL, { CS35L41_LEFT, CS35L41_RIGHT, 0, 0 }, 1, 2, 0, 1000, 4500, 24 },
```

(reset = GpioIo[1], speaker ID = GpioIo[2], chip select = GpioIo[0]), plus `{ "CSC3551", "10431A8F", generic_dsd_config }`. The Realtek ALC294 quirk for this SSID (`ALC245_FIXUP_CS35L41_SPI_2`) is already in the kernel, and the ASUS firmware files (`cirrus/cs35l41-dsp1-spk-prot-10431a8f*`) already ship in `linux-firmware`.

## Install

You need `dkms`, `make`, and headers for your running kernel (for example `sudo apt install dkms build-essential linux-headers-$(uname -r)`). Secure Boot must be off, or you must sign the module yourself.

```bash
git clone https://github.com/willykerns/ux582-linux-speakers.git
cd ux582-linux-speakers
sudo ./install.sh
```

Then **restart**. The module is installed through DKMS, so it's rebuilt automatically when your kernel updates.

Check it worked:

```bash
sudo dmesg | grep -i 'CS35L41 Bound'
```

You should see one line with `CH: L` and one with `CH: R`. Also make sure your output device is **Speakers** with the normal (HiFi) profile, not "Pro Audio".

## Uninstall

```bash
sudo ./install.sh --remove
```

Then restart.

## Tested on

- ASUS ZenBook Pro Duo UX582ZM, BIOS UX582ZM.312
- Pop!_OS 26.04, kernel 7.2.15, PipeWire

The driver source in `cs35l41-ux582/src` is the kernel's own `sound/hda/codecs/side-codecs` code from **7.2.15** with the one table entry added. A much newer kernel may change internal APIs and fail to build. If DKMS reports a build failure after a kernel update, the speakers go silent until it's fixed. The real fix is to get the entry into the mainline kernel (see below), after which this repo is no longer needed.

Other UX582 variants (UX582ZS, UX582LR, etc.) may use different subsystem IDs or wiring. Check yours with `cat /sys/bus/pci/devices/0000:00:1f.3/subsystem_{vendor,device}`; this fix is for `0x1043` / `0x1a8f`.

## Notes and caveats

- The boost settings (1000 nH, 4500 mA, 24 µF) match the kernel's other ASUS CS35L41 entries. They aren't from an ASUS datasheet. Another UX582 project uses 15 µF for the capacitor. It worked fine in testing, but **use at your own risk**.
- `tools/amp-probe` is a read-only diagnostic module. It tries several chip-select wirings and logs whether each amp returns its chip ID, which is useful for checking other variants. It refuses to stay loaded, which is expected: `sudo insmod ux582_amp_probe.ko pin=23`, then `sudo dmesg | grep ux582probe`.

## Upstream

`upstream/0001-ALSA-hda-cs35l41-add-ASUS-UX582ZM.patch` adds the same entry to mainline. It still needs a `Signed-off-by` before it's sent to `alsa-devel@alsa-project.org`, `linux-sound@vger.kernel.org` and `patches@opensource.cirrus.com`.

Related reports:
- alsa-devel, April 2026: [CS35L41 HDA SPI: GPIO chip-select not functional ... UX582ZM](https://ratatoskr.run/alsa-devel/2026/04/10731453). Same laptop, with the pins read the other way round.
- [Louis-Saulnier/Asus-ux582_linux_audio_patch](https://github.com/Louis-Saulnier/Asus-ux582_linux_audio_patch): an SSDT-based approach that also uses the swapped pin order.

## License

GPL-2.0. The driver source is from the Linux kernel (Copyright Cirrus Logic, Inc.).
