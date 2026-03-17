#ifndef CLOCKSTAR_FIRMWARE_DISPLAY_H
#define CLOCKSTAR_FIRMWARE_DISPLAY_H

#include <LovyanGFX.h>
#include "sdkconfig.h"

#ifdef CONFIG_CM_DISPLAY_EINK
#include "Panel_SSD1681.hpp"
#endif

class Display {
public:
	Display(uint8_t revision);
	virtual ~Display();

	LGFX_Device& getLGFX();

	void drawTest();

	// No-op on e-ink; updates panel rotation on TFT
	void setRotation(bool rotation);

#ifdef CONFIG_CM_DISPLAY_EINK
	static constexpr uint16_t Width  = 200;
	static constexpr uint16_t Height = 200;
#else
	static constexpr uint16_t Width  = 128;
	static constexpr uint16_t Height = 128;
#endif

private:
#ifdef CONFIG_CM_DISPLAY_EINK
	lgfx::Panel_SSD1681  panel;
#else
	lgfx::Panel_ST7735S  panel;
#endif
	lgfx::Bus_SPI bus;
	LGFX_Device lgfx;

	void setupBus();
	void setupPanel();

	const uint8_t revision;
};


#endif //CLOCKSTAR_FIRMWARE_DISPLAY_H
