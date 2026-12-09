# BMP280 Firmware — STM32F103C8T6 (Blue Pill)

Bare-metal (no RTOS) firmware built on the STM32 HAL that reads temperature and
pressure from a Bosch **BMP280** over **I2C1** and reports the values over
**USART1** (`printf`) and/or over **SWD** (no USB-TTL adapter required).

The project was generated with STM32CubeMX and is built with a GCC Makefile.

---

## Quick start

```bash
# 1. Build
make -j4

# 2. Flash (ST-Link connected to the SWD header)
st-flash --reset write build/BMP280_firmware.bin 0x8000000

# 3. Read values over SWD (no serial adapter needed)
./tools/read_bmp280.py
```

Example output:

```
T =  22.70 C | P =   991.97 hPa | Alt =  178.7 m
T =  22.70 C | P =   991.97 hPa | Alt =  178.7 m
```

---

## Features

- Auto-detects the sensor at I2C address **0x76** or **0x77**.
- Verifies the chip ID (`0x58` = BMP280) and reports common look-alikes
  (`0x60` = BME280, `0x55` = BMP180).
- Reads the factory calibration and applies Bosch's **integer** compensation
  algorithm (no floating point in the hot path).
- Configurable temperature/pressure oversampling, IIR filter, standby time,
  and power mode.
- Blocking HAL I2C at 100 kHz; samples every 500 ms in normal mode.
- `printf` retargeted to USART1 at **115200 8N1**.
- Readings mirrored to RAM so they can be polled over SWD with the ST-Link.
- Small footprint: ~34 KB flash, ~2.2 KB BSS.

---

## Hardware

### Bill of materials

| Item | Notes |
|---|---|
| STM32F103C8T6 "Blue Pill" | 72 MHz, 64 KB flash (clones often 128 KB) |
| BMP280 breakout | 4-pin module: `VIN`, `GND`, `SCL`, `SDA` |
| ST-Link V2 | For flashing and SWD polling |
| USB-TTL adapter | Optional, only for UART output |
| Jumper wires | |

### BMP280 → Blue Pill (I2C1)

| BMP280 | Blue Pill | Notes |
|---|---|---|
| `VIN` | `3.3V` | Use 5 V **only** if the module has an onboard regulator/level shifter |
| `GND` | `GND` | Common ground |
| `SCL` | `PB6` | I2C1 SCL |
| `SDA` | `PB7` | I2C1 SDA |

Most 4-pin modules include 4.7 k–10 k pull-ups. If yours does not, add 4.7 k
resistors from `SCL` and `SDA` to `3.3V`.

### ST-Link → Blue Pill (SWD)

| ST-Link | Blue Pill |
|---|---|
| `3.3V` | `3.3V` |
| `SWDIO` | `PA13` |
| `SWCLK` | `PA14` |
| `GND` | `GND` |

### USB-TTL adapter → Blue Pill (optional, UART)

| Adapter | Blue Pill |
|---|---|
| `RX` | `PA9` (USART1_TX) |
| `TX` | `PA10` (USART1_RX) |
| `GND` | `GND` |

> **Power:** power the board from **one** source. If the ST-Link's `3.3V` is
> connected, do not also plug in the Blue Pill's USB 5 V (backfeed). For
> flashing, `3.3V + GND + SWDIO + SWCLK` is enough.

---

## Project structure

```
.
├── BMP280_firmware.ioc          # STM32CubeMX project
├── Makefile                     # GCC build
├── README.md
├── STM32F103xx_FLASH.ld         # 64 KB flash / 20 KB RAM linker script
├── Core/
│   ├── Inc/
│   │   ├── bmp280.h             # driver API
│   │   ├── main.h
│   │   ├── stm32f1xx_hal_conf.h
│   │   └── stm32f1xx_it.h
│   ├── Src/
│   │   ├── bmp280.c             # driver implementation
│   │   ├── main.c               # application, USART1, printf retarget
│   │   ├── stm32f1xx_hal_msp.c  # I2C/UART pin + clock setup
│   │   ├── stm32f1xx_it.c
│   │   ├── syscalls.c
│   │   ├── sysmem.c
│   │   └── system_stm32f1xx.c
│   └── Startup/
├── Drivers/                     # STM32F1 HAL + CMSIS
└── tools/
    └── read_bmp280.py           # SWD polling helper
```

---

## Architecture

Three layers, with the driver independent of the application:

```
main.c (application: scheduling, printf, SWD globals)
   │
bmp280.c / bmp280.h (sensor driver: registers, calibration, compensation)
   │
HAL I2C (hi2c1)
```

All register access goes through two static helpers in `bmp280.c`
(`bmp280_read_regs`, `bmp280_write_reg`), so porting to SPI later only requires
changing those two functions.

### Initialization sequence

1. Probe `0x76`, then `0x77` with `HAL_I2C_IsDeviceReady`.
2. Soft reset: write `0xB6` to register `0xE0`, wait 2 ms.
3. Read chip ID at `0xD0`; expect `0x58`.
4. Burst-read calibration `0x88..0x9F` (24 bytes).
5. Write `config` (`0xF5`) and `ctrl_meas` (`0xF4`).

Default configuration:

| Setting | Value |
|---|---|
| Temperature oversampling | ×2 |
| Pressure oversampling | ×16 |
| IIR filter | ×16 |
| Standby | 500 ms |
| Mode | Normal |

### Read sequence

1. Burst-read `0xF7..0xFC` (6 bytes).
2. Assemble the 20-bit raw pressure and temperature.
3. Run Bosch's integer compensation to obtain `t_fine`, then temperature and
   pressure.
4. Convert to `float` at the API boundary:
   - temperature: `0.01 °C` units → `°C`
   - pressure: `Q24.8 Pa` → `Pa`

### Driver API

| Function | Purpose |
|---|---|
| `BMP280_Init(dev, hi2c)` | Probe, reset, verify ID, read calibration, configure |
| `BMP280_Reset(dev)` | Soft reset + 2 ms wait |
| `BMP280_ReadChipId(dev, &id)` | Read register `0xD0` |
| `BMP280_ReadCalibration(dev)` | Read/decode trimming values |
| `BMP280_Configure(dev, osrs_t, osrs_p, filter, standby, mode)` | Write config registers |
| `BMP280_ReadRaw(dev, &raw_p, &raw_t)` | Read 20-bit raw values |
| `BMP280_Read(dev, &temp_c, &press_pa)` | Read + compensate |
| `BMP280_Altitude(press_pa, sea_level_pa)` | Pressure → altitude |

Status codes: `BMP280_OK`, `BMP280_ERR_I2C`, `BMP280_ERR_CHIP_ID`,
`BMP280_ERR_PARAM`.

---

## Prerequisites

### Debian / Ubuntu

```bash
sudo apt update
sudo apt install gcc-arm-none-eabi make stlink-tools openocd python3
# optional, for UART output
sudo apt install picocom
```

### Arch Linux

```bash
sudo pacman -S arm-none-eabi-gcc make stlink openocd python
```

### Fedora

```bash
sudo dnf install arm-none-eabi-gcc-cs make stlink openocd python3
```

Verify the toolchain:

```bash
arm-none-eabi-gcc --version
st-info --probe
openocd --version
```

`st-info --probe` should list your ST-Link and the target.

---

## Build

```bash
make -j4
```

Outputs in `build/`:

| File | Purpose |
|---|---|
| `BMP280_firmware.elf` | ELF with debug symbols |
| `BMP280_firmware.hex` | Intel HEX |
| `BMP280_firmware.bin` | Raw binary for `st-flash` |

Clean:

```bash
make clean
```

---

## Flash

With the ST-Link connected to the SWD header:

```bash
st-flash --reset write build/BMP280_firmware.bin 0x8000000
```

A successful run ends with:

```
Flash written and verified! jolly good!
```

Check the connection first if needed:

```bash
st-info --probe
```

---

## Running / viewing the data

### Option A — SWD polling (no USB-TTL adapter)

The firmware mirrors the latest readings into two globals:

```c
volatile float g_temperature_c;
volatile float g_pressure_pa;
```

`tools/read_bmp280.py` looks up their addresses in the ELF, halts the core
briefly with OpenOCD, reads the two floats from RAM, and resumes.

```bash
./tools/read_bmp280.py                 # every 2 s, until Ctrl+C
./tools/read_bmp280.py --interval 1    # every 1 s
./tools/read_bmp280.py --count 5       # five samples then exit
./tools/read_bmp280.py --elf path/to/BMP280_firmware.elf
```

Requirements: ST-Link connected, `openocd`, `arm-none-eabi-nm`, Python 3.

> The script reads symbol addresses from the ELF, so run `make` first and make
> sure the ELF matches the firmware currently flashed. Each sample halts the
> core for a few hundred milliseconds, then resumes it.

### Option B — UART (`printf`)

Connect a USB-TTL adapter as shown above, then open the port at **115200 8N1**:

```bash
picocom /dev/ttyUSB0 -b 115200
# or
screen /dev/ttyUSB0 115200
# or
minicom -D /dev/ttyUSB0 -b 115200
```

The device may be `/dev/ttyUSB0` (CH340/CP2102/FT232) or `/dev/ttyACM0`
depending on the adapter.

Expected output:

```
BMP280 bring-up
BMP280 ready at 0x76
T = 22.70 C | P = 991.97 hPa | Alt = 178.7 m
T = 22.70 C | P = 991.97 hPa | Alt = 178.7 m
```

If the sensor is not found, the firmware prints an error and the status code
instead (see Troubleshooting).

---

## Configuration

### Sampling interval

In `Core/Src/main.c`:

```c
if (bmp280_ready && (HAL_GetTick() - last_read) >= 500U) {
```

Change `500U` to the desired period in milliseconds.

### Sensor settings

Defaults are set in `BMP280_Init()` in `Core/Src/bmp280.c`:

```c
return BMP280_Configure(dev,
                        BMP280_OSRS_X2,     /* temperature */
                        BMP280_OSRS_X16,    /* pressure */
                        BMP280_FILTER_X16,
                        BMP280_STANDBY_500MS,
                        BMP280_MODE_NORMAL);
```

Available enums:

| Enum | Values |
|---|---|
| `BMP280_Oversampling` | `SKIP`, `X1`, `X2`, `X4`, `X8`, `X16` |
| `BMP280_Filter` | `OFF`, `X2`, `X4`, `X8`, `X16` |
| `BMP280_Standby` | `0_5MS`, `62_5MS`, `125MS`, `250MS`, `500MS`, `1000MS`, `2000MS`, `4000MS` |
| `BMP280_Mode` | `SLEEP`, `FORCED`, `NORMAL` |

### I2C bus

The application passes `&hi2c1` (PB6/PB7). To use I2C2 (PB10/PB11) instead,
change the call in `main.c`:

```c
BMP280_Init(&bmp280, &hi2c2);
```

### I2C address

No change needed — the driver probes both `0x76` and `0x77` and stores the one
that responds in `bmp280.addr`.

---

## How it works

- **Execution model:** bare-metal superloop (`while(1)`) with SysTick; no RTOS.
  Peripherals are driven through the STM32 HAL, not raw registers.
- **Clock:** 72 MHz from an 8 MHz HSE via PLL ×9.
- **I2C1:** 100 kHz, 7-bit addressing, blocking HAL transfers.
- **USART1:** 115200 8N1, TX on PA9, RX on PA10.
- **`printf`:** `syscalls.c` provides a weak `_write()` that calls
  `__io_putchar()`; `main.c` implements `__io_putchar()` with
  `HAL_UART_Transmit()`. The Makefile links with `-u _printf_float` so `%f`
  works.
- **Compensation:** Bosch integer reference from the BMP280 datasheet
  (section 8.1). Temperature is returned in `0.01 °C`; pressure in `Q24.8 Pa`.

---

## CubeMX regeneration

The `.ioc` already has **USART1** enabled (PA9/PA10, 115200) and **I2C1**
(PB6/PB7). If you regenerate:

1. Open `BMP280_firmware.ioc` in STM32CubeMX.
2. Confirm **Connectivity → USART1 → Mode = Asynchronous**, baud `115200`.
3. Click **GENERATE CODE**.
4. **Re-add the user driver to the Makefile** — CubeMX does not manage user
   files and will drop this line:

   ```make
   Core/Src/bmp280.c \
   ```

   The USART1 HAL source (`stm32f1xx_hal_uart.c`) is added automatically
   because USART1 is in the `.ioc`.

User code inside `/* USER CODE BEGIN ... */` blocks is preserved.

---

## Troubleshooting

| Symptom | Likely cause / fix |
|---|---|
| `BMP280 init failed (status 1)` | I2C error: check `SCL`/`SDA` wiring, pull-ups, 3.3 V power, common ground |
| `BMP280 init failed (status 2)` | Chip ID mismatch: clone or BME280/BMP180; the firmware prints the actual ID |
| No UART output | TX/RX swapped, wrong baud, adapter driver missing, wrong `/dev/tty*` |
| `st-flash` cannot find the board | ST-Link wiring, USB cable, udev rules/permissions |
| Build fails: `stm32f1xx_hal_uart.c` missing | Enable USART1 in CubeMX and regenerate, or copy the file from the F1 package |
| Build fails after CubeMX regen: `bmp280.c` missing | Re-add `Core/Src/bmp280.c` to `C_SOURCES` |
| Board does not start | HSE crystal missing/faulty; check the 8 MHz crystal and load capacitors |
| SWD script says `read failed` | Board not running, ST-Link disconnected, or ELF does not match flashed firmware |

---

## Notes and limitations

- The driver uses **blocking** I2C. That is fine at 100 kHz and 2 Hz sampling;
  switch to interrupt/DMA if the main loop needs to do other work.
- Sampling is **normal mode** (continuous). For low power, use
  `BMP280_MODE_FORCED` and sleep between measurements.
- Altitude is computed against a fixed sea-level pressure of `101325 Pa`, so it
  is relative, not GPS-accurate.
- The linker script targets **64 KB flash**. Many Blue Pill clones report
  128 KB; the current image (~34 KB) fits either way.
- The Blue Pill's native USB port is **not** used; there is no USB CDC
  implementation. Use the UART or SWD paths above.

---

## Credits

- STM32 HAL and CMSIS from STMicroelectronics.
- BMP280 compensation algorithm from the Bosch BMP280 datasheet.
- Project structure generated with STM32CubeMX.
