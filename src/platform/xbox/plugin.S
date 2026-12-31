/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The resident plugin, inside the launcher. */
	.section .rodata
	.balign 16
	.global xtremepad_image
xtremepad_image:
	.incbin "xtremepad.xex"
	.global xtremepad_image_end
xtremepad_image_end:
