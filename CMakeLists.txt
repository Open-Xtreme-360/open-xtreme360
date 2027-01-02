# On a PC this builds the core and its tests; with xsdk's toolchain file, as tools/build.sh does, the console's .xex files.
cmake_minimum_required(VERSION 3.25)
# With a new version, docs/releases has its notes, a line each, and news_version_text in lang/ the same in three.
project(xtreme360 VERSION 0.0.7 LANGUAGES C CXX ASM)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 17)
set(warnings -Wall -Wextra -Werror)
# On the console the whole program stays in memory, so it's built small, without what nothing calls. What runs for each
# frame, or over whole files, is built fast.
set(fast)
if(XSDK)
	set(CMAKE_C_FLAGS_RELEASE "-Os -DNDEBUG")
	set(CMAKE_CXX_FLAGS_RELEASE "-Os -DNDEBUG")
	add_compile_options(-ffunction-sections -fdata-sections)
	set(fast -O2)
endif()

add_library(cjson STATIC third_party/cjson/cJSON.c)
target_include_directories(cjson SYSTEM PUBLIC third_party/cjson)

add_library(stb STATIC third_party/stb/stb_image.c)
target_include_directories(stb SYSTEM PUBLIC third_party/stb)
target_compile_options(stb PRIVATE ${fast})
target_compile_definitions(stb PUBLIC STBI_ONLY_PNG STBI_ONLY_JPEG STBI_NO_STDIO STBI_NO_HDR STBI_NO_LINEAR STBI_NO_THREAD_LOCALS)

set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/mbedtls-xenon mbedtls EXCLUDE_FROM_ALL)
target_compile_options(mbedcrypto PRIVATE ${fast})

add_library(core STATIC src/core/aurora_art.cpp src/core/clock.cpp src/core/cover.cpp src/core/cover_address.cpp src/core/drive_health.cpp src/core/event_log.cpp src/core/file.cpp src/core/files.cpp src/core/game_server.cpp src/core/kept_file.cpp src/core/language.cpp src/core/library.cpp src/core/library_worker.cpp
	src/core/navigation.cpp src/core/network_kept.cpp src/core/network_list.cpp src/core/package.cpp src/core/picture.cpp src/core/pin.cpp src/core/playtime.cpp src/core/plugin.cpp src/core/qr_code.cpp src/core/ready_picture.cpp src/core/release_notes.cpp src/core/saved_library.cpp src/core/search.cpp src/core/settings.cpp src/core/shelf.cpp src/core/sounds.cpp src/core/storage_check.cpp
	src/core/text.cpp src/core/theme.cpp src/pad/mapping.cpp src/pad/models.cpp
	src/core/speed_history.cpp src/core/xbe.cpp src/core/xex.cpp src/services/assistants.cpp src/services/downloads.cpp src/services/ftp.cpp src/services/ftp_session.cpp src/services/game_servers.cpp src/services/internet_clock.cpp src/services/updater.cpp
	src/services/plugin_store.cpp src/services/save_backup.cpp)
target_include_directories(core PUBLIC src)
find_package(Threads REQUIRED)
target_link_libraries(core PRIVATE cjson stb mbedcrypto PUBLIC Threads::Threads)
target_compile_options(core PRIVATE ${warnings})
set_source_files_properties(src/core/cover.cpp src/core/picture.cpp src/ui/canvas.cpp PROPERTIES COMPILE_OPTIONS "${fast}")

set(IMGUI third_party/imgui-xenon)
add_library(imgui STATIC ${IMGUI}/imgui.cpp ${IMGUI}/imgui_draw.cpp ${IMGUI}/imgui_tables.cpp ${IMGUI}/imgui_widgets.cpp)
target_include_directories(imgui SYSTEM PUBLIC ${IMGUI})
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS IMGUI_DISABLE_DEMO_WINDOWS
	IMGUI_DISABLE_DEBUG_TOOLS IMGUI_DISABLE_DEFAULT_FONT)
target_compile_options(imgui PRIVATE ${fast})

file(GLOB assets CONFIGURE_DEPENDS assets/fonts/*.ttf lang/*.json keys/*.pem)
set_source_files_properties(src/ui/assets.S PROPERTIES OBJECT_DEPENDS "${assets}"
	COMPILE_OPTIONS "-Wa,-I,${CMAKE_CURRENT_SOURCE_DIR}")
add_library(ui STATIC src/ui/assets.S src/ui/assistant.cpp src/ui/themes.cpp src/ui/canvas.cpp src/ui/controllers.cpp src/ui/credits.cpp src/ui/servers.cpp src/ui/transfers.cpp src/ui/files.cpp src/ui/finder.cpp src/ui/games.cpp
	src/ui/interface.cpp src/ui/keyboard.cpp src/ui/kids.cpp src/ui/layout.cpp src/ui/look.cpp src/ui/news.cpp src/ui/overlays.cpp src/ui/free_games.cpp src/ui/moving.cpp src/ui/plugins.cpp src/ui/setup.cpp)
target_link_libraries(ui PUBLIC core imgui PRIVATE cjson)
target_compile_options(ui PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${warnings}>)

if(XSDK)
	target_sources(imgui PRIVATE ${IMGUI}/backends/imgui_impl_xsdk.cpp)
	target_include_directories(imgui SYSTEM PUBLIC ${IMGUI}/backends)
	set_source_files_properties(src/ui/assets.S PROPERTIES COMPILE_DEFINITIONS XSDK_ASSETS)

	# With mbedtls-xenon's own targets, which carry the configuration it's built with.
	set(MBEDTLS_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/mbedtls-xenon/include" CACHE PATH "")
	set(MBEDTLS_LIBRARY mbedtls CACHE STRING "")
	set(MBEDX509_LIBRARY mbedx509 CACHE STRING "")
	set(MBEDCRYPTO_LIBRARY mbedcrypto CACHE STRING "")
	set(CURL_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
	add_subdirectory(third_party/curl-xenon curl EXCLUDE_FROM_ALL)
	add_subdirectory(third_party/open-avatar-lib avatar EXCLUDE_FROM_ALL)
	target_compile_options(xsdk_avatar PRIVATE $<$<COMPILE_LANGUAGE:C>:-include${CMAKE_CURRENT_SOURCE_DIR}/src/platform/xbox/avatar_shim.h> -DXTREME360_AVATAR_LIBRARY)

	add_executable(xtreme360 src/app/avatar.cpp src/app/events.cpp src/app/frame_times.cpp src/app/launcher.cpp src/app/main.cpp src/app/online.cpp src/app/pads.cpp
		src/app/pictures.cpp src/app/plugins.cpp src/app/readings.cpp src/app/remote.cpp src/app/requests.cpp src/app/sound_player.cpp
		src/platform/xbox/avatar_shim.c src/platform/xbox/console.cpp src/platform/xbox/hard_drive.cpp src/platform/xbox/https.cpp src/platform/xbox/resident.cpp)
	target_link_libraries(xtreme360 PRIVATE ui xsdk_avatar CURL::libcurl mbedtls m)
	target_compile_options(xtreme360 PRIVATE ${warnings})
	target_link_options(xtreme360 PRIVATE -Wl,--gc-sections)
	target_compile_definitions(xtreme360 PRIVATE XTREME360_VERSION="${PROJECT_VERSION} beta" $<$<BOOL:${XTREME360_DEV}>:XTREME360_DEV>)
	if(XTREME360_DEV)
		target_sources(xtreme360 PRIVATE src/platform/xbox/memory_map.cpp)
		target_link_options(xtreme360 PRIVATE -Wl,--wrap=xsdk_gpu_alloc,--wrap=xsdk_gpu_free,--wrap=xsdk_thread_create,--wrap=__retarget_lock_acquire_recursive)
	endif()
	# The deepest any thread has gone is 25 KB (SITE MEMORY, in a test build). There are 8 of them or more.
	xsdk_add_xex(xtreme360 TITLE_ID 0x58333630 NAME "Xtreme360" VERSION ${PROJECT_VERSION}.0 STACK_SIZE 0x20000)

	add_executable(test_game tests/console/game.cpp src/ui/assets.S)
	target_include_directories(test_game PRIVATE src)
	target_link_libraries(test_game PRIVATE imgui)
	target_compile_options(test_game PRIVATE ${warnings})
	xsdk_add_xex(test_game TITLE_ID 0x58334754 NAME "Xtreme360 Teste" VERSION 0.0.1.0)
	set(icon "${CMAKE_CURRENT_SOURCE_DIR}/assets/test/game.png")
	add_custom_command(TARGET test_game POST_BUILD VERBATIM COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/tools/make_god.py"
		"${CMAKE_CURRENT_BINARY_DIR}/test_game.xex" --name "Xtreme360 Teste" --icon "${icon}"
		--out "${CMAKE_CURRENT_BINARY_DIR}/god" --image "${CMAKE_CURRENT_BINARY_DIR}/test_game.iso")

	# Between hud.xex and ximecore.xex, where kernel 17559 keeps no module of its own.
	add_library(xtremepad OBJECT plugin/xtremepad.c plugin/playtime.c)
	target_include_directories(xtremepad PRIVATE src)
	target_compile_options(xtremepad PRIVATE ${warnings})
	xsdk_add_plugin(xtremepad BASE 0x91440000)
	# What plays games from a server, after the controllers plug-in's.
	add_library(xtremenet OBJECT plugin/network.c plugin/network_cache.c plugin/network_reader.c)
	target_include_directories(xtremenet PRIVATE src third_party/xsdk/plugins/exfat)
	target_compile_options(xtremenet PRIVATE ${warnings} -O2)
	xsdk_add_plugin(xtremenet BASE 0x91500000)
	# The launcher carries them, so that an update brings all.
	target_sources(xtreme360 PRIVATE src/platform/xbox/plugin.S)
	set_source_files_properties(src/platform/xbox/plugin.S PROPERTIES
		OBJECT_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/xtremepad.xex;${CMAKE_CURRENT_BINARY_DIR}/xtremenet.xex"
		COMPILE_OPTIONS "-Wa,-I,${CMAKE_CURRENT_BINARY_DIR}")
	add_dependencies(xtreme360 xtremepad_xex xtremenet_xex)
else()
	enable_testing()
	add_executable(test_core tests/test_core.cpp)
	target_compile_definitions(test_core PRIVATE TESTS_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}/tests")
	target_link_libraries(test_core PRIVATE core cjson mbedcrypto)
	target_compile_options(test_core PRIVATE ${warnings} -fsanitize=address,undefined)
	target_compile_options(core PRIVATE -fsanitize=address,undefined)
	target_link_options(test_core PRIVATE -fsanitize=address,undefined)
	add_test(NAME core COMMAND test_core "${CMAKE_CURRENT_SOURCE_DIR}/lang" "${CMAKE_CURRENT_SOURCE_DIR}/assets/test/game.png"
		"${CMAKE_CURRENT_SOURCE_DIR}/tests/kept")
	target_compile_options(ui PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fsanitize=address,undefined>)
	add_executable(ui_preview tests/ui_preview.cpp tests/demo_art.cpp tests/screen_cost.cpp)
	target_compile_definitions(ui_preview PRIVATE TESTS_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}/tests")
	target_link_libraries(ui_preview PRIVATE ui)
	target_compile_options(ui_preview PRIVATE ${warnings} -O2 -fsanitize=address,undefined)
	target_link_options(ui_preview PRIVATE -fsanitize=address,undefined)
	add_test(NAME ui COMMAND ui_preview --costs "${CMAKE_CURRENT_SOURCE_DIR}/tests/screen_costs.txt")
	add_executable(ftp_host tests/ftp_host.cpp)
	target_link_libraries(ftp_host PRIVATE core)
	target_compile_options(ftp_host PRIVATE ${warnings} -fsanitize=address,undefined)
	target_link_options(ftp_host PRIVATE -fsanitize=address,undefined)
	find_package(Python3 REQUIRED COMPONENTS Interpreter)
	add_test(NAME make_god COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_make_god.py")
	add_executable(test_network tests/test_network.cpp plugin/network_cache.c plugin/network_reader.c)
	target_link_libraries(test_network PRIVATE core)
	target_compile_options(test_network PRIVATE ${warnings} -fsanitize=address,undefined)
	target_link_options(test_network PRIVATE -fsanitize=address,undefined)
	add_test(NAME network COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_network.py" $<TARGET_FILE:test_network>)
	add_test(NAME ftp COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_ftp.py" $<TARGET_FILE:ftp_host>)
endif()
