# MCPX APU Emulation Library
# Extracted from xemu (https://github.com/xemu-project/xemu)
#
# Voice Processor (VP): ADPCM/PCM decode, sample mixing, envelopes, filters
# Global Processor (GP) / Encode Processor (EP): xemu's DSP56300 interpreter
#   (dsp/, from Hatari, GPL-2.0-or-later), with the old passthrough as fallback

# xemu's MCPX DSP56300 cores. Built apart so only these sources see the
# small QEMU stand-ins under dsp/shim.
add_library(xbox_apu_dsp STATIC
    dsp/dsp.c
    dsp/dsp_c.c
    dsp/dsp_dma.c
    dsp/interp/dsp_cpu.c
)
target_include_directories(xbox_apu_dsp PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/dsp/shim
    ${CMAKE_CURRENT_SOURCE_DIR}/dsp
)
if(MSVC)
    # /Ob2: the interpreter lives on small helpers; RelWithDebInfo's /Ob1
    # leaves them as calls.
    target_compile_options(xbox_apu_dsp PRIVATE /W3 /wd4244 /wd4146 /wd4267
        /wd4018 /wd4996 $<$<CONFIG:RelWithDebInfo>:/Ob2>)
    target_compile_definitions(xbox_apu_dsp PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

add_library(xbox_apu STATIC
    apu_core.c
    apu_vp.c
    apu_dsp.c
    apu_mmio_hook.c
    apu_xaudio2.c
    apu_sdl2.c
    apu_wav.c
)

target_include_directories(xbox_apu PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# qemu_shim.h lives in nv2a/ - shared QEMU type abstraction
target_include_directories(xbox_apu PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../nv2a
)

if(MSVC)
    target_compile_options(xbox_apu PRIVATE
        /W3
        /wd4244  # conversion warnings (float/double/int)
        /wd4146  # unary minus on unsigned
        /wd4267  # size_t to int conversion
    )
    target_compile_definitions(xbox_apu PRIVATE
        _CRT_SECURE_NO_WARNINGS
        _USE_MATH_DEFINES
    )
endif()

if(WIN32)
    # xaudio2_8 for XAudio2Create, which apu_xaudio2.c calls directly.
    # It was missing: nothing had ever referenced this library from a linked
    # target, so the archive was built and never pulled in, and the first
    # target to actually call into the APU failed at link with an undefined
    # XAudio2Create rather than at build time here.
    target_link_libraries(xbox_apu PRIVATE xbox_apu_dsp platform kernel32 winmm xaudio2_8 ole32)
else()
    # POSIX (macOS, Linux): platform layer (Win32 primitives on POSIX),
    # SDL2 for the audio device (apu_sdl2.c) and libm
    find_package(SDL2 REQUIRED)
    target_link_libraries(xbox_apu PRIVATE xbox_apu_dsp platform SDL2::SDL2 m)
endif()
