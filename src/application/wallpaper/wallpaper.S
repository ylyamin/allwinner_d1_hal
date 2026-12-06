/* wallpaper.bgra: WALLPAPER_W x WALLPAPER_H raw ARGB8888 (bytes B,G,R,A), see wallpaper.h */
	.section .rodata.wallpaper, "a"
	.balign 64
	.global wallpaper
wallpaper:
	.incbin "src/application/wallpaper/wallpaper.bgra"
