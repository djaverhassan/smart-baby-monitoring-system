# Board and firmware notes

## Board profile

The earlier BCA182 MP3 player worked on this board. Its PlatformIO `black_f407zg` profile selects the STM32F407ZGT6, Cortex-M4F startup file, 1 MiB flash and 128 KiB main SRAM. The project supplies the Spark-specific pins, 8 MHz HSE and PLL settings for 168 MHz. ST's `STM32F407ZGTX_FLASH.ld` puts flash at 0x08000000 and main RAM at 0x20000000. The separate 64 KiB CCM region is unused. Reserve main SRAM for future DMA buffers. ST-LINK uses SWD through USB-DBG.

Check the actual PCB revision against the [Spark-1 schematic](https://www.rt-thread.org/document/site/rt-thread-version/rt-thread-standard/hw-board/spark-1/SCH_Spark-1_V1_0.pdf) and the [Spark BSP pin defaults](https://github.com/RT-Thread/rt-thread/blob/master/bsp/stm32/stm32f407-rt-spark/board/Kconfig). The referenced schematic is marked HW1.1. This wiring table describes the target hardware, pending a physical inventory.

| Function | Interface and pins | Use |
| --- | --- | --- |
| USART1 | PA9 TX and PA10 RX, 115200 8N1 | Startup, measurements, alerts and diagnostics |
| ST7789v3 | FSMC NE3 PG10, A18 PD13, NOE PD4, NWE PD5, D0–7 PD14/PD15/PD0/PD1/PE7–PE10, reset PD3, backlight PF9 | Direct 240 × 240 RGB565 updates without a full framebuffer |
| User LEDs | PF11 heartbeat, PF12 red, active low | Running, alarm and fault indication |
| Keys | PC0 LEFT, PC4 RIGHT, active low | Mute current alerts and test. UP and DOWN are unused. |
| Passive buzzer | PB0 TIM3_CH3, 2 kHz PWM | 120 ms tone. [Pin reference](https://www.hackster.io/541013/christmas-digital-input-and-output-using-rt-thread-spark-1-b1202a) |
| [AHT21](https://asairsensors.com/wp-content/uploads/2021/09/Data-Sheet-AHT21-Humidity-and-Temperature-Sensor-ASAIR-V1.0.03.pdf) | PE0 SCL, PE1 SDA, GPIO I²C with TIM6 timing, address 0x38 | Temperature and humidity. The assignment names AHT10. This driver expects a seven-byte AHT21 response with CRC. Check the fitted part if readings fail. |
| [AP3216C](https://openhacks.com/uploadsproductos/datasheet_my.pdf) | I²C2 PF1 SCL, PF0 SDA, 0x1E | Nominal 0.35 lx/count at range 0. Proximity is a 10-bit placement reading. |
| [ICM20608](https://invensense.tdk.com/wp-content/uploads/2015/03/RM-000030-v1.0.pdf) | Same I²C2 bus, 0x68 or 0x69, identity 0xAF or 0xAE | Device acceleration at ±2 g. Tilt is relative to a flat desk. Gyro is disabled. |
| ES8388 and M1 | I²C2 0x10, I²S3 and I²S3ext | Reserved. The HW1.1 audio sheet shows a microphone but the assignment explicitly specifies external capture. Verify the installed hardware and course requirement before choosing the input. |
| RW007, flash, RTC, TF card | SPI2 for Wi-Fi and SPI NOR, RTC and SDIO for time and storage | Reserved for networking and durable event handling. Uptime currently resets at boot. |
| Matrix, IR, expansion connectors and other interfaces | Unused in this milestone | The LCD, keys and LEDs already provide the local interface. No external components are needed for this build. |

## Data flow

All GPIO and bus setup uses STM32Cube HAL. The scheduler and HAL share a 1 kHz SysTick. SVC and PendSV use the FreeRTOS ARM_CM4F port. TIM3 drives the buzzer in hardware and TIM6 provides the software I²C clock. The highest numerical task priority runs first.

| Task | Priority | Stack in 32-bit words | Responsibility |
| --- | ---: | ---: | --- |
| control | 3 | 384 | Every 20 ms, debounce keys, evaluate freshness, drive outputs, publish state changes |
| sensors | 2 | 512 | Once per second, acquire measurements and publish a timestamped sample |
| lcd | 1 | 640 | Render the latest snapshot on change |
| log | 1 | 640 | Write serial records and memory diagnostics |

The sensor task owns both buses. Samples and display updates use separate one-slot overwrite queues. Each item is copied, so readers cannot see a partial update. The logger has an eight-entry queue with a drop counter. A slow terminal cannot block the control task. Only the LCD task draws after startup.

The demonstration alarm requires two consecutive readings outside 15–35 °C or 25–80% RH, or two readings with over 500 mg on either horizontal axis. These deliberately broad limits let a team demonstrate alerts without treating ordinary small changes as events. An alert clears once a reading is back inside its limit by a margin of 0.5 °C, 3% RH or 100 mg, so a reading that hovers on a limit cannot keep re-sounding. LEFT mutes the active alerts for 10 minutes (`MUTE_MS`). Alerts still active after that sound again, and pressing LEFT again starts a new 10 minutes. A muted alert that clears and later returns sounds again. New conditions can still sound. Missing measurements raise a visible fault and interrupt confirmation for the affected condition. These settings have no clinical interpretation.

## Serial output

`ms` and `sample_ms` are milliseconds since scheduler start. `dt` is the interval between acquisition completions. `valid` is a hexadecimal bitmask with climate 01, light 02, proximity 04 and acceleration 08. All four together give 0f. `alarm` and `ack` use temperature 01, humidity 02 and device tilt 04. `test` marks a manual alarm test. `drops` counts missed log snapshots.

Temperature and humidity values use tenths of a degree Celsius and tenths of a percent. `accel_mg` is X,Y,Z in thousandths of g. Invalid measurements are omitted and identified as unavailable. Every five seconds of fresh samples the log reports minimum free FreeRTOS heap in bytes, per-task minimum unused stack in words and the worst control wake delay in milliseconds.

## Watchdog and restart record

The control task starts the independent watchdog (IWDG, about 2 s from the LSI oscillator, frozen while a debugger halts the core) and refreshes it every 20 ms. It refreshes only while the sensors, audio, lcd and log tasks have each checked in within the last 3 s. The network task is not watched because it blocks for long periods by design. A task that stops checking in, a fault, a failed FreeRTOS assertion, a stack overflow or a heap failure restarts the board within about five seconds. A failure before the scheduler starts still blinks until reset.

Before restarting, the firmware saves the cause in the top 64 bytes of the CCM RAM at 0x1000FFC0. Nothing else uses CCM and the startup code leaves it alone, so the record survives a reset but not a power cycle. The next boot prints it once after the banner and clears it. Faults include the program counter, which `arm-none-eabi-addr2line -f -e .pio/build/rtspark/firmware.elf <pc>` resolves to a function.

| Boot line | Meaning |
| --- | --- |
| `reset=power on`, `reset=software`, `reset=reset pin` | Normal start. Uploads reset through software. |
| `reset=watchdog after=stall task=sensors silent_ms=3020` | The named task stopped checking in. |
| `reset=watchdog after=HardFault task=lcd pc=… lr=… cfsr=… hfsr=…` | CPU fault. `task=interrupt` means it occurred in an interrupt handler. |
| `after=stack overflow`, `after=heap exhausted`, `after=assert at=tasks.c:1234`, `after=error caller=…` | FreeRTOS hooks, assertions and `Error_Handler` |

## Source attribution

Board initialization, serial console, FreeRTOS setup, LCD driver and hard-float build flags were adapted from the owner's BCA182 Laboratory Activity 2 archive, `rtspark-mp3player-rtos-FULL-AUDIO-FIX.zip`. The original playback application and its assets are excluded. The [Spark LCD initialization and bitmap font](https://github.com/RT-Thread/rt-thread/tree/master/bsp/stm32/stm32f407-rt-spark/board/ports/lcd) originate from the RT-Thread BSP. Font attribution is retained in `lcd_font.h`. The firmware has no RT-Thread runtime dependency. FreeRTOS includes its [MIT license](../firmware/lib/FreeRTOS-Kernel/LICENSE.md). The HAL configuration derives from ST's STM32CubeF4 template.
