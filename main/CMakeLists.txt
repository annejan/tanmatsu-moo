# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-2.0-only
idf_component_register(
	SRCS
		"main.c"
	PRIV_REQUIRES
		esp_app_format
		fatfs
		nvs_flash
		badge-bsp
		pax-gfx
		oom
		tpk_sdlog
		tpk_crashlog
	INCLUDE_DIRS
		"."
)
if(MOO_RELEASE)
	target_compile_definitions(${COMPONENT_LIB} PRIVATE MOO_RELEASE=1)
endif()
