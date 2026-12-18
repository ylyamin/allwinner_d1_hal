/*
 * File: jd9365_720x1280.h
 */
#ifndef JD9365_720X1280_H_
#define JD9365_720X1280_H_
#include "config.h"
#include "lcd.h"

enum jd9365_panel {
	JD9365_PANEL_V1,	// original uConsole panel
	JD9365_PANEL_V2_V3,	// newer panels, one init sequence for both
};

/*
 * Panel type is detected at LCD_panel_init(). To skip detection, set in
 * config.mk CONFIG_UCONSOLE_PANEL_V1=y or CONFIG_UCONSOLE_PANEL_V2=y
 */
#if defined(CONFIG_UCONSOLE_PANEL_V1) && defined(CONFIG_UCONSOLE_PANEL_V2)
#error "select one: CONFIG_UCONSOLE_PANEL_V1 or CONFIG_UCONSOLE_PANEL_V2"
#elif defined(CONFIG_UCONSOLE_PANEL_V1)
#define JD9365_PANEL_FORCE  JD9365_PANEL_V1
#elif defined(CONFIG_UCONSOLE_PANEL_V2)
#define JD9365_PANEL_FORCE  JD9365_PANEL_V2_V3
#endif

/* Panel type found by LCD_panel_init() */
enum jd9365_panel jd9365_panel_get(void);

#endif
