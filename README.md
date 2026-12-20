# BCA182 · Smart Baby Monitoring System

The first milestone runs on an RT-Spark (Spark-1, STM32F407ZGT6). It monitors the room locally, reports missing measurements, and supports a test alarm and acknowledgement. Both firmware images compile. Physical testing is pending.

## First run

Open **firmware** as the PlatformIO project in VS Code. Connect a data cable to USB-DBG and switch on the board. The upload command replaces the application currently in flash. The earlier MP3 player source archive remains separate.

Run these commands in a PlatformIO terminal inside **firmware**. Start with the board check.

```sh
pio run -e bringup -t clean
pio run -e bringup
pio run -e bringup -t upload
pio device monitor -b 115200
```

Look for **FreeRTOS running** on the display, a toggling PF11 LED, and one heartbeat every 500 ms. Reset the board with the terminal open to catch the LCD ID. Exit the monitor with Ctrl+C before uploading the room monitor.

```sh
pio run -e rtspark
pio run -e rtspark -t upload
pio device monitor -b 115200 --filter log2file
```

If there are multiple ports, use `pio device list` and add `-p COMx` to the monitor command using the actual port. PlatformIO writes the build products to `.pio/build/<environment>/`. The default environment is `rtspark`.

| Action | Expected result on the monitor build |
| --- | --- |
| Start flat on a desk | Temperature, relative humidity, light, proximity counts and a device tilt indicator. PF11 pulses once per second. |
| Press RIGHT | One short tone, red LED and a two-second test message. |
| Tilt the board along one axis for three seconds | The tilt alert activates after two qualifying samples. The red LED stays on and a short tone repeats every five seconds. |
| Press LEFT | Silence the current alerts for 10 minutes. Alerts that are still active then sound again. Restore the board to level and tilt again to check that the alarm rearms. |
| Cover the light sensor with a card, then remove it | Light and raw proximity values should change. Bright IR can invalidate proximity alone. |

A flashing red LED with **Sensor fault** indicates missing readings. Inspect the serial output for the device name. Dashes mean unavailable. If no new sample arrives for more than three seconds the display clears all readings. A rapid red blink with a frozen or blank display that continues indicates an initialization failure. Once the monitor is running, an exception, a FreeRTOS memory hook or a task that stops responding restarts the board within about five seconds. The next boot prints `reset=` with the saved cause, and the LCD header shows **Restart: task hung**, **Restart: fault** or **Watchdog restart** until LEFT is pressed.

[Board wiring, task design and serial fields](docs/hardware.md) · [Validation record and bench checklist](docs/validation.md)

## Development environment

The verified build used VS Code's PlatformIO toolchain on Windows with Core 6.2.0, ST STM32 20.0.0, STM32CubeF4 1.28.3, GNU Arm 7.2.1, and the ST linker scripts 0.3.0. FreeRTOS Kernel 11.1.0 is included under `firmware/lib` with the ARM_CM4F port and heap_4. PlatformIO installs the STM32 build tools on the first build. The pre-build script applies the hard-float ABI to the application, libraries and linker.

## Scope

This is a classroom prototype. The limits in the firmware are for controlled demonstrations. Use a desk fixture and keep electronics away from infants and sleep spaces.

The next integration work is microphone input, measured cry classification, RW007 connectivity, persistent event storage, an authenticated backend, and Android notifications and history. This build captures no audio and sends no data. The LCD's **Sensors online** message refers to the local sensors.

The Git history starts with an independent board check on `main`. Keep machine-specific files, credentials and recordings out of version control. Tag the final submission after hardware and end-to-end evaluation.
