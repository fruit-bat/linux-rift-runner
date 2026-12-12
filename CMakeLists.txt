cmake_minimum_required(VERSION 3.20)
project(rift_runner VERSION 1.0.0 LANGUAGES C)
set(RR_VERSION ${PROJECT_VERSION} CACHE STRING "The version, of the program and the .deb (a release build sets it from its tag)")

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL3 REQUIRED IMPORTED_TARGET sdl3)
pkg_check_modules(FLUIDSYNTH REQUIRED IMPORTED_TARGET fluidsynth)
pkg_check_modules(SDL3_IMAGE REQUIRED IMPORTED_TARGET sdl3-image)
pkg_check_modules(FREETYPE REQUIRED IMPORTED_TARGET freetype2)
find_package(Threads REQUIRED)

# The game, the code it shares with the other games and the draw list, all
# but the synth drivers' list, which differs between the game and the test
# runner
file(GLOB GAME_SOURCES CONFIGURE_DEPENDS src/game/*.c)
file(GLOB COMMON_SOURCES CONFIGURE_DEPENDS src/common/*.c)
list(REMOVE_ITEM COMMON_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/common/game_synth.c)

add_library(rr_core STATIC
	${GAME_SOURCES}
	${COMMON_SOURCES}
	src/gfx/gfx.c
	src/gfx/font_inv.c
)
target_include_directories(rr_core PUBLIC
	src/platform src/gfx src/common src/game tools
)
target_compile_options(rr_core PUBLIC -Wall -Wno-unused-function)
target_link_libraries(rr_core PUBLIC Threads::Threads m)

# The shaders, compiled to SPIR-V and kept in the program as C arrays
find_program(GLSLC glslc REQUIRED)
set(SHADER_HEADERS)
foreach(shader sprite.vert sprite.frag screen.vert present.frag down.frag blur.frag composite.frag backdrop.frag land.frag)
	string(REPLACE "." "_" name ${shader})
	set(spv ${CMAKE_CURRENT_BINARY_DIR}/shaders/${shader}.spv)
	set(hdr ${CMAKE_CURRENT_BINARY_DIR}/shaders/${name}.h)
	add_custom_command(
		OUTPUT ${hdr}
		COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/shaders
		COMMAND ${GLSLC} -O -o ${spv} ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}
		COMMAND ${CMAKE_COMMAND} -DIN=${spv} -DOUT=${hdr} -DNAME=${name} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
		DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
		COMMENT "Compiling shader ${shader}"
	)
	list(APPEND SHADER_HEADERS ${hdr})
endforeach()
add_custom_target(shaders DEPENDS ${SHADER_HEADERS})

# The vector art, put in the program as text, looked up by name
file(GLOB ART_SVGS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/assets/art/*.svg)
add_custom_command(
	OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/shaders/art.h
	COMMAND ${CMAKE_COMMAND} -DOUT=${CMAKE_CURRENT_BINARY_DIR}/shaders/art.h -DDIR=${CMAKE_CURRENT_SOURCE_DIR}/assets/art -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_art.cmake
	DEPENDS ${ART_SVGS} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_art.cmake
	COMMENT "Putting the vector art in"
)
add_custom_target(art DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/shaders/art.h)

# The font for the bigger text, put in the program
add_custom_command(
	OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/shaders/font_ttf.h
	COMMAND ${CMAKE_COMMAND} -DIN=${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/DejaVuSans-Bold.ttf -DOUT=${CMAKE_CURRENT_BINARY_DIR}/shaders/font_ttf.h -DNAME=font_ttf -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
	DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/DejaVuSans-Bold.ttf ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
	COMMENT "Putting the font in"
)
add_custom_target(font DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/shaders/font_ttf.h)

# The game, in a window
add_executable(rift-runner
	src/platform/main.c src/platform/render_gpu.c src/platform/synth_fluid.c src/platform/controls.c
	src/common/game_synth.c tools/scenario.c
)
add_dependencies(rift-runner shaders art font)
target_include_directories(rift-runner PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/shaders)
target_compile_definitions(rift-runner PRIVATE GAME_FLUID=1 RR_VERSION_TEXT="${RR_VERSION}")
target_link_libraries(rift-runner PRIVATE rr_core PkgConfig::SDL3 PkgConfig::SDL3_IMAGE PkgConfig::FLUIDSYNTH PkgConfig::FREETYPE)

# The game driven by a scenario, with no window, GPU or sound
add_executable(rift-runner-test tools/headless.c tools/scenario.c src/common/game_synth.c)
target_link_libraries(rift-runner-test PRIVATE rr_core)

# A sheet of every picture as it is now, for drawing the vector art to match
add_executable(rift-runner-art tools/art_sheet.c src/common/game_synth.c)
add_dependencies(rift-runner-art art)
target_include_directories(rift-runner-art PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/shaders)
target_link_libraries(rift-runner-art PRIVATE rr_core PkgConfig::SDL3 PkgConfig::SDL3_IMAGE)

# Installing, and the .deb made from that: cmake --build build --target package
include(GNUInstallDirs)
# The man page, with the version put in, compressed as Debian has them
configure_file(man/rift-runner.6.in ${CMAKE_CURRENT_BINARY_DIR}/man/rift-runner.6 @ONLY)
file(ARCHIVE_CREATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/man/rift-runner.6.gz
	PATHS ${CMAKE_CURRENT_BINARY_DIR}/man/rift-runner.6 FORMAT raw COMPRESSION GZip COMPRESSION_LEVEL 9)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/man/rift-runner.6.gz DESTINATION ${CMAKE_INSTALL_MANDIR}/man6)
install(TARGETS rift-runner RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES assets/icon/rift-runner.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES assets/icon/rift-runner.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE README.md assets/fonts/LICENSE-DejaVu.txt DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/rift-runner)

set(RR_MAINTAINER "fruit-bat" CACHE STRING "The .deb's maintainer, as Name <email>")
set(CPACK_GENERATOR DEB)
set(CPACK_PACKAGE_NAME rift-runner)
set(CPACK_PACKAGE_VERSION ${RR_VERSION})
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Side-scrolling shooter: fly the rift, sink the warship")
set(CPACK_PACKAGE_DESCRIPTION "Rift Runner, a side-scrolling arcade shooter with SDL3 on Vulkan, FluidSynth music and gamepad support.")
set(CPACK_PACKAGING_INSTALL_PREFIX /usr)
set(CPACK_STRIP_FILES ON)
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_MAINTAINER ${RR_MAINTAINER})
set(CPACK_DEBIAN_PACKAGE_SECTION games)
# The libraries it needs, worked out from the program by dpkg-shlibdeps
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
# SDL opens Vulkan when it runs, so that isn't found by dpkg-shlibdeps
set(CPACK_DEBIAN_PACKAGE_DEPENDS "libvulkan1")
# A Vulkan driver, and the soundfont for the music and sounds (without one
# the game is silent)
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "mesa-vulkan-drivers | vulkan-icd, fluid-soundfont-gm")
set(CPACK_INSTALL_DEFAULT_DIRECTORY_PERMISSIONS
	OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
include(CPack)
