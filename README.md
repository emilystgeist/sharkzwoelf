# sharkzwölf

<p align="center">
  <img src="sharkzwolf1.jpg" alt="sharkzwölf hero" width="680">
</p>

| <img src="sharkzwolf2.jpg" width="220"> | <img src="sharkzwolf3.jpg" width="220"> | <img src="sharkzwolf4.jpg" width="220"> | <img src="sharkzwolf5.jpg" width="220"> |
| :---: | :---: | :---: | :---: |

A portable, battery-powered 12-key MIDI controller, arpeggiator, and 12-step sequencer built on the **Raspberry Pi Pico 2 W (RP2350)**.

## Features
- **Triple Simultaneous MIDI Output:** USB MIDI, Hardware UART 3.5mm TRS MIDI (`GP0`), and Bluetooth BLE MIDI.
- **3 Performance Engines:** Chromatic/Scale Play Mode, 4-pattern Arpeggiator (`Up`, `Down`, `Up/Down`, `Rand`), and a visual 12-Step Sequencer.
- **11-Scale Lock Engine:** Chromatic, Major, Natural Minor, Harmonic Minor, Melodic Minor, Dorian, Phrygian, Lydian, Mixolydian, Minor Pentatonic, and Hirajoshi (`C`–`B` root).
- **OLED Settings Menu (`Encoder Press + Top-Right Key`):** Engine setup, Scale & Root selector, WS2812B lighting modes (`Channel`, `Solid`, `Rainbow`), battery telemetry, and UF2 Bootloader trigger.
- **18650 Battery Power:** TP4056 USB-C charge controller with 2-pin `I/O` rocker switch on `VSYS`.

## Hardware Pinout (Pico 2 W)
- **3.5mm TRS MIDI Out (`Serial1` TX):** `GP0` (`10Ω` -> Tip, `3V3` + `33Ω` -> Ring, `GND` -> Sleeve)
- **128×64 I2C OLED (`Wire1`):** `GP2` (SDA), `GP3` (SCL)
- **3×4 Diode Matrix:** Rows `GP4, GP5, GP6` | Cols `GP21, GP9, GP8, GP7`
- **KY-040 Rotary Encoder:** `GP26` (CLK), `GP27` (DT), `GP28` (SW)
- **6× WS2812B NeoPixels:** `GP16` (powered via `VSYS`)
