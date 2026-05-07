# Pico DSO — Digital Oscilloscope

A digital oscilloscope built from scratch on a Raspberry Pi Pico.

## Hardware
- **MCU:** Raspberry Pi Pico (RP2040)
- **Display:** ST7789 320×240 TFT (SPI)
- **ADC Input:** GP26 via MCP6001R op-amp + VREF bias
- **Time/Div control:** Rotary encoder on GP6, GP7
- **Volt/Div control:** Rotary encoder on GP9, GP10
- **Stop/Run:** Push button on GP13
- **PCB:** Designed in KiCad

## Features
- 12-bit ADC sampling with rising edge trigger
- 8×6 division grid, Y-axis voltage labels
- Time/Div: 10µs – 50ms | Volt/Div: 50mV – 3.3V
- Live Vpp measurement
- Double-buffered display (no flicker)

## Setup
1. Install [TFT_eSPI](https://github.com/Bodmer/TFT_eSPI) library
2. Replace `User_Setup.h` in the library folder with the one in this repo
3. Flash `oscilloscope.ino` using Arduino IDE with RP2040 core
