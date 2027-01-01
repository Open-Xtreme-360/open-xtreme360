/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The resident plugins, inside the launcher. */
	.section .rodata
	.balign 16
	.global xtremepad_image
xtremepad_image:
	.incbin "xtremepad.xex"
	.global xtremepad_image_end
xtremepad_image_end:
	.balign 16
	.global xtremenet_image
xtremenet_image:
	.incbin "xtremenet.xex"
	.global xtremenet_image_end
xtremenet_image_end:
