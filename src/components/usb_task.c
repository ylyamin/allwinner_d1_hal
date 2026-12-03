#include <platform.h>
#include <config.h>
#include <usb.h>
#include <tusb.h>
#include <tusb_config.h>
#include <log.h>
#include <axp228.h>
#include <cache.h>

/* USB host code runs with D-cache off (see usb_int_handler) */

void usb_task_init(void)
{
	LOG_D("usb_task_init");
#if defined(CONFIG_PLATFORM_DEVTERM) || defined(CONFIG_PLATFORM_UCONSOLE)
	axp_USB_control(TWI0,1);
#endif
	unsigned long dc = dcache_disable();
	usb_hw_init();
	tuh_init(0);
	dcache_restore(dc);
}

void usb_task_exec(void)
{
	/* Nothing queued by the ISR: skip, keep the cache warm */
	if (!tuh_task_event_ready())
		return;

	unsigned long dc = dcache_disable();
	tuh_task();
	dcache_restore(dc);
}
