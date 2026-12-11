/*
 * File: usb.c
 * USB1 host hardware: EHCI1 and its companion OHCI1, switched by TinyUSB
 * (portable/ehci/ehci_companion.c). Here: clocks, PHY, interrupts, cache hooks.
 */
#include "platform.h"
#include "usb.h"
#include "tusb.h"
#include "tusb_config.h"
#include "portable/ehci/ehci_api.h"
#include "log.h"
#include "irq.h"
#include "cache.h"

#define EHCI1_BASE (0x04200000)

void usb_hw_init(void)
{
	volatile uint32_t *usb_ctrl = (uint32_t * ) (EHCI1_BASE + 0x800);
	volatile uint32_t *phy_ctrl = (uint32_t * ) (EHCI1_BASE + 0x810);

	CCU->USB1_CLK_REG &= ~(BV(24) | BV(25));
	CCU->USB1_CLK_REG |= BV(24); // usb clock 12M divided from 24MHz
	CCU->USB1_CLK_REG |= BV(30) | BV(31); // rst USB1 phy, gating

	CCU->USB_BGR_REG &= ~BV(17);	// rst OHCI1
	CCU->USB_BGR_REG &= ~BV(21);	// rst EHCI1

	CCU->USB_BGR_REG |= BV(21); // rst EHCI1
	CCU->USB_BGR_REG |= BV(5); // gating EHCI1

	CCU->USB_BGR_REG |= BV(17); // rst OHCI1
	CCU->USB_BGR_REG |= BV(1); // gating OHCI1

	*phy_ctrl &= ~BV(3);
	*usb_ctrl |= BV(11) | BV(10) | BV(9) | BV(8) | BV(0);

	/* both controllers, TinyUSB handles the one owning the port */
	irq_assign(USB1_EHCI_IRQn, (void *) usb_int_handler);
	irq_assign(USB1_OHCI_IRQn, (void *) usb_int_handler);
}

/* tinyusb D-cache hooks */
bool hcd_dcache_clean(void const *addr, uint32_t size)
{
	dcache_clean((void *)addr, size);
	return true;
}

bool hcd_dcache_invalidate(void const *addr, uint32_t size)
{
	dcache_invalidate((void *)addr, size);
	return true;
}

bool hcd_dcache_clean_invalidate(void const *addr, uint32_t size)
{
	dcache_flush((void *)addr, size);
	return true;
}

void usb_int_handler(void)
{
	tuh_int_handler(0,0);
}

bool hcd_init(uint8_t rhport)
{
	return ehci_companion_init(rhport, (uint32_t) EHCI1_BASE, (uint32_t) EHCI1_BASE+0x10);
}

void hcd_int_enable(uint8_t rhport)
{
	(void)rhport;
	irq_enable(USB1_EHCI_IRQn);
	irq_enable(USB1_OHCI_IRQn);
}

void hcd_int_disable(uint8_t rhport)
{
	(void)rhport;
	irq_disable(USB1_EHCI_IRQn);
	irq_disable(USB1_OHCI_IRQn);
}
