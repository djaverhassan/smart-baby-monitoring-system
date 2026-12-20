# First milestone validation

## Checked on the development computer

Both PlatformIO targets built successfully. These sizes are the linker reports. They include the 16 KiB FreeRTOS heap allocation. Runtime heap and stack margins still require the serial measurements.

| Environment | Main SRAM out of 131,072 B | Flash out of 1,048,576 B |
| --- | ---: | ---: |
| bringup | 17,276 B | 27,080 B |
| rtspark | 17,376 B | 35,856 B |

Both images had an initial stack pointer of 0x20020000 and separate Thumb addresses inside the image for reset, SVC, PendSV and SysTick. PlatformIO Cppcheck reported no defects in the configured application scope. Third-party library internals, the font and the HAL template are outside that scope.

Run the following from the repository root in a PlatformIO terminal.

```sh
pio run -d firmware -e bringup -e rtspark
pio check -d firmware -e rtspark --fail-on-defect=high
```

The C tests passed under ARM instruction emulation. They exercise known sensor frames, CRC errors, busy and uncalibrated readings, negative temperatures, IR overflow, signed accelerometer data, confirmation across missing samples, independent acknowledgement and rearming, stale readings and 32-bit tick rollover.

To reproduce with Python 3 and the ARM compiler installed by PlatformIO, install Unicorn in a local virtual environment or use the following PowerShell commands from the repository root.

```powershell
python -m pip install --target .tools unicorn==2.1.4
$env:PYTHONPATH = (Resolve-Path .tools).Path
python firmware/tools/test_arm.py
```

On the original Windows setup, the PlatformIO Python interpreter is also available as `& "$env:USERPROFILE\.platformio\penv\Scripts\python.exe"` in place of `python`. For a native C toolchain, compile `firmware/src/monitor.c` with `firmware/test/monitor_test.c` and `-Ifirmware/include`. A zero exit code indicates success.

## Watchdog drills on the board

On 20 December 2026 two temporary builds ran on the RT-Spark over the ST-LINK port. They were not committed.

| Drill | Serial record on the next boot | Timing |
| --- | --- | --- |
| Sensing task blocked after 15 s | `reset=watchdog after=stall task=sensors silent_ms=3020` | Stall detected 3 s after the last check-in, restart about 2 s later, repeated each cycle |
| Undefined instruction in the sensing task after 15 s | `reset=watchdog after=HardFault task=sensors pc=0x08006548 cfsr=0x00010000 hfsr=0x40000000` | The PC resolved to `sense_task` in that build |

The production build then ran for 170 s without a watchdog restart. Minimum free heap stayed at 8,320 B, with no missed audio blocks or dropped log records. After LEFT was pressed, the humidity alert stayed muted for the remaining 85 s while the tilt alert started and cleared several times. Unit tests cover alarm hysteresis and mute expiry, including tick rollover.

## Pending bench evidence

No serial device appeared during the development check. The emulator only runs the pure C decoding and event logic. No physical sensor, display, sound, upload or real-time behavior has been measured yet.

1. Record the PCB version, sensor markings and resolved serial port. Run the board check from the [README](../README.md) and save 10 seconds of heartbeat logs after reset.
2. Upload the monitor and record at least one minute on a flat surface. Capture the valid mask, range of sample intervals, maximum wake delay, minimum free heap, all four minimum stack margins and dropped log count.
3. Compare temperature and humidity with a reference instrument if available. Record lighting changes and proximity counts as a card moves near the sensor. Record acceleration before, during and after a controlled tilt.
4. Check RIGHT, LEFT, alarm rearming and a reset. Confirm that muted conditions remain visible. Save the serial record alongside observations of the display, LEDs and buzzer.
5. For a controlled acquisition pause, use a temporary test build in which the sensing task keeps running but stops publishing samples for five seconds. Check that the LCD clears prior readings after three seconds and recovers on fresh samples. A sensing task that stops for more than three seconds now restarts the board through the watchdog. Keep test changes out of the production build.
6. Press LEFT during an alert and check that it stays silent for 10 minutes, then sounds again if the condition remains. For a quicker check, build with `PLATFORMIO_BUILD_FLAGS=-DMUTE_MS=15000`.

Later milestones require independent cry and background examples, notification timing, Wi-Fi loss and recovery, app history and acknowledgement, and a full system demonstration. The local checks above do not cover those requirements.
