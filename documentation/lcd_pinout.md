# Display pinout

## DevTerm LVDS connector to TXW686017B0

| Pin | DevTerm | D1 | LVDS |  | TXW686017B0 | Pin |
|---|---|---|---|---|---|---|
| 1 | GND |  |  |  | VCOM/NC | 1 |
| 2 | D0P | PD0 | LVDS-0 | 38 | VDD 3.3V | 2 |
| 3 | D0N | PD1 | LVDS-0 | 39 | VDD 3.3V | 3 |
| 4 | GND |  |  |  | NC | 4 |
| 5 | D1P | PD2 | LVDS-1 | 24 | RESET 3.3 | 5 |
| 6 | D1N | PD3 | LVDS-1 |  | STBYB/NC | 6 |
| 7 | GND |  |  | 1 | GND | 7 |
| 8 | CLKP | PD4 | LVDS-2 | 3 | RXIN0- | 8 |
| 9 | CLKN | PD5 | LVDS-2 | 2 | RXIN0+ | 9 |
| 10 | GND |  |  | 4 | GND | 10 |
| 11 | D2P | PD6 | LVDS-C | 6 | RXIN1- | 11 |
| 12 | D2N | PD7 | LVDS-C | 5 | RXIN1+ | 12 |
| 13 | GND |  |  | 7 | GND | 13 |
| 14 | D3P | PD8 | LVDS-3 | 9 | RXIN2- | 14 |
| 15 | D3N | PD9 | LVDS-3 | 8 | RXIN2+ | 15 |
| 16 | GND |  |  | 10 | GND | 16 |
| 17 | GND |  |  | 12 | RXCLKIN- | 17 |
| 18 | IOVCC 1V8 |  |  | 11 | RXCLKIN+ | 18 |
| 19 | IOVCC 1V8 |  |  | 13 | GND | 19 |
| 20 | NC |  |  | 15 | RXIN3- | 20 |
| 21 | NC |  |  | 14 | RXIN3+ | 21 |
| 22 | NC |  |  | 16 | GND | 22 |
| 23 | NC |  |  | FAN_EN | CS | 23 |
| 24 | RESET |  |  | 17p | SCL | 24 |
| 25 | GND |  |  |  | GND | 25 |
| 26 | NC |  |  | 18p | SDA | 26 |
| 27 | GND |  |  | 11c | SDO | 27 |
| 28 | LED K |  |  |  | SELB(NC) | 28 |
| 29 | LED K |  |  |  | AVDD(NC) | 29 |
| 30 | GND |  |  |  | GND | 30 |
| 31 | NC |  |  | 28 | LED- | 31 |
| 32 | GND |  |  | 29 | LED- | 32 |
| 33 | GND |  |  |  | L/R(NC) | 33 |
| 34 | NC |  |  |  | U/D(NC) | 34 |
| 35 | LED A |  |  |  | VGL(NC) | 35 |
| 36 | LED A |  |  |  | TE | 36 |
| 37 | GND |  |  |  | NC | 37 |
| 38 | 3V3 |  |  |  | VGH(NC) | 38 |
| 39 | 3V3 |  |  | 35 | LED+ | 39 |
| 40 | NC |  |  | 36 | LED+ | 40 |

## EXT RGB to TXW686017B0

| Backlight | Data | D1 | EXT RGB pin | Pin | TXW686017B0 |
|---|---|---|---|---|---|
|  |  |  |  | 1 | VCOM/NC |
|  |  | 3.3V | 4 | 2 | VDD 3.3V |
|  |  |  |  | 3 | VDD 3.3V |
|  |  |  |  | 4 | NC |
|  |  | PG13 | 37 | 5 | RESET 3.3 |
|  |  |  |  | 6 | STBYB/NC |
|  |  | GND | 3 | 7 | GND |
|  | D3 | PD1 | 24 | 8 | RXIN0- |
|  | D2 | PD0 | 23 | 9 | RXIN0+ |
|  |  | GND | 6 | 10 | GND |
|  | D5 | PD3 | 26 | 11 | RXIN1- |
|  | D4 | PD2 | 25 | 12 | RXIN1+ |
|  |  | GND | 13 | 13 | GND |
|  | D7 | PD5 | 28 | 14 | RXIN2- |
|  | D6 | PD4 | 27 | 15 | RXIN2+ |
|  |  | GND | 14 | 16 | GND |
|  | D11 | PD7 | 16 | 17 | RXCLKIN- |
|  | D10 | PD6 | 15 | 18 | RXCLKIN+ |
|  |  | GND | 21 | 19 | GND |
|  | D13 | PD9 | 18 | 20 | RXIN3- |
|  | D12 | PD8 | 17 | 21 | RXIN3+ |
|  |  | GND | 22 | 22 | GND |
|  |  |  |  | 23 | CS |
|  |  |  |  | 24 | SCL |
|  |  |  |  | 25 | GND |
|  |  |  |  | 26 | SDA |
|  |  |  |  | 27 | SDO |
|  |  |  |  | 28 | SELB(NC) |
|  |  |  |  | 29 | AVDD(NC) |
|  |  | GND | 36 | 30 | GND |
| LEDK |  | LEDK | 1 | 31 | LED- |
|  |  |  |  | 32 | LED- |
|  |  |  |  | 33 | L/R(NC) |
|  |  |  |  | 34 | U/D(NC) |
|  |  |  |  | 35 | VGL(NC) |
|  |  |  |  | 36 | TE |
|  |  |  |  | 37 | NC |
|  |  |  |  | 38 | VGH(NC) |
| LEDA |  | LEDA | 2 | 39 | LED+ |
|  |  |  |  | 40 | LED+ |

## TXW686017B0 control pins

| D1 | EXT pin | Signal |
|---|---|---|
| PG13 | 37 | RESET |
| PE12 | 38 | SDI |
| PE15 | 39 | SCL |
| PE16 | 40 | CS |

## DevTerm LVDS connector to TXW686013B0

| Pin | DevTerm | D1 | LVDS |  | D1 | TXW686013B0 | Pin |
|---|---|---|---|---|---|---|---|
| 1 | GND |  |  | 28 |  | LEDK | 1 |
| 2 | D0P | PD0 | LVDS-0 | 35 |  | LEDA | 2 |
| 3 | D0N | PD1 | LVDS-0 | 37 |  | GND | 3 |
| 4 | GND |  |  | 38 |  | 3.3V | 4 |
| 5 | D1P | PD2 | LVDS-1 |  |  | NC | 5 |
| 6 | D1N | PD3 | LVDS-1 |  |  | NC | 6 |
| 7 | GND |  |  |  | PD12 | NC | 7 |
| 8 | CLKP | PD4 | LVDS-2 |  | PD13 | R3 | 8 |
| 9 | CLKN | PD5 | LVDS-2 |  | PD14 | R4 | 9 |
| 10 | GND |  |  |  | PD15 | R5 | 10 |
| 11 | D2P | PD6 | LVDS-C |  | PD16 | R6 | 11 |
| 12 | D2N | PD7 | LVDS-C |  | PD17 | R7 | 12 |
| 13 | GND |  |  |  | GND | NC | 13 |
| 14 | D3P | PD8 | LVDS-3 |  | GND | NC | 14 |
| 15 | D3N | PD9 | LVDS-3 | 11 | PD6 | G2 | 15 |
| 16 | GND |  |  | 12 | PD7 | G3 | 16 |
| 17 | GND |  |  | 14 | PD8 | G4 | 17 |
| 18 | IOVCC 1V8 |  |  | 15 | PD9 | G5 | 18 |
| 19 | IOVCC 1V8 |  |  |  | PD10 | G6 | 19 |
| 20 | NC |  |  |  | PD11 | G7 | 20 |
| 21 | NC |  |  |  | GND | NC | 21 |
| 22 | NC |  |  |  | GND | NC | 22 |
| 23 | NC |  |  | 2 | PD0 | NC | 23 |
| 24 | RESET |  |  | 3 | PD1 | B3 | 24 |
| 25 | GND |  |  | 5 | PD2 | B4 | 25 |
| 26 | NC |  |  | 6 | PD3 | B5 | 26 |
| 27 | GND |  |  | 8 | PD4 | B6 | 27 |
| 28 | LED K |  |  | 9 | PD5 | B7 | 28 |
| 29 | LED K |  |  | 33 |  | GND | 29 |
| 30 | GND |  |  |  | PD18 | PCLK | 30 |
| 31 | NC |  |  |  |  | NC | 31 |
| 32 | GND |  |  |  | PD20 | HS | 32 |
| 33 | GND |  |  |  | PD21 | VS | 33 |
| 34 | NC |  |  |  | PD19 | DEN | 34 |
| 35 | LED A |  |  |  |  | NC | 35 |
| 36 | LED A |  |  | 32 |  | GND | 36 |
| 37 | GND |  |  |  | PG13 | SCL | 37 |
| 38 | 3V3 |  |  |  | PE12 | CS | 38 |
| 39 | 3V3 |  |  | 24 | PE15 | RESET | 39 |
| 40 | NC |  |  |  | PE16 | SDA | 40 |

## R-01 core to DevTerm Ext

| R-01 core | D1 | GPIO | DevTerm Ext |  |
|---|---|---|---|---|
| SPI1-CS | PD10 | GPIO41 | FAN_EN |  |
| SPI1-CLK | PD11 | GPIO39 | SCK | 17p |
| SPI1-MOSI | PD12 | GPIO38 | MOSI | 18p |
| SPI1-MISO | PD13 | GPIO42 | CAM_EN | 11c |
| SPI1-HOLD | PD14 | GPIO44 | I2C_SDA |  |
| SPI1-WP | PD15 | GPIO45 | I2C_SCL |  |
|  |  | GPIO32 | UART_TX |  |
|  |  | GPIO33 | UART_RX |  |
|  |  |  | GND |  |

## Sipeed IO header

| Sipeed IO | Sipeed IO |
|---|---|
| 3.3V | 5V |
| PB1 | 5V |
| PB0 | GND |
| PG14 | PB8 |
| PD14 | PB9 |
| PG13 | PG15 |
| PD17 | GND |
| PD15 | PD16 |
| PD13 | PD22 |
| PD12 | GND |
| PD10 | PD11 |
| PD19 | PD21 |
| PD18 | PD20 |
| PD8 | PD9 |
| PD6 | PD7 |
| PD4 | PD5 |
| PD2 | PD3 |
| PD0 | PD1 |
| PE15 | PE12 |
| GND | PE16 |

## EXT RGB to TXW686013B0

| EXT RGB | Pin | TXW686013B0 | Pin |
|---|---|---|---|
| LEDK | 1 | LEDK | 1 |
| LEDA | 2 | LEDA | 2 |
| GND | 3 | GND | 3 |
| 3.3V | 4 | 3.3V | 4 |
| GND | 5 | NC | 5 |
| GND | 6 | NC | 6 |
| PD12 | 7 | NC | 7 |
| PD13 | 8 | R3 | 8 |
| PD14 | 9 | R4 | 9 |
| PD15 | 10 | R5 | 10 |
| PD16 | 11 | R6 | 11 |
| PD17 | 12 | R7 | 12 |
| GND | 13 | NC | 13 |
| GND | 14 | NC | 14 |
| PD6 | 15 | G2 | 15 |
| PD7 | 16 | G3 | 16 |
| PD8 | 17 | G4 | 17 |
| PD9 | 18 | G5 | 18 |
| PD10 | 19 | G6 | 19 |
| PD11 | 20 | G7 | 20 |
| GND | 21 | NC | 21 |
| GND | 22 | NC | 22 |
| PD0 | 23 | NC | 23 |
| PD1 | 24 | B3 | 24 |
| PD2 | 25 | B4 | 25 |
| PD3 | 26 | B5 | 26 |
| PD4 | 27 | B6 | 27 |
| PD5 | 28 | B7 | 28 |
| GND | 29 | GND | 29 |
| PD18 | 30 | PCLK | 30 |
| NC | 31 | NC | 31 |
| PD20 | 32 | HS | 32 |
| PD21 | 33 | VS | 33 |
| PD19 | 34 | DEN | 34 |
| NC | 35 | NC | 35 |
| GND | 36 | GND | 36 |
| PG13 | 37 | SCL | 37 |
| PE12 | 38 | CS | 38 |
| PE15 | 39 | RESET | 39 |
| PE16 | 40 | SDA | 40 |
