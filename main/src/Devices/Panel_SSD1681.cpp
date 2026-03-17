#include "Panel_SSD1681.hpp"
#include <lgfx/v1/Bus.hpp>
#include <lgfx/v1/platforms/common.hpp>
#include <lgfx/v1/misc/pixelcopy.hpp>
#include <lgfx/v1/misc/colortype.hpp>
#include <algorithm>

#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif

namespace lgfx
{
 inline namespace v1
 {

// 4x4 Bayer threshold matrix (same as Panel_GDEW0154M09 for consistency)
static constexpr uint8_t Bayer[16] = { 8, 200, 40, 232, 72, 136, 104, 168, 56, 248, 24, 216, 120, 184, 88, 152 };

// SSD1681 command definitions
static constexpr uint8_t CMD_DRIVER_OUTPUT_CTRL   = 0x01;
static constexpr uint8_t CMD_DATA_ENTRY_MODE       = 0x11;
static constexpr uint8_t CMD_SET_RAM_X_ADDR        = 0x44;
static constexpr uint8_t CMD_SET_RAM_Y_ADDR        = 0x45;
static constexpr uint8_t CMD_BORDER_WAVEFORM       = 0x3C;
static constexpr uint8_t CMD_TEMP_SENSOR           = 0x18;
static constexpr uint8_t CMD_DISP_UPDATE_CTRL1     = 0x21;
static constexpr uint8_t CMD_DISP_UPDATE_CTRL2     = 0x22;
static constexpr uint8_t CMD_WRITE_RAM_BW          = 0x24;
static constexpr uint8_t CMD_MASTER_ACTIVATION     = 0x20;
static constexpr uint8_t CMD_SET_RAM_X_COUNTER     = 0x4E;
static constexpr uint8_t CMD_SET_RAM_Y_COUNTER     = 0x4F;
static constexpr uint8_t CMD_SW_RESET              = 0x12;
static constexpr uint8_t CMD_DEEP_SLEEP            = 0x10;

Panel_SSD1681::Panel_SSD1681(void)
{
    _cfg.dummy_read_bits = 0;
    _epd_mode = epd_mode_t::epd_quality;
    _auto_display = false; // Manual refresh only — prevents re-triggering on every pushImage
}

color_depth_t Panel_SSD1681::setColorDepth(color_depth_t depth)
{
    _write_depth = color_depth_t::rgb565_2Byte;
    _read_depth  = color_depth_t::rgb565_2Byte;
    return color_depth_t::rgb565_2Byte;
}

size_t Panel_SSD1681::_get_buffer_length(void) const
{
    // 1-bit per pixel: ceil(width/8) * height
    return ((_cfg.panel_width + 7) & ~7u) * _cfg.panel_height >> 3;
}

bool Panel_SSD1681::init(bool use_reset)
{
    pinMode(_cfg.pin_busy, pin_mode_t::input);

    if (!Panel_HasBuffer::init(use_reset))
    {
        return false;
    }

    // Pre-fill buffer to white (SSD1681: 1 = white)
    memset(_buf, 0xFF, _get_buffer_length());

    _wait_busy(1000);

    startWrite(true);

    // Software Reset — clears internal registers
    _bus->writeCommand(CMD_SW_RESET, 8);
    delay(10);
    _wait_busy(1000);

    // Driver Output Control: MUX gate lines = panel_height - 1
    _bus->writeCommand(CMD_DRIVER_OUTPUT_CTRL, 8);
    _bus->writeData((_cfg.panel_height - 1) & 0xFF, 8);  // e.g. 199 = 0xC7
    _bus->writeData((_cfg.panel_height - 1) >> 8,   8);
    _bus->writeData(0x00, 8);                             // GD=0, SM=0, TB=0

    // Data Entry Mode: Y-increment, X-increment, address counter on X axis
    _bus->writeCommand(CMD_DATA_ENTRY_MODE, 8);
    _bus->writeData(0x03, 8);

    // Set RAM X address range: 0x00 to (width/8 - 1)
    _bus->writeCommand(CMD_SET_RAM_X_ADDR, 8);
    _bus->writeData(0x00, 8);
    _bus->writeData((_cfg.panel_width / 8) - 1, 8);  // e.g. 24 = 0x18 for 200 px

    // Set RAM Y address range: 0x0000 to (height - 1)
    _bus->writeCommand(CMD_SET_RAM_Y_ADDR, 8);
    _bus->writeData(0x00, 8);
    _bus->writeData(0x00, 8);
    _bus->writeData((_cfg.panel_height - 1) & 0xFF, 8);
    _bus->writeData((_cfg.panel_height - 1) >> 8,   8);

    // Border waveform: follow LUT (VSH2 level)
    _bus->writeCommand(CMD_BORDER_WAVEFORM, 8);
    _bus->writeData(0x05, 8);

    // Temperature sensor: use internal sensor
    _bus->writeCommand(CMD_TEMP_SENSOR, 8);
    _bus->writeData(0x80, 8);

    // Display Update Control 1: normal mode
    _bus->writeCommand(CMD_DISP_UPDATE_CTRL1, 8);
    _bus->writeData(0x00, 8);
    _bus->writeData(0x80, 8);

    // Set RAM X counter to start
    _bus->writeCommand(CMD_SET_RAM_X_COUNTER, 8);
    _bus->writeData(0x00, 8);

    // Set RAM Y counter to start
    _bus->writeCommand(CMD_SET_RAM_Y_COUNTER, 8);
    _bus->writeData(0x00, 8);
    _bus->writeData(0x00, 8);

    _wait_busy(1000);

    endWrite();

    _range_mod.top    = INT16_MAX;
    _range_mod.left   = INT16_MAX;
    _range_mod.right  = 0;
    _range_mod.bottom = 0;

    return true;
}

bool Panel_SSD1681::_wait_busy(uint32_t timeout_ms)
{
    if (_cfg.pin_busy < 0) return true;
    // SSD1681 BUSY: LOW = busy, HIGH = idle
    if (!gpio_in(_cfg.pin_busy))
    {
        uint32_t start = millis();
        while (!gpio_in(_cfg.pin_busy))
        {
            if (millis() - start > timeout_ms) return false;
            delay(1);
        }
    }
    return true;
}

bool Panel_SSD1681::displayBusy(void)
{
    // Returns true when controller is busy (BUSY pin LOW)
    return _cfg.pin_busy >= 0 && !gpio_in(_cfg.pin_busy);
}

void Panel_SSD1681::waitDisplay(void)
{
    _wait_busy(5000);
}

void Panel_SSD1681::_send_framebuffer(void)
{
    _wait_busy(5000);

    // Reset RAM address counters to top-left before writing
    _bus->writeCommand(CMD_SET_RAM_X_COUNTER, 8);
    _bus->writeData(0x00, 8);

    _bus->writeCommand(CMD_SET_RAM_Y_COUNTER, 8);
    _bus->writeData(0x00, 8);
    _bus->writeData(0x00, 8);

    // Stream the B/W framebuffer into display RAM
    _bus->writeCommand(CMD_WRITE_RAM_BW, 8);
    size_t len = _get_buffer_length();
    if (_invert ^ _cfg.invert)
    {
        // Invert all bytes: black ↔ white
        for (size_t i = 0; i < len; ++i)
        {
            _bus->writeData(~_buf[i], 8);
        }
    }
    else
    {
        _bus->writeBytes(_buf, len, true, false);
    }

    // Full-update refresh sequence
    _bus->writeCommand(CMD_DISP_UPDATE_CTRL2, 8);
    _bus->writeData(0xF7, 8);

    _bus->writeCommand(CMD_MASTER_ACTIVATION, 8);

    _wait_busy(5000);
}

void Panel_SSD1681::display(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w, uint_fast16_t h)
{
    if (w > 0 && h > 0)
    {
        _range_mod.left   = std::min<int16_t>(_range_mod.left,   (int16_t)x);
        _range_mod.right  = std::max<int16_t>(_range_mod.right,  (int16_t)(x + w - 1));
        _range_mod.top    = std::min<int16_t>(_range_mod.top,    (int16_t)y);
        _range_mod.bottom = std::max<int16_t>(_range_mod.bottom, (int16_t)(y + h - 1));
    }

    if (_range_mod.empty()) return;

    _range_mod.top    = INT16_MAX;
    _range_mod.left   = INT16_MAX;
    _range_mod.right  = 0;
    _range_mod.bottom = 0;

    _send_framebuffer();
}

void Panel_SSD1681::setInvert(bool invert)
{
    _invert = invert;
}

void Panel_SSD1681::setSleep(bool flg)
{
    if (flg)
    {
        startWrite();
        _wait_busy(2000);
        _bus->writeCommand(CMD_DEEP_SLEEP, 8);
        _bus->writeData(0x01, 8);
        endWrite();
    }
    else
    {
        init(true);
    }
}

void Panel_SSD1681::setPowerSave(bool flg)
{
    // Reuse sleep for power save — SSD1681 has no separate idle mode
    setSleep(flg);
}

void Panel_SSD1681::_draw_pixel(uint_fast16_t x, uint_fast16_t y, uint32_t value)
{
    _rotate_pos(x, y);
    uint32_t idx = ((_cfg.panel_width + 7) & ~7u) * y + x;
    bool white = (256 <= value + Bayer[(x & 3) | ((y & 3) << 2)]);
    if (white) _buf[idx >> 3] |=   0x80 >> (idx & 7);
    else        _buf[idx >> 3] &= ~(0x80 >> (idx & 7));
}

bool Panel_SSD1681::_read_pixel(uint_fast16_t x, uint_fast16_t y)
{
    _rotate_pos(x, y);
    uint32_t idx = ((_cfg.panel_width + 7) & ~7u) * y + x;
    return _buf[idx >> 3] & (0x80 >> (idx & 7));
}

void Panel_SSD1681::writeFillRectPreclipped(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w, uint_fast16_t h, uint32_t rawcolor)
{
    uint_fast16_t xs = x, xe = x + w - 1;
    uint_fast16_t ys = y, ye = y + h - 1;
    _xs = xs; _ys = ys; _xe = xe; _ye = ye;

    _range_mod.left   = std::min<int16_t>(_range_mod.left,   (int16_t)xs);
    _range_mod.right  = std::max<int16_t>(_range_mod.right,  (int16_t)xe);
    _range_mod.top    = std::min<int16_t>(_range_mod.top,    (int16_t)ys);
    _range_mod.bottom = std::max<int16_t>(_range_mod.bottom, (int16_t)ye);

    swap565_t color;
    color.raw = rawcolor;
    uint32_t value = (color.R8() + ((uint32_t)color.G8() << 1) + color.B8()) >> 2;

    y = ys;
    do {
        x = xs;
        uint32_t idx = ((_cfg.panel_width + 7) & ~7u) * y + x;
        auto btbl = &Bayer[(y & 3) << 2];
        do {
            bool white = (256 <= value + btbl[x & 3]);
            if (white) _buf[idx >> 3] |=   0x80 >> (idx & 7);
            else        _buf[idx >> 3] &= ~(0x80 >> (idx & 7));
            ++idx;
        } while (++x <= xe);
    } while (++y <= ye);
}

void Panel_SSD1681::writeImage(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w, uint_fast16_t h, pixelcopy_t* param, bool use_dma)
{
    _range_mod.left   = std::min<int16_t>(_range_mod.left,   (int16_t)x);
    _range_mod.right  = std::max<int16_t>(_range_mod.right,  (int16_t)(x + w - 1));
    _range_mod.top    = std::min<int16_t>(_range_mod.top,    (int16_t)y);
    _range_mod.bottom = std::max<int16_t>(_range_mod.bottom, (int16_t)(y + h - 1));

    auto readbuf = (swap565_t*)alloca(w * sizeof(swap565_t));
    auto sx = param->src_x32;
    uint_fast16_t ye = y + h;
    do {
        uint32_t prev_pos = 0, new_pos = 0;
        do {
            new_pos = param->fp_copy(readbuf, prev_pos, w, param);
            if (new_pos != prev_pos)
            {
                do {
                    auto c = readbuf[prev_pos];
                    _draw_pixel(x + prev_pos, y, (c.R8() + ((uint32_t)c.G8() << 1) + c.B8()) >> 2);
                } while (new_pos != ++prev_pos);
            }
        } while (w != new_pos && w != (prev_pos = param->fp_skip(new_pos, w, param)));
        param->src_x32 = sx;
        param->src_y++;
    } while (++y < ye);
}

void Panel_SSD1681::writePixels(pixelcopy_t* param, uint32_t length, bool use_dma)
{
    _range_mod.left   = std::min<int16_t>(_range_mod.left,   (int16_t)_xs);
    _range_mod.right  = std::max<int16_t>(_range_mod.right,  (int16_t)_xe);
    _range_mod.top    = std::min<int16_t>(_range_mod.top,    (int16_t)_ys);
    _range_mod.bottom = std::max<int16_t>(_range_mod.bottom, (int16_t)_ye);

    static constexpr uint32_t buflen = 16;
    swap565_t colors[buflen];
    int bufpos = buflen;
    uint_fast16_t xpos = _xpos, ypos = _ypos;
    do {
        if (bufpos == buflen)
        {
            param->fp_copy(colors, 0, std::min(length, (uint32_t)buflen), param);
            bufpos = 0;
        }
        auto c = colors[bufpos++];
        _draw_pixel(xpos, ypos, (c.R8() + ((uint32_t)c.G8() << 1) + c.B8()) >> 2);
        if (++xpos > _xe)
        {
            xpos = _xs;
            if (++ypos > _ye) ypos = _ys;
        }
    } while (--length);
    _xpos = xpos;
    _ypos = ypos;
}

void Panel_SSD1681::readRect(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w, uint_fast16_t h, void* dst, pixelcopy_t* param)
{
    auto readbuf = (swap565_t*)alloca(w * sizeof(swap565_t));
    param->src_data = readbuf;
    int32_t readpos = 0;
    uint_fast16_t ye = y + h;
    do {
        for (uint_fast16_t i = 0; i < w; ++i)
        {
            readbuf[i] = _read_pixel(x + i, y) ? (swap565_t)-1 : swap565_t{};
        }
        param->src_x32 = 0;
        readpos = param->fp_copy(dst, readpos, readpos + w, param);
    } while (++y < ye);
}

 } // inline namespace v1
} // namespace lgfx
