#
# FindSDL3.cmake
#
# Pomme calls find_package(SDL3). When SDL3 is built from the extern/SDL3 submodule
# with add_subdirectory, its targets already exist, so report it as found.
# Otherwise fall back to the regular config-package search (system or prebuilt SDL3).
#

if(TARGET SDL3::SDL3)
	set(SDL3_FOUND TRUE)
	return()
endif()

find_package(SDL3 CONFIG)
