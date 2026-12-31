# On a PC this builds the core and its tests; with xsdk's toolchain file, as tools/build.sh does, the console's .xex files.
cmake_minimum_required(VERSION 3.25)
project(xtreme360 C CXX ASM)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 17)
set(warnings -Wall -Wextra -Werror)

add_library(cjson STATIC third_party/cjson/cJSON.c)
target_include_directories(cjson SYSTEM PUBLIC third_party/cjson)

add_library(core STATIC src/core/language.cpp src/core/library.cpp
	src/core/library_worker.cpp src/core/navigation.cpp src/core/package.cpp src/core/saved_library.cpp src/core/theme.cpp src/core/xex.cpp src/services/ftp.cpp)
target_include_directories(core PUBLIC src)
find_package(Threads REQUIRED)
target_link_libraries(core PRIVATE cjson PUBLIC Threads::Threads)
target_compile_options(core PRIVATE ${warnings})

if(XSDK)
	set(IMGUI third_party/imgui-xenon)
	add_library(imgui STATIC ${IMGUI}/imgui.cpp ${IMGUI}/imgui_draw.cpp ${IMGUI}/imgui_tables.cpp
		${IMGUI}/imgui_widgets.cpp ${IMGUI}/backends/imgui_impl_xsdk.cpp)
	target_include_directories(imgui SYSTEM PUBLIC ${IMGUI} ${IMGUI}/backends)
	target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS IMGUI_DISABLE_DEMO_WINDOWS)

	add_subdirectory(third_party/open-avatar-lib avatar EXCLUDE_FROM_ALL)
	target_compile_options(xsdk_avatar PRIVATE $<$<COMPILE_LANGUAGE:C>:-include${CMAKE_CURRENT_SOURCE_DIR}/src/platform/xbox/avatar_signin.h>)

	add_executable(probe src/probe/main.cpp src/probe/console.cpp src/platform/xbox/avatar_signin.c)
	target_link_libraries(probe PRIVATE core imgui xsdk_avatar m)
	target_compile_options(probe PRIVATE ${warnings})
	xsdk_add_xex(probe TITLE_ID 0x58333650 NAME "Xtreme360 Probe" VERSION 0.0.1.0)

	add_executable(test_game src/probe/game.cpp)
	target_link_libraries(test_game PRIVATE imgui)
	target_compile_options(test_game PRIVATE ${warnings})
	xsdk_add_xex(test_game TITLE_ID 0x58334754 NAME "Xtreme360 Teste" VERSION 0.0.1.0)
	set(icon "${CMAKE_CURRENT_SOURCE_DIR}/assets/test/game.png")
	add_custom_command(TARGET test_game POST_BUILD VERBATIM COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/tools/make_god.py"
		"${CMAKE_CURRENT_BINARY_DIR}/test_game.xex" --name "Xtreme360 Teste" --icon "${icon}"
		--out "${CMAKE_CURRENT_BINARY_DIR}/god" --image "${CMAKE_CURRENT_BINARY_DIR}/test_game.iso")

	# Between hud.xex and ximecore.xex, where kernel 17559 keeps no module of its own.
	add_library(xtremepad OBJECT plugin/xtremepad.c)
	target_compile_options(xtremepad PRIVATE ${warnings})
	xsdk_add_plugin(xtremepad BASE 0x91440000)
else()
	enable_testing()
	add_executable(test_core tests/test_core.cpp)
	target_link_libraries(test_core PRIVATE core)
	target_compile_options(test_core PRIVATE ${warnings} -fsanitize=address,undefined)
	target_compile_options(core PRIVATE -fsanitize=address,undefined)
	target_link_options(test_core PRIVATE -fsanitize=address,undefined)
	add_test(NAME core COMMAND test_core "${CMAKE_CURRENT_SOURCE_DIR}/lang")
	add_executable(ftp_host tests/ftp_host.cpp)
	target_link_libraries(ftp_host PRIVATE core)
	target_compile_options(ftp_host PRIVATE ${warnings} -fsanitize=address,undefined)
	target_link_options(ftp_host PRIVATE -fsanitize=address,undefined)
	find_package(Python3 REQUIRED COMPONENTS Interpreter)
	add_test(NAME make_god COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_make_god.py")
	add_test(NAME ftp COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_ftp.py" $<TARGET_FILE:ftp_host>)
endif()
