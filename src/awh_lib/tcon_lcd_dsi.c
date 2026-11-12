#include "platform.h"
#include <stdio.h>
#include "ccu.h"
#include "gpio.h"
#include "uart.h"
#include "log.h"
#include "irq.h"
#include "de.h"
#include "tcon_lcd.h"

void tcon_find_clock(uint32_t tgt_freq)
{

	uint32_t osc = ccu_clk_hosc_get();
	uint32_t best_n = 12;
	uint32_t best_m = 1;
	uint32_t best_d = 6;
	uint32_t best_err = 0xffffffff;

//	uint32_t d = 1;
	LOG_D("tcon: looking up pll parameters for %dHz\n", tgt_freq);
	// TODO: why 2x ?
	tgt_freq *= 2;

	for (uint32_t n = 12; n < 100; n ++) {
		for (uint32_t m = 1; m < 3; m++) {
	/* 		for (uint32_t d = 6; d < 128; d ++) */{ 
				uint32_t freq = osc * n / m;
				//uint32_t freq = osc * n / m / d;
				
				uint32_t err = ABS(freq - tgt_freq);
				if (err < best_err) {
					best_n = n;
					best_m = m;
					//best_d = d;
					best_err = err;

					if (err == 0) {
						goto end;			
					}
				}
			}
		}
	}
end:
	
	LOG_D("tcon: best: n=%d m=%d err=%d\n", best_n, best_m, best_err);

	ccu_video0_pll_set(27, 2); //dsi
	//ccu_video0_pll_set(best_n, best_m);
	ccu_tcon_set_video0x4_div(1);
	ccu_tcon_lcd_enable();
}

static void tcon_int_handler(void *arg)
{
	(void)arg;
	//LOG_D("tcon int handler\n");

	uint32_t gint0 = TCON_LCD0->LCD_GINT0_REG;

	if (gint0 & BV(15)) { //LCD_VB_INT_FLAG
		TCON_LCD0->LCD_GINT0_REG = BV(15);

		de_int_vblank();
	}

	if (gint0 & BV(13)) {
		TCON_LCD0->LCD_GINT0_REG = BV(13);

	}
}

void tcon_lcd_init(timing_t timing)
{
	LOG_D("tcon: init dsi\n");
	//tcon_lcd_disable();

	// Step 2 Clock configuration 

	uint32_t tcon_div = 4;
	tcon_find_clock(timing.pixclk * tcon_div);

	TCON_LCD0->LCD_DCLK_REG = 4;

// Step 1 Select HV interface type 
	
	TCON_LCD0->LCD_CTL_REG |= BV(24);		// Set the interface type of LCD controlle: 0 - HV(Sync+DE), 1 - 8080 I/F; 
	//TCON_LCD0->LCD_CTL_REG &= ~BV(0);			// Source Select: 0 - DE, Color - 1
	TCON_LCD0->LCD_HV_IF_REG &= ~(0xf << 28); 	// Set the HV mode of LCD controller: 0 = 24bit/1cycle parallel mode
	TCON_LCD0->LCD_CPU_IF_REG |= (1 << 28) | (1 << 16) | (1 << 2) | (1 << 0);
 	*(uint32_t *)( 0x05461000 + 0x0f8) |= (1 << 3); //ecc_fifo enable



	// TODO: where does this 2 come from ?
	LOG_D("tcon_lcd: tcon clk = %dHz pixclk = %dHz\n", ccu_tcon_get_clk() / tcon_div / 2, timing.pixclk); //clk = 648000000Hz pixclk = 55000000Hz
	//ccu_lvds_enable();

	// init iface
	uint32_t val = timing.vt - timing.lcd_h - 8;
	if (val > 31) val = 31;
	if (val < 10) val = 10;
	//TCON_LCD0->LCD_CTL_REG |= ((val & 0x1f) << 4); // 7= grid test mode, 1=colorcheck, 2-grray chaeck
	//TCON_LCD0->LCD_CTL_REG |= (0xa << 4);

//Step 3 Set sequence parameters 

	// init timing
	TCON_LCD0->LCD_BASIC0_REG = ((timing.lcd_w  - 1) << 16) | (timing.lcd_h - 1);
 	TCON_LCD0->LCD_BASIC1_REG = ((timing.ht - 1) << 16) | (timing.hbp - 1);
	TCON_LCD0->LCD_BASIC2_REG = ((timing.vt * 2) << 16) | (timing.vbp - 1);
	TCON_LCD0->LCD_BASIC3_REG = ((timing.hspw)   << 16) | (timing.vspw); 

//Step 4 Open IO output

	// io polarity for h,v,de,clk
	TCON_LCD0->LCD_IO_TRI_REG = 0xffffffff; // default is 0xffffff (very bad :-)
	//TCON_LCD0->LCD_IO_POL_REG = 0;//2 < 28; //(0 << 31) | (1 << 28) | (1 << 25) | (1 << 24); //2 << 28; // 2/3phase offset ?! why ?
    
	unsigned block_space = (timing.ht * 24 / (7 * 4)) - timing.lcd_w + 40;

	TCON_LCD0->LCD_CPU_TRIx_REG[0] = ((block_space - 1) << 16) | (timing.lcd_w - 1);
	TCON_LCD0->LCD_CPU_TRIx_REG[1] = (timing.lcd_h - 1);

    unsigned start_delay = (timing.vt - timing.lcd_h - 10 - 1);
    start_delay = start_delay * timing.ht * 149;
    start_delay = start_delay / (timing.pixclk / 1000) / 8;
	TCON_LCD0->LCD_CPU_TRIx_REG[2] = (start_delay << 16) | (10);

	TCON_LCD0->LCD_SAFE_PERIOD_REG = (3000 << 16) | (3);
	TCON_LCD0->LCD_IO_TRI_REG = 0xe0000000;
	//setup_lvds();


//Step 5-7 Set and open interrupt function

	// enable line interrupt ...
	// install irq handler
	// TCON_LCD0->GINT1_REG = line << 16;
	// TCON_LCD0->GINT0_REG = BV(29);
	//
	TCON_LCD0->LCD_GINT0_REG = BV(31) | BV(13) | BV(1);
	irq_assign(LCD_IRQn, (void *) tcon_int_handler);
	irq_enable(LCD_IRQn); 


	//tcon_dither();
	LOG_D("tcon: init done\n");
}

void tcon_lcd_enable(void)
{
//Step 6-8 Open module enable
	TCON_LCD0->LCD_CTL_REG |= BV(31);
	TCON_LCD0->LCD_GCTL_REG |= BV(31);


	TCON_LCD0->LCD_DCLK_REG |= (0xf << 28); 
	ccu_dsi_enable();
}

void tcon_lcd_disable(void)
{
	TCON_LCD0->LCD_DCLK_REG &= ~(0xf << 28); 
	TCON_LCD0->LCD_CTL_REG = 0;
	TCON_LCD0->LCD_GCTL_REG &= ~BV(31);

	//disable_lvds();
}

void tcon_dump_regs(void)
{

small_printf("\n\rStep 1 Select HV interface type\n\n\r");

small_printf("	TCON_LCD0->LCD_CTL_REG		0x040 	%08x\n\r", *(uint32_t *)( 0x05461000 + 0x040)	);
small_printf("	TCON_LCD0->LCD_HV_IF_REG	0x058	%08x\n\r", *(uint32_t *)( 0x05461000 + 0x058)	);

small_printf("\n\rStep 2 Clock configuration\n\n\r");

small_printf("	CCU->PLL_PERI_CTRL_REG		0x020	%08x\n\r",  *(uint32_t *)( 0x02001000 + 0x020)	);
small_printf("	CCU->PLL_VIDEO0_CTRL_REG	0x040	%08x\n\r",  *(uint32_t *)( 0x02001000 + 0x040)	);
small_printf("	CCU->TCONLCD_CLK_REG		0xB60	%08x\n\r",  *(uint32_t *)( 0x02001000 + 0xB60)	);
small_printf("	TCON_LCD0->LCD_DCLK_REG		0x044	%08x\n\r",  *(uint32_t *)( 0x05461000 + 0x044)	);
small_printf("	CCU->DSI_CLK_REG			0xB24	%08x\n\r",  *(uint32_t *)( 0x02001000 + 0xB24)		);

small_printf("\n\rStep 3 Set sequence parameters\n\n\r");

small_printf("	TCON_LCD0->LCD_BASIC0_REG	0x048	%08x\n\r", *(uint32_t *)( 0x05461000 + 0x048)	);	
small_printf("	TCON_LCD0->LCD_BASIC1_REG	0x04C	%08x\n\r", *(uint32_t *)( 0x05461000 + 0x04C)	);		
small_printf("	TCON_LCD0->LCD_BASIC2_REG	0x050	%08x\n\r", *(uint32_t *)( 0x05461000 + 0x050)	);		
small_printf("	TCON_LCD0->LCD_BASIC3_REG	0x054	%08x\n\r", *(uint32_t *)( 0x05461000 + 0x054)	);	

small_printf("\n\rStep 4 Open IO output\n\n\r");		

small_printf("	TCON_LCD0->LCD_IO_TRI_REG	0x08C	%08x\n\r", *(uint32_t *)( 0x05461000 + 0x08C) 	);			
small_printf("	TCON_LCD0->LCD_IO_POL_REG	0x088	%08x\n\r", *(uint32_t *)( 0x05461000 + 0x088) 	);		

small_printf("\n\rStep 6 LVDS controller configuration\n\n\r");	

small_printf("	DPHY_PLL_REG0				0x104	%08x\n\r", *(uint32_t *)( 0x05451000 + 0x104)		); 		


}