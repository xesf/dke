# Dark Earth — Android native library (libdke.so)
#
# Built once per ABI by build.sh with the NDK's toolchain file; build.sh then
# packs the libraries, GameActivity and the manifest into an APK. Like vita/,
# this compiles ../../src directly.

cmake_minimum_required(VERSION 3.16)
project(dke_android C)

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
file(GLOB SRC
    ${ROOT}/src/*.c
    ${ROOT}/src/libsys/*.c
    ${ROOT}/src/libsys/audio/*.c
    ${ROOT}/src/libsys/graphics/*.c
    ${ROOT}/src/levels/*.c
    ${ROOT}/src/menu/*.c)
set(GLUE ${ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c)

add_library(dke SHARED ${SRC} ${ROOT}/src/libsys/platforms/android.c ${GLUE})
target_include_directories(dke PRIVATE ${ROOT}/src ${ROOT}/src/libsys
                           ${ANDROID_NDK}/sources/android/native_app_glue)
set_property(TARGET dke PROPERTY C_STANDARD 99)
target_compile_definitions(dke PRIVATE PLATFORM_ANDROID _DEFAULT_SOURCE)

# main() becomes dke_main, called by android_main once there is a window.
set_source_files_properties(${ROOT}/src/main.c PROPERTIES COMPILE_DEFINITIONS main=dke_main)

# -fsigned-char: char is unsigned on ARM but the engine was written for x86,
# where it is signed.
target_compile_options(dke PRIVATE -O2 -fsigned-char -fwrapv -fno-math-errno
                       -Wall -Wno-missing-braces -Wno-unused-function -Wno-unused-variable)

# ANativeActivity_onCreate lives in the glue and must survive --gc-sections.
target_link_options(dke PRIVATE -u ANativeActivity_onCreate)
target_link_libraries(dke PRIVATE android aaudio log m)
