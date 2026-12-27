/* Built-in model for "render" (used when there is no /sd/VideoShip.obj) */
	.section .rodata.render_model, "a"
	.balign 8
	.global render_model
render_model:
	.incbin "src/external/render/models/VideoShip.obj"
render_model_end:

	.balign 4
	.global render_model_len
render_model_len:
	.4byte render_model_end - render_model
