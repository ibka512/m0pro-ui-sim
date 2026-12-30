# m0pro-ui (English)

An open-source **C11 custom 240×240 touch UI** for the **Shanling M0 Pro** (Ingenic X1000E / 64 MB RAM) running on top of stock Linux/Buildroot — keeping the stock **`hciplayer`** audio engine active and leaving the stock **Bluetooth stack** untouched on device *(note: v0.30 wires stock Realtek/BlueZ/`bluealsa` bring-up, `bluetoothctl` scan/connect, and `{mcl-setoutputway\1}` routing — **untested on hardware yet**; codec D-Bus setters & first-time pairing prompt are next)*.

> **Disclaimer**
> Unofficial hobby project, not affiliated with Shanling. This repository contains **no stock firmware, no private signing keys, no sysroot libraries, and no third-party copyrighted audio**. Flash at your own risk; **delete `m0pro-ui.marker`** on your TF card to revert immediately to the stock UI or Rockbox.

- **Live Browser Demo (WebAssembly)**: <https://ibka512.github.io/m0pro-ui-sim/>
- **Prebuilt Binaries (EN & ZH)**: <https://github.com/ibka512/m0pro-ui-sim/releases/latest>
- **Chinese README & Flashing Guide**: [README.md](README.md) · [FLASHING.md](FLASHING.md) · [Engineering Postmortem (ZH)](docs/POSTMORTEM.md)
- **Core Memory Footprint**: `1.43 MB` (`1,501,576 B`, strictly `< 1.50 MB`)
- **Latest Fixes (v0.30)**: Native `240×240` HD cover decoding (reusing `bg_scaled`, streaming box/bilinear resampler + center crop), background `pthread` async cover decoder (latest-request-wins, zero UI stall), and initial real Bluetooth stack wiring (no fake paired devices).

## Highlights
- **Top-Title Full-Bleed Now Playing**: unobstructed center cover (tap center for lyrics); tap `Artist · Album` for a 2-card bottom sheet with track counts to browse artist/album.
- **Crescent Library Picker**: 4 tabs (`Tracks / Artists / Albums / Folders`), live left-side cover preview (tap the preview cover to play the highlighted track), 3-beat tab transitions.
- **5-Gear Wheel Acceleration**: `1 → 2 → 4 → 8 → 16` tracks/notch on fast spin (resets after `0.18s`); wheel controls volume on Now Playing and is ignored when locked.
- **Fast on Single-Core MIPS32r2**: 240-column wavy progress bar LUT, 240-row crescent arc LUT, pre-scaled background cache, fused dim + RGB565 pass, idle frame skipping.
- **Extras**: Up Next queue with real album thumbnails, synced/plain/empty lyrics states, EQ/DAC/BT/USB/Clock settings, UTF-8/GBK Pocket TXT Reader.

## Using the English Binary
1. Download `m0pro-ui-en` (and `m0pro-ui-v0.26-tf-bundle.zip` for the empty `m0pro-ui.marker` and `S90play.route-a.sample`) from [Releases](https://github.com/ibka512/m0pro-ui-sim/releases/latest).
2. Rename `m0pro-ui-en` to `m0pro-ui` and place it alongside `m0pro-ui.marker` on your TF card root.
3. Verify SHA-256 against `SHA256SUMS.txt`. Delete `m0pro-ui.marker` anytime to return to stock UI.

## Building from Source
```bash
# macOS SDL2 simulator (Chinese default / English)
make all
make sim-en

# Linux headless self-test
make linux-check && ./build/m0pro-linux-check --self-test
make linux-check-en && ./build/m0pro-linux-check-en --self-test

# MIPS32r2 cross-compile (requires zig + your own extracted sysroot)
make mipsel MIPS_SYSROOT=/path/to/your/sysroot
make mipsel-en MIPS_SYSROOT=/path/to/your/sysroot
```

## License
[MIT](LICENSE) © 2026 ibka512
