// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * File: thermal.c
 * Author: ylyamin
 * Thermal sensor (THS), one sensor, polling, factory calibration from efuse
 */
#include "platform.h"
#include "ccu.h"
#include "log.h"
#include "thermal.h"

/* THS_CTRL: sample every 20 us at 24 MHz, acquire 2 us */
#define CTRL_T_ACQ(x)       ((x) & 0xffff)
#define CTRL_FS_DIV(x)      (((x) & 0xffff) << 16)

/* THS_PER: period = (x + 1) * 4096 * 4 / 24 MHz = 0.25 s */
#define PER_PERIOD(x)       (((x) & 0xfffff) << 12)

/* THS_FILTER: average of 4 samples */
#define FILTER_EN           BV(2)
#define FILTER_TYPE_4       1

#define DATA_MASK           0xfff

/* Temperature, milli C = OFFSET - raw * SCALE / 10 */
#define TEMP_OFFSET         188147
#define TEMP_SCALE          672
#define CALIB_DEFAULT       0x800

static int raw_to_mc(int raw)
{
	return TEMP_OFFSET - raw * TEMP_SCALE / 10;
}

/*
 * Efuse: factory temperature (0.1 C) and sensor value measured at it.
 * CDATA = default - (calculated - factory temperature) in register units.
 */
static void thermal_calibrate(void)
{
	uint32_t efuse = SID->SID_THS_CALIB;
	int ft_temp = (efuse & DATA_MASK) * 100;
	int sensor = (efuse >> 16) & DATA_MASK;

	if (!(efuse & DATA_MASK))
		return;

	int cdata = CALIB_DEFAULT - (raw_to_mc(sensor) - ft_temp) * 10 / TEMP_SCALE;
	if (cdata & ~DATA_MASK)
		return;
	THS->THS_CDATA = (THS->THS_CDATA & ~DATA_MASK) | cdata;
}

void thermal_init(void)
{
	ccu_ths_enable();

	THS->THS_CTRL = CTRL_FS_DIV(479) | CTRL_T_ACQ(47);
	THS->THS_FILTER = FILTER_EN | FILTER_TYPE_4;
	THS->THS_PER = PER_PERIOD(365);
	thermal_calibrate();
	THS->THS_EN = BV(0);
}

int thermal_get_temp(int *temp_c)
{
	int raw = THS->THS_DATA & DATA_MASK;

	if (!raw)
		return -1;
	*temp_c = raw_to_mc(raw) / 1000;
	return 0;
}

/* Console command "thermal" */
void thermal_test(void)
{
	int t;

	LOG_I("thermal: efuse 0x%08x, cdata 0x%03x, raw 0x%03x",
	      SID->SID_THS_CALIB, THS->THS_CDATA & DATA_MASK, THS->THS_DATA & DATA_MASK);
	if (thermal_get_temp(&t))
		LOG_E("thermal: no data");
	else
		LOG_I("thermal: %d C", t);
}
