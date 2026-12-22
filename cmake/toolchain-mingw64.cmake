# Cross-compile ffd.exe for 64-bit Windows with MinGW-w64 from Linux/WSL.
#   cmake -S . -B build/win64 -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-mingw64.cmake
# SDL2 comes from the official SDL2-devel-*-mingw package unpacked under
# tools/sdk/ (see tools/build_windows.sh), or from FFD_SDL2_MINGW_DIR.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(TOOLCHAIN_PREFIX x86_64-w64-mingw32)
set(CMAKE_C_COMPILER ${TOOLCHAIN_PREFIX}-gcc)
set(CMAKE_CXX_COMPILER ${TOOLCHAIN_PREFIX}-g++)
set(CMAKE_RC_COMPILER ${TOOLCHAIN_PREFIX}-windres)

if(NOT FFD_SDL2_MINGW_DIR)
    file(GLOB _sdl_dirs "${CMAKE_CURRENT_LIST_DIR}/../tools/sdk/SDL2-*/${TOOLCHAIN_PREFIX}")
    list(SORT _sdl_dirs)
    list(REVERSE _sdl_dirs)
    list(GET _sdl_dirs 0 FFD_SDL2_MINGW_DIR)
endif()
set(FFD_SDL2_MINGW_DIR "${FFD_SDL2_MINGW_DIR}" CACHE PATH "SDL2 MinGW prefix (contains bin/SDL2.dll)")

set(CMAKE_FIND_ROOT_PATH /usr/${TOOLCHAIN_PREFIX} ${FFD_SDL2_MINGW_DIR})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(SDL2_DIR "${FFD_SDL2_MINGW_DIR}/lib/cmake/SDL2")
