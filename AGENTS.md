# Agent guide for this repo

## What this repo is

Arduino BSP for **Nordic nRF54L05 / nRF54L10 / nRF54L15** with the
**s145 SoftDevice v10.0.1**. Derived from `Adafruit_nRF52_Arduino` and
reworked for nRF54L peripherals.

**PlatformIO only.** Consumed exclusively through
[meshtastic/platform-nordicnrf54](https://github.com/meshtastic/platform-nordicnrf54).
There is no `platform.txt`, `boards.txt`, or Arduino IDE / Board
Manager support. Do not propose adding them.

## Companion repos

| Repo | Role |
|---|---|
| [`meshtastic/platform-nordicnrf54`](https://github.com/meshtastic/platform-nordicnrf54) | PlatformIO platform: build flags, board JSONs, upload tooling, examples |
| [`meshtastic/nRF54_Bootloader`](https://github.com/meshtastic/nRF54_Bootloader) | DFU bootloader source + per-board hex. PIO package `framework-arduinoadafruitnrf54-bootloader` |

## Project conventions

### Commit messages

- **Never add `Co-Authored-By: Claude` (or any AI attribution) trailers.**
- Imperative subject, terse but specific. Reference SHAs of related
  prior commits where helpful.
- Multi-paragraph body for non-trivial changes: state the symptom, the
  root cause, and what the fix does.

### Code style

- Default to writing no comments. Add one only when the *why* is
  non-obvious — a hidden constraint, a workaround, a behavior that
  would surprise a reader. Don't explain *what* the code does.
- Don't add backwards-compat shims, dead branches, or speculative
  abstractions. Trust framework guarantees.
- C++17 is the standard; no RTTI, no exceptions (set by the platform).

### Cross-repo dependencies

Some fixes belong in `platform-nordicnrf54`
(`builder/frameworks/arduino/adafruit.py`), not here:

- Build flags (`-mcpu`, `-mfpu`, include paths, CPPDEFINES)
- Board JSON metadata
- Upload tooling
- LDF / library resolution

Some fixes belong here (the framework):

- C/C++ source code, headers, linker scripts, variants
- `library.properties` for bundled libraries
- `nrfx_config.h` and per-driver guards

When in doubt: if the change affects how the compiler is invoked, it's
platform-side. If it affects what gets compiled, it's framework-side.

## Architectural fixed points (don't accidentally break these)

### `nrf54l_compat.h` is force-included by the platform

The platform's
[`builder/frameworks/arduino/adafruit.py`](https://github.com/meshtastic/platform-nordicnrf54/blob/master/builder/frameworks/arduino/adafruit.py)
adds `-include cores/nRF5/nordic/nrf54l_compat.h` to CCFLAGS. This
aliases nRF52 peripheral names to nRF54L instances: `NRF_PWM0..2` ->
`NRF_PWM20..22`, `NRF_SPIM0/2` -> `NRF_SPIM00/21`, `NRF_TWIM0/1` ->
`NRF_TWIM20/22`, `NRF_TWIS0/1` -> `NRF_TWIS20/22`, `NRF_GPIOTE` ->
`NRF_GPIOTE20`, `NRF_QDEC` -> `NRF_QDEC20`, plus the combined SPIM/TWIM
IRQ names -> `SERIAL20/22` and `QDEC_IRQn` -> `QDEC20_IRQn`. **The
Adafruit PWM, Tone, SPI, Wire and RotaryEncoder code and the variant pin
tables use these names unmodified because of this header.**

Scope rule for `nrf54l_compat.h`: **symbol-name aliases only**.
Register-shape changes (split-bank `INTENSETn`, split
`DRIVE0`/`DRIVE1` fields) must NOT be aliased — the nrfx HAL uses
`#if defined(...)` checks on the legacy macros as chip-detection
markers, and aliasing them makes the HAL take the wrong branch.
Rewrite the consuming source in those cases (see `WInterrupts.c`
and `wiring_digital.c` for two existing precedents).

### nrfx driver gating is test-driven

Every driver `.c` file in `cores/nRF5/nordic/nrfx/drivers/src/` is
wrapped in `#if NRFX_CHECK(NRFX_<X>_ENABLED) ... #endif`, and
`cores/nRF5/nordic/nrfx_config.h` sets each driver explicitly to `1`,
or to `0` with a comment naming the error that prompted it.
`NRFX_CHECK` treats an undefined macro as 0, so a driver added by an
nrfx update stays compiled out until it gets its own `_ENABLED 1` line.
**Drivers are disabled only after the compiler flags a specific error.**
The IPCT helper (`nrfx/helpers/internal/nrfx_gppiv1_ipct.c`) is gated
the same way by `NRFX_IPCT_ENABLED`.

When a new driver fails to compile, set it to 0 in `nrfx_config.h`
with a one-line comment naming the error. Do not
preemptively disable drivers just because the framework doesn't link
against them — the linker eliminates unused code via `--gc-sections`.

### SAADC lives in `wiring_analog_nRF54L.c`

`cores/nRF5/wiring_analog_nRF54L.c` is the only SAADC implementation.
nRF54L's SAADC differs from nRF52: 0.9 V internal reference (not
0.6 V), multiplier gain enum (`Gain2_8` = 2/8, not `Gain1_6` = 1/6),
TACQ in 125 ns steps (`(TACQ+1) * 125 ns`, 1..319, up to 40 us) instead
of an enum, a new TCONV field, byte-count `MAXCNT` (not sample count),
structured PSELP (`CONNECT | PORT | PIN`, not `AnalogInput0..7`).

### No MBR: the application forwards SoftDevice interrupts

s145 ships without an MBR. The DFU bootloader owns RRAM `0x0`, the
application starts at `0x8000` with its own vector table and forwards the
SoftDevice-owned interrupts and SVCs (`cores/nRF5/nordic/sd_isr.S`) to the
handler table the SoftDevice publishes at its base (`__softdevice_start__`).
The SoftDevice reset handler runs once from `wiring.c` before any `sd_*`
call. Nothing in the vector table may shadow the forwarded entries.

### Linker symbols pin the memory map

`cores/nRF5/linker/nrf54_common.ld` defines `__flash_arduino_start` and
`__flash_arduino_end` so InternalFS / `flash_nrf5x.c` work
chip-independently. Per-chip values (from `nrf54l<chip>_s145_v10.ld`):

| Chip | App FLASH | InternalFS | DFU settings page | SoftDevice |
|---|---|---|---|---|
| nRF54L05 | `0x8000 – 0x47000` | `0x47000 – 0x4E000` | `0x4F000` | `0x5A800` |
| nRF54L10 | `0x8000 – 0xC7000` | `0xC7000 – 0xCE000` | `0xCF000` | `0xDA800` |
| nRF54L15 | `0x8000 – 0x147000` | `0x147000 – 0x14E000` | `0x14F000` | `0x15A800` |

App RAM ends at `0x20017F80` / `0x2002FF80` / `0x2003FD80` (L05 96 KB, L10
192 KB, L15 256 KB); the bootloader keeps its BLE peer data and the
double-reset marker in the 128 bytes above. On the L15, `0x2003FE00 –
0x20040000` stays free for the FLPR's saved context (`VPR00_VPRSAVEADDR`).
Both sides must agree, so change the layout in the bootloader repo's
`linker/` scripts in the same step.

### SoftDevice files are split by SoC family, not by SoC

`sdk-nrf-bm` ships s145 under a per-family directory (`nrf54l`, `nrf54lm`,
`nrf54ls`, `nrf54lv`) holding one API header set and one hex per SoC in
that family, and this tree mirrors that:

```
cores/nRF5/nordic/softdevice/s145_nrf54l_10.0.1_API/   L05 / L10 / L15
bootloader/s145/10.0.1/nrf54l/s145_nrf54l{05,10,15}_10.0.1_softdevice.hex
```

The board JSON picks the family with `build.softdevice.sd_family` and the
hex with `build.softdevice.sd_soc`.

`nrf_nvic.h` in the API directory is a hand-written shim, not a Nordic
file; carry it over when the SoftDevice is updated.

### XIAO Wire routes to TWIM22

The default `Wire` instance (`NRF_TWIM0` → `NRF_TWIM20` via compat) shares
the SERIAL20 instance with the XIAO console UARTE20. The XIAO variants
override `WIRE_TWIM` / `WIRE_TWIS` / `WIRE_IRQN` / `WIRE_IRQ_HANDLER` in
their `variant.h` to point at TWIM22 on D4/D5. Don't remove the override
without verifying the routing on actual hardware.

nRF54L serial peripherals ignore `PSEL` writes while enabled: configure
pins first, then enable. A TWIM NACK leaves the bus held until a STOP
task.

### `Serial` aliases to `Serial1`

nRF54L has no USB peripheral. `Uart.h` defines `Serial` as
`Serial1` so portable Arduino sketches compile. On XIAO boards
`Serial1` runs through the on-board SAMD11 USB-CDC bridge.

## What's in the tree (orientation)

```
cores/nRF5/                  - core sources (Arduino API + FreeRTOS port + nrfx tree)
  Arduino.h                  - main include
  Uart.{cpp,h}               - UARTE-backed HardwareSerial (Serial1 = primary)
  Wire/SPI/HardwarePWM       - register-direct via HAL inlines
  WInterrupts.c              - attachInterrupt; uses HAL nrf_gpiote_int_*
  wiring_analog_nRF54L.c     - SAADC
  freertos/                  - FreeRTOS kernel (capital-S Source/) + GRTC port
  linker/                    - .ld scripts (chip + common), app at 0x8000
  nordic/
    nrf54l_compat.h          - force-included; aliases nRF52 names → nRF54L
    sd_isr.S/.c              - SoftDevice interrupt + SVC forwarding (no MBR)
    nrfx/                    - upstream Nordic nrfx (mostly dead via guards)
      drivers/src/*.c        - all wrapped in #if NRFX_<X>_ENABLED
    nrfx_config.h            - one place to flip drivers on/off
    softdevice/s145_nrf54l_10.0.1_API/ - SoftDevice headers
libraries/                   - PIO LDF-discovered bundled libs
  Bluefruit54Lib             - BLE API on top of s145
  nRF54Crypto                - CRACEN + TinyCrypt for LESC (replaces CC310)
  Adafruit_LittleFS          - filesystem
  InternalFileSytem          - LittleFS-on-sd_flash for bonding
  Wire/SPI/Servo/PDM/SoftwareSerial/RotaryEncoder
variants/                    - per-board pin tables
  xiao_nrf54l15(_sense)
  nrf54l05dk / nrf54l10dk / nrf54l15dk
bootloader/s145/10.0.1/      - SoftDevice hex under nrf54l/
                               (bootloader hex lives in nRF54_Bootloader)
tests/blink/                 - CI smoke test
tests/libraries/             - CI compile test for the bundled libraries
tests/core/                  - core tests to run on a board, CI only builds them
.github/workflows/githubci.yml  - PIO matrix build for all 5 variants
```
