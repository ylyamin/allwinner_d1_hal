/*
 * File: wallpaper.h
 * Wallpaper under the console, scaled by G2D to the console size at boot.
 * Own picture (landscape, 8:3 like 1280x480):
 *      sudo apt install imagemagick
 *      convert picture.png -resize 320x120! -depth 8 BGRA:src/application/wallpaper/wallpaper.bgra
 */
#ifndef WALLPAPER_H_
#define WALLPAPER_H_

#include <stdint.h>

#define WALLPAPER_W     320
#define WALLPAPER_H     120

extern const uint32_t wallpaper[WALLPAPER_W * WALLPAPER_H];

#endif /* WALLPAPER_H_ */
