#ifndef CLOCKSTAR_FIRMWARE_LVGL_H
#define CLOCKSTAR_FIRMWARE_LVGL_H


#include "Devices/Display.h"
#include "LVScreen.h"
#include "Util/Threaded.h"
#include <hal/lv_hal_disp.h>

class LVGL : public Threaded {
public:
	LVGL(Display& display);
	virtual ~LVGL();

	lv_disp_t* disp() const;

	void startScreen(std::function<std::unique_ptr<LVScreen>()> create);

	/** startScreen should be called immediately after this function. */
	void stopScreen();

	void rotateScreen(bool rotation);

private:
	Display& display;

	// Buffer holds Display::Width * Rows pixels at 2 bytes/pixel (RGB565).
	// E-ink: 200 px wide, 10-row strips. TFT: 128 px wide, 32-row strips.
	static constexpr uint16_t BufRows = Display::Width == 200 ? 10 : 32;
	uint8_t drawBuffer[2 * Display::Width * BufRows];

	lv_disp_draw_buf_t lvDrawBuf;
	lv_disp_drv_t lvDispDrv;
	lv_disp_t* lvDisplay;

	static void flush(lv_disp_drv_t* dispDrv, const lv_area_t* area, lv_color_t* pixels);

	void loop() override;

	std::unique_ptr<LVScreen> currentScreen;

//	std::mutex mutex;
};


#endif //CLOCKSTAR_FIRMWARE_LVGL_H
