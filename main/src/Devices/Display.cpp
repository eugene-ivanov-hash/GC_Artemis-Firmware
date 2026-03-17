#include "Display.h"
#include <Pins.hpp>
#include "Util/Services.h"

#ifndef CONFIG_CM_DISPLAY_EINK
#include "Settings/Settings.h"
#endif

Display::Display(uint8_t revision) : revision(revision){
	setupBus();
	setupPanel();

	panel.setBus(&bus);
	lgfx.setPanel(&panel);
	lgfx.init();
}

Display::~Display(){
	bus.release();
}

void Display::setupBus(){
#ifdef CONFIG_CM_DISPLAY_EINK
	static constexpr uint32_t SpiFreq = 4000000;   // SSD1681 max ~10 MHz; 4 MHz is safe
#else
	static constexpr uint32_t SpiFreq = 40000000;
#endif

	lgfx::Bus_SPI::config_t cfg = {
		.freq_write  = SpiFreq,
		.freq_read   = SpiFreq,
		.pin_sclk    = (int16_t) Pins::get(Pin::TftSck),
		.pin_miso    = -1,
		.pin_mosi    = (int16_t) Pins::get(Pin::TftMosi),
		.pin_dc      = (int16_t) Pins::get(Pin::TftDc),
		.spi_mode    = 0,
		.spi_3wire   = false,
		.use_lock    = false,
		.dma_channel = LGFX_ESP32_SPI_DMA_CH,
		.spi_host    = SPI2_HOST
	};
	bus.config(cfg);
}

void Display::setupPanel(){
#ifdef CONFIG_CM_DISPLAY_EINK
	lgfx::Panel_Device::config_t cfg = {
			.pin_cs          = (int16_t) Pins::get(Pin::EinkCs),
			.pin_rst         = (int16_t) Pins::get(Pin::TftRst),
			.pin_busy        = (int16_t) Pins::get(Pin::EinkBusy),
			.memory_width    = 200,
			.memory_height   = 200,
			.panel_width     = 200,
			.panel_height    = 200,
			.offset_x        = 0,
			.offset_y        = 0,
			.offset_rotation = 0,
			.readable        = false,
			.invert          = false,
			.rgb_order       = false,
			.dlen_16bit      = false,
			.bus_shared      = false
	};
#else
	auto& settings = *(Settings*) Services.get(Service::Settings);

	uint8_t rotation;
	if(revision == 2){
		rotation = settings.get().screenRotate ? 1 : 3;
	}else{
		rotation = settings.get().screenRotate ? 3 : 1;
	}

	lgfx::Panel_Device::config_t cfg = {
			.pin_cs          = -1,
			.pin_rst         = (int16_t) Pins::get(Pin::TftRst),
			.pin_busy        = -1,
			.memory_width    = 132,
			.memory_height   = 132,
			.panel_width     = 128,
			.panel_height    = 128,
			.offset_x        = 2,
			.offset_y        = 1,
			.offset_rotation = rotation,
			.readable        = false,
			.invert          = false,
			.rgb_order       = false,
			.dlen_16bit      = false,
			.bus_shared      = false
	};
#endif
	panel.config(cfg);
	panel.setBus(&bus);
}

LGFX_Device& Display::getLGFX(){
	return lgfx;
}

void Display::drawTest(){
#ifdef CONFIG_CM_DISPLAY_EINK
	printf("Draw test (e-ink)...\n");
	lgfx.fillScreen(TFT_WHITE);
	lgfx.setTextColor(TFT_BLACK);
	lgfx.setCursor(10, 10);
	lgfx.printf("E-ink test\n");
	lgfx.drawRect(0, 0, 200, 200, TFT_BLACK);
	lgfx.display();
#else
	printf("Draw test (TFT)...\n");
	lgfx.clear(TFT_RED);
	lgfx.setCursor(10, 10);
	lgfx.printf("Hello TFT\n");
	lgfx.drawLine(0, 0, 127, 0, TFT_GREEN);
	lgfx.drawLine(0, 0, 0, 127, TFT_GREEN);
	lgfx.drawLine(0, 127, 127, 127, TFT_GREEN);
	lgfx.drawLine(127, 0, 127, 127, TFT_GREEN);
#endif
	printf("Done.\n");
}

void Display::setRotation(bool rotation){
#ifdef CONFIG_CM_DISPLAY_EINK
	// E-ink does not support live rotation
	(void)rotation;
#else
	uint8_t val;
	if(revision == 2){
		val = rotation ? 1 : 3;
	}else{
		val = rotation ? 3 : 1;
	}

	lgfx::Panel_Device::config_t cfg = lgfx.getPanel()->config();
	if(val == cfg.offset_rotation) return;

	cfg.offset_rotation = val;
	panel.config(cfg);
	lgfx.setPanel(&panel);
	lgfx.init();
#endif
}
