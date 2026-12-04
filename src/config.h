/*
 * File: config.c
 * Author: ylyamin
 */
#ifndef CONFIG_H_
#define CONFIG_H_

/* Configuration is done in src/config.mk, generated as build/autoconf.h.
 * Defaults below are used for options not defined there
 * (e.g. for IDE code navigation before the first build). */
#if __has_include(<autoconf.h>)
#include <autoconf.h>
#endif

/* SoC (select one): D1H | D1S */
#if !defined(CONFIG_SOC_D1H) && !defined(CONFIG_SOC_D1S)
#define CONFIG_SOC_D1H          1
//#define CONFIG_SOC_D1S        1
#endif

/* Platform (select one): DEVTERM | SIPEED */
#if !defined(CONFIG_PLATFORM_DEVTERM) && !defined(CONFIG_PLATFORM_UCONSOLE) && !defined(CONFIG_PLATFORM_SIPEED)
#define CONFIG_PLATFORM_DEVTERM 1
//#define CONFIG_PLATFORM_UCONSOLE 1
//#define CONFIG_PLATFORM_SIPEED 1
#endif

/* LCD (select one): LVDS | MIPI | RGB */
#if !defined(CONFIG_LCD_LVDS) && !defined(CONFIG_LCD_MIPI) && !defined(CONFIG_LCD_RGB)
//#define CONFIG_LCD_LVDS       1
#define CONFIG_LCD_MIPI         1
//#define CONFIG_LCD_RGB        1
#endif

/* Features */
#ifndef CONFIG_USE_DCACHE
//#define CONFIG_USE_DCACHE     1
#endif

#ifndef CONFIG_USE_PMP
//#define CONFIG_USE_PMP        1
#endif

#ifndef CONFIG_USE_MMU
//#define CONFIG_USE_MMU        1
#endif

#ifndef CONFIG_USE_TWI
//#define CONFIG_USE_TWI          1
#endif

#ifndef CONFIG_USE_SMHC
//#define CONFIG_USE_SMHC          1
#endif

#ifndef CONFIG_USE_DOOM
//#define CONFIG_USE_DOOM          1
#endif


/* Not in config.mk */
#define CONFIG_LOG_LEVEL        LOG_DBG

#if defined(CONFIG_SOC_D1H)

#define CONFIG_UART_NUM         UART0
#define CONFIG_UART_BAUDRATE    115200
#define CONFIG_UART_PIN_GROUP   GPIOB
#define CONFIG_UART_PIN_TX      8
#define CONFIG_UART_PIN_RX      9

#elif defined(CONFIG_SOC_D1S)

#define CONFIG_UART_NUM         UART0
#define CONFIG_UART_BAUDRATE    500000
#define CONFIG_UART_PIN_GROUP   GPIOE
#define CONFIG_UART_PIN_TX      2
#define CONFIG_UART_PIN_RX      3

#endif

#endif  //CONFIG_H_
