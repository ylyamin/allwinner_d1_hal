/*
 * File: wallpaper.h
 * Wallpaper under the console: centre crop to console size at boot by G2D
 * (scaled up if smaller). Own picture, landscape 1280x720, darkened 70%
 * so console text stays readable:
 *      sudo apt install imagemagick
 *      convert picture.png -resize 1280x720! -fill black -colorize 70% \
 *              -depth 8 BGRA:src/application/wallpaper/wallpaper.bgra
 */
#ifndef WALLPAPER_H_
#define WALLPAPER_H_

#include <stdint.h>
#include "config.h"

#define WALLPAPER_W     1280
#define WALLPAPER_H     720

extern const uint32_t wallpaper[WALLPAPER_W * WALLPAPER_H];

/* Picture at console size as display background (needs g2d_init()) */
#ifdef CONFIG_USE_WALLPAPER
void wallpaper_init(void);
#else
static inline void wallpaper_init(void) {}
#endif

#endif /* WALLPAPER_H_ */
