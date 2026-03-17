# E-ink Display Integration

Replacement of the TFT ST7735S (128×128) with a **WeAct 1.54" e-ink display**
(SSD1681 controller, 200×200 pixels, 1-bit black/white, 3.3 V I/O).

---

## Wiring

Connect the e-ink display to the ESP32-S3 as follows.

### Hardware Revision 1 (Rev1)

| E-ink Pin | Signal   | ESP32-S3 GPIO |
|-----------|----------|---------------|
| VCC       | 3.3 V    | 3.3 V rail    |
| GND       | Ground   | GND           |
| SDA       | SPI MOSI | GPIO **40**   |
| SCL       | SPI CLK  | GPIO **41**   |
| D/C       | Data/Cmd | GPIO **39**   |
| RES       | Reset    | GPIO **38**   |
| CS        | Chip Sel | GPIO **16**   |
| BUSY      | Busy     | GPIO **15**   |

### Hardware Revision 2 (Rev2)

| E-ink Pin | Signal   | ESP32-S3 GPIO |
|-----------|----------|---------------|
| VCC       | 3.3 V    | 3.3 V rail    |
| GND       | Ground   | GND           |
| SDA       | SPI MOSI | GPIO **35**   |
| SCL       | SPI CLK  | GPIO **36**   |
| D/C       | Data/Cmd | GPIO **48**   |
| RES       | Reset    | GPIO **34**   |
| CS        | Chip Sel | GPIO **16**   |
| BUSY      | Busy     | GPIO **15**   |

> **Note:** SDA/SCL/D\C/RES reuse the same physical GPIO pads as the old TFT.
> CS (GPIO 16) and BUSY (GPIO 15) are newly assigned — they were unused before.

---

## Selecting the Display at Build Time

Use `idf.py menuconfig` → **"Display type"** to switch between displays:

| Option | Value | Display |
|--------|-------|---------|
| `CM_DISPLAY_TFT` *(default)* | TFT ST7735S | Original 128×128 TFT — full speed, rotation supported |
| `CM_DISPLAY_EINK` | E-ink SSD1681 | WeAct 1.54" 200×200 — Bayer-dithered, ~300 ms refresh |

Or set it directly via `sdkconfig`:
```
CONFIG_CM_DISPLAY_EINK=y   # e-ink
CONFIG_CM_DISPLAY_TFT=y    # TFT (default)
```

The flag gates all differences: panel type, SPI clock, resolution, CS/BUSY pins,
and the flush-callback refresh trigger. No source files outside `Display.*` and
`LVGL.*` need to change when switching display types.

---


### New files

| File | Purpose |
|------|---------|
| `main/src/Devices/Panel_SSD1681.hpp` | LovyanGFX panel class declaration |
| `main/src/Devices/Panel_SSD1681.cpp` | SSD1681 driver implementation |

### Modified files

| File | Change |
|------|--------|
| `main/src/Pins.hpp` | Added `EinkCs`, `EinkBusy` to `Pin` enum |
| `main/src/Pins.cpp` | Mapped `EinkCs`→GPIO 16, `EinkBusy`→GPIO 15 for both revisions |
| `main/src/Devices/Display.h` | Panel type changed from `Panel_ST7735S` to `Panel_SSD1681` |
| `main/src/Devices/Display.cpp` | SPI clock 4 MHz, CS/BUSY pins added, panel size 200×200, `setRotation()` → no-op |
| `main/src/LV_Interface/LVGL.h` | Draw buffer resized to 200×10 row-strips (4 000 bytes) |
| `main/src/LV_Interface/LVGL.cpp` | Resolution 200×200; flush calls `lgfx.display()` + `lgfx.waitDisplay()` on last area |

---

## Driver Design (`Panel_SSD1681`)

The driver extends LovyanGFX's `Panel_HasBuffer` — the same base used by the
built-in `Panel_GDEW0154M09` — so it integrates transparently with the existing
`Display` / `LVGL` stack.

### Internal framebuffer

`Panel_HasBuffer` allocates a **5 000-byte** 1-bit buffer
(`200 × 200 / 8 = 5 000 bytes`) in DMA-capable RAM at init time.
Every `pushImage()` call from the LVGL flush callback writes into this buffer
using **4×4 Bayer dithering** (RGB565 → 1-bit).

### Refresh strategy

`_auto_display` is set to `false` so that LovyanGFX does **not** trigger an
e-ink refresh on every `endWrite()`. Instead, the LVGL flush callback calls
`lgfx.display()` only when `lv_disp_flush_is_last()` returns `true` (i.e. after
all dirty screen regions have been rendered into the buffer). This produces a
single physical refresh per LVGL frame (~300 ms full update).

### Init sequence (SSD1681)

1. Software Reset (`0x12`) — clears all registers
2. Driver Output Control (`0x01`) — set gate lines to 199
3. Data Entry Mode (`0x11`, `0x03`) — X-increment, Y-increment (top-left origin)
4. RAM X range (`0x44`) — 0 … 24 (25 bytes × 8 = 200 px)
5. RAM Y range (`0x45`) — 0 … 199
6. Border waveform (`0x3C`, `0x05`)
7. Internal temperature sensor (`0x18`, `0x80`)
8. Display Update Control 1 (`0x21`, `0x00 0x80`)
9. Reset RAM address counters (`0x4E`, `0x4F`)
10. Wait BUSY HIGH

### Full-refresh sequence

1. Reset RAM address counters (`0x4E`, `0x4F`)
2. Write 5 000 bytes to B/W RAM (`0x24`)
3. Display Update Control 2 (`0x22`, `0xF7`) — full-update LUT
4. Master Activation (`0x20`)
5. Wait BUSY HIGH (~300 ms)

### Sleep / wake

- **Sleep:** Deep Sleep command (`0x10`, `0x01`)
- **Wake:** Full re-init (`init(true)`) — hardware reset + init sequence

---

## Behaviour Notes

- **Rotation** is not supported at runtime (`setRotation()` is a no-op kept for
  API compatibility with `SettingsScreen`).
- **SPI clock** is 4 MHz (SSD1681 maximum). The old TFT ran at 40 MHz.
- **Refresh rate** is limited to ~1–2 FPS by the e-ink full-update cycle.
  This is expected for a smartwatch watchface use-case.
- **Color rendering:** LVGL continues to render in 16-bit RGB565. The Bayer
  dithering in the panel driver converts each pixel to 1-bit (black/white) in
  software before the buffer is sent to the display.
