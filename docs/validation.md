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

## Pending bench evidence

No serial device appeared during the development check. The emulator only runs the pure C decoding and event logic. No physical sensor, display, sound, upload or real-time behavior has been measured yet.

1. Record the PCB version, sensor markings and resolved serial port. Run the board check from the [README](../README.md) and save 10 seconds of heartbeat logs after reset.
2. Upload the monitor and record at least one minute on a flat surface. Capture the valid mask, range of sample intervals, maximum wake delay, minimum free heap, all four minimum stack margins and dropped log count.
3. Compare temperature and humidity with a reference instrument if available. Record lighting changes and proximity counts as a card moves near the sensor. Record acceleration before, during and after a controlled tilt.
4. Check RIGHT, LEFT, alarm rearming and a reset. Confirm that muted conditions remain visible. Save the serial record alongside observations of the display, LEDs and buzzer.
5. For a controlled acquisition pause, use a debugger with FreeRTOS task control or a temporary test build that delays only the sensing task by five seconds. Check that the LCD clears prior readings after three seconds and recovers on fresh samples. Keep test changes out of the production build.

Later milestones require independent cry and background examples, notification timing, Wi-Fi loss and recovery, app history and acknowledgement, and a full system demonstration. The local checks above do not cover those requirements.
