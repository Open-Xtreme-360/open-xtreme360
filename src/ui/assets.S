/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The fonts and languages, inside the program, so that it opens without waiting for a file. */
	.section .rodata
	.macro asset name, file
	.balign 16
	.global asset_\name
asset_\name:
	.incbin "\file"
	.global asset_\name\()_end
asset_\name\()_end:
	.byte 0
	.endm
	asset display_extra_bold, "assets/fonts/RedHatDisplay-ExtraBold.ttf"
	asset display_bold, "assets/fonts/RedHatDisplay-Bold.ttf"
	asset text_regular, "assets/fonts/RedHatText-Regular.ttf"
	asset text_semi_bold, "assets/fonts/RedHatText-SemiBold.ttf"
	asset logos, "assets/fonts/Logos.ttf"
	asset update_key, "keys/update.pub.pem"
	asset certificates, "third_party/mbedtls-xenon/programs/xsdk/cacert.pem"
	asset free_games, "assets/pictures/free-games.png"
	asset lang_en, "lang/en.json"
	asset lang_pt_br, "lang/pt-BR.json"
	asset lang_es, "lang/es.json"
#ifdef __ELF__
#ifndef XSDK_ASSETS
	.section .note.GNU-stack, "", %progbits
#endif
#endif
