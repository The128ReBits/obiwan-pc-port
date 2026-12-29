cmake_minimum_required(VERSION 3.20)
project(obiwan_recomp C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$" OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "This bring-up launcher targets x86-64")
endif()
if(WIN32 AND NOT MSVC)
  message(FATAL_ERROR "The Windows launcher is built with MSVC")
elseif(NOT WIN32 AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  message(FATAL_ERROR "This bring-up launcher targets x86-64 Linux or Windows")
endif()
set(_runtime_default "${CMAKE_CURRENT_SOURCE_DIR}/../xbox-linux/third_party/xboxrecomp")
if(DEFINED ENV{XBOXRECOMP_DIR} AND NOT "$ENV{XBOXRECOMP_DIR}" STREQUAL "")
  set(_runtime_default "$ENV{XBOXRECOMP_DIR}")
endif()
set(XBOXRECOMP_DIR "${_runtime_default}" CACHE PATH "Path to separately cloned Xbox Linux runtime dependency")
if(NOT WIN32)
  find_package(OpenSSL REQUIRED)
endif()
# (0.4.3) Full link. RelWithDebInfo links incrementally, which routes every
# call between functions through a jump thunk (the incremental link table),
# and the generated game code is nothing but such calls. A release build
# does not need the incremental link. OBIWAN_FULL_LINK=OFF links as before.
option(OBIWAN_FULL_LINK "Non-incremental link for RelWithDebInfo" ON)
if(MSVC AND OBIWAN_FULL_LINK)
  string(REPLACE "/INCREMENTAL" "/INCREMENTAL:NO" CMAKE_EXE_LINKER_FLAGS_RELWITHDEBINFO "${CMAKE_EXE_LINKER_FLAGS_RELWITHDEBINFO}")
endif()
add_subdirectory("${XBOXRECOMP_DIR}" "${CMAKE_BINARY_DIR}/runtime")
file(GLOB GENERATED CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/recomp/gen/*.c")
if(NOT GENERATED)
  message(FATAL_ERROR "Run tools/generate_obiwan.py before configuring this project")
endif()
# (0.4.3) APU fast path. The APU window is unmapped, so every guest access
# to an APU register is a host exception that the VEH decodes and emulates;
# L05_7 counted ~45 000 a second on the game thread (DirectSound voice
# updates). The generated code names those registers by constant address
# (-24641536..-25165824 as signed decimals), so the files that have such
# accesses are compiled from a copy where MEM32(<constant>) = v becomes
# obiwan_apu_wr32() and other MEM32(<constant>) reads obiwan_apu_rd32()
# (src/apu_rapido.c): the same register model, without the exception.
# Constants of that form outside the APU window keep the plain access there.
# OBIWAN_APU_FAST=OFF compiles the generated files unchanged.
option(OBIWAN_APU_FAST "Call the APU model directly for constant APU registers" ON)
if(OBIWAN_APU_FAST)
  set(_apu_const "-2(4[6-9]|5[01])[0-9][0-9][0-9][0-9][0-9]")
  set(_apu_out "${CMAKE_CURRENT_BINARY_DIR}/apu_rapido")
  file(MAKE_DIRECTORY "${_apu_out}")
  set(_apu_files "")
  foreach(_g IN LISTS GENERATED)
    file(STRINGS "${_g}" _apu_hit REGEX "MEM32\\(${_apu_const}\\)" LIMIT_COUNT 1)
    if(_apu_hit)
      file(READ "${_g}" _apu_text)
      string(REGEX REPLACE "MEM32\\((${_apu_const})\\) = ([^;]+);"
             "obiwan_apu_wr32((uint32_t)(\\1), (uint32_t)(\\3));" _apu_text "${_apu_text}")
      string(REGEX REPLACE "MEM32\\((${_apu_const})\\)"
             "obiwan_apu_rd32((uint32_t)(\\1))" _apu_text "${_apu_text}")
      get_filename_component(_apu_name "${_g}" NAME)
      file(WRITE "${_apu_out}/${_apu_name}.new"
           "/* APU fast path: copy of src/recomp/gen/${_apu_name} (CMakeLists.txt) */\n#include <stdint.h>\nuint32_t obiwan_apu_rd32(uint32_t va);\nvoid obiwan_apu_wr32(uint32_t va, uint32_t v);\n${_apu_text}")
      file(COPY_FILE "${_apu_out}/${_apu_name}.new" "${_apu_out}/${_apu_name}" ONLY_IF_DIFFERENT)
      file(REMOVE "${_apu_out}/${_apu_name}.new")
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_g}")
      list(APPEND _apu_files "${_apu_name}")
      list(TRANSFORM GENERATED REPLACE "^${_g}$" "${_apu_out}/${_apu_name}")
    endif()
  endforeach()
  message(STATUS "APU fast path: ${_apu_files}")
endif()
# (2026-12-07) Guest registers in locals. The generated code keeps eax..esp
# and the x87 stack in thread-local globals, and since every guest memory
# access is volatile MSVC reloads and stores them around each one: most of
# the game thread's time in a combat stretch, spread over thousands of
# functions. tools/localiza_regs.py writes copies in which each function works
# on locals and stores them back before every call and return (see the
# script for what it leaves alone). Runs before the renames and forced
# includes below so their properties land on the copies.
# On by default since 0.5.1 (about twice the combat frame rate measured
# offline); OBIWAN_LOCAL_REGS=OFF compiles the generated files unchanged.
option(OBIWAN_LOCAL_REGS "Keep guest registers in locals inside translated functions" ON)
set(OBIWAN_LOCAL_REGS_SKIP "recomp_0048.c;recomp_stubs_unresolved.c"
  CACHE STRING "Generated files compiled without localiza_regs.py")
if(OBIWAN_LOCAL_REGS)
  if(DEFINED ENV{OBIWAN_BUILD_PYTHON})
    set(_lr_python "$ENV{OBIWAN_BUILD_PYTHON}")
  else()
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(_lr_python "${Python3_EXECUTABLE}")
  endif()
endif()
function(obiwan_local_regs _var _sub _todo)
  set(_files "${${_var}}")
  set(_lr_out "${CMAKE_CURRENT_BINARY_DIR}/${_sub}")
  set(_lr_script "${CMAKE_CURRENT_SOURCE_DIR}/tools/localiza_regs.py")
  file(MAKE_DIRECTORY "${_lr_out}")
  list(JOIN _todo "\n" _lr_text)
  file(WRITE "${_lr_out}/entrada.txt" "${_lr_text}\n")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_lr_script}")
  set(_lr_cache_arg)
  if(NOT "$ENV{RECOMP_FIX_LOCAL_REGS_CACHE}" STREQUAL "0")
    set(_lr_cache_arg --cache)
  endif()
  # (2026-12-22) The x87 stack top is worked out while writing the copies and
  # float compares jump directly; 0 writes the form of 0.5.5.
  set(_lr_static_arg)
  if("$ENV{RECOMP_FIX_STATIC_X87}" STREQUAL "0")
    set(_lr_static_arg --no-static)
  endif()
  # (2026-12-22) Runs of x87 arithmetic look at the precision control once and
  # not after every operation; 0 leaves this out.
  if("$ENV{RECOMP_FIX_X87_BLOCKS}" STREQUAL "0")
    list(APPEND _lr_static_arg --no-blocks)
  endif()
  execute_process(COMMAND "${_lr_python}" -B "${_lr_script}"
                  --list "${_lr_out}/entrada.txt" --out "${_lr_out}" --fp
                  --skip "${OBIWAN_LOCAL_REGS_SKIP}" --stats "${_lr_out}/informe.txt"
                  ${_lr_cache_arg} ${_lr_static_arg}
                  RESULT_VARIABLE _lr_result OUTPUT_VARIABLE _lr_pairs
                  OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT _lr_result STREQUAL "0")
    message(FATAL_ERROR "localiza_regs.py failed (${_lr_result})")
  endif()
  string(REPLACE "\n" ";" _lr_pairs "${_lr_pairs}")
  set(_n 0)
  foreach(_p IN LISTS _lr_pairs)
    string(FIND "${_p}" "|" _bar)
    if(_bar LESS 1)
      continue()
    endif()
    string(SUBSTRING "${_p}" 0 ${_bar} _in)
    math(EXPR _b1 "${_bar} + 1")
    string(SUBSTRING "${_p}" ${_b1} -1 _copy)
    string(STRIP "${_copy}" _copy)
    file(TO_CMAKE_PATH "${_copy}" _copy)
    list(FIND _files "${_in}" _idx)
    if(_idx GREATER -1)
      list(REMOVE_AT _files ${_idx})
      list(INSERT _files ${_idx} "${_copy}")
      math(EXPR _n "${_n} + 1")
    endif()
  endforeach()
  message(STATUS "Guest registers in locals (${_sub}): ${_n} files, see ${_lr_out}/informe.txt")
  set(${_var} "${_files}" PARENT_SCOPE)
endfunction()
if(OBIWAN_LOCAL_REGS)
  obiwan_local_regs(GENERATED regs_locales "${GENERATED}")
endif()
# (2026-11-29) Real widescreen: the generated camera field-of-view function
# (0x2F7A0) and the projection builder (0x118540) are compiled under other
# names and src/panoramica.c takes their place, so the generated code itself
# stays as the generator wrote it.
# Look up the wrappers in one pass, retaining the first definition if the
# generated partitions contain overlapping entry points.
set(_wrapped_symbols
  sub_0002F7A0 sub_00118540 sub_00036750 sub_0007F550
  LoadProfileSavegame sub_00370460 sub_00062AB0 sub_0036B1D0 sub_00233350
  sub_0009B700 Xbe_XInputGetState sub_0036AFA0 sub_000E31D0
  sub_0021BFF0 sub_002DEC4A sub_002CAFA0 sub_001D21F0)
list(JOIN _wrapped_symbols "|" _wrapped_pattern)
foreach(_g IN LISTS GENERATED)
  file(STRINGS "${_g}" _wrapped_body REGEX "^void (${_wrapped_pattern})\\(void\\)$")
  foreach(_line IN LISTS _wrapped_body)
    string(REGEX MATCH "${_wrapped_pattern}" _symbol "${_line}")
    if(NOT DEFINED _obiwan_gen_${_symbol})
      set(_obiwan_gen_${_symbol} "${_g}")
      list(REMOVE_ITEM _wrapped_symbols "${_symbol}")
    endif()
  endforeach()
  if(NOT _wrapped_symbols)
    break()
  endif()
endforeach()

function(obiwan_generated_file _sub _what _out)
  if(NOT DEFINED _obiwan_gen_${_sub})
    message(FATAL_ERROR "${_sub} (${_what}) not found in the generated code")
  endif()
  set(${_out} "${_obiwan_gen_${_sub}}" PARENT_SCOPE)
endfunction()

function(obiwan_rename_gen _sub _new _what)
  obiwan_generated_file("${_sub}" "${_what}" _file)
  get_source_file_property(_defs "${_file}" COMPILE_DEFINITIONS)
  if(NOT _defs)
    set(_defs "")
  endif()
  list(APPEND _defs "${_sub}=${_new}")
  set_source_files_properties("${_file}" PROPERTIES COMPILE_DEFINITIONS "${_defs}")
endfunction()
obiwan_rename_gen(sub_0002F7A0 obiwan_fov_orig "camera field of view")
obiwan_rename_gen(sub_00118540 obiwan_proj_orig "projection builder")
obiwan_rename_gen(sub_00036750 obiwan_frustum_orig "camera clipping planes")
obiwan_rename_gen(sub_0007F550 obiwan_letterbox_orig "cinematic letterbox overlay")
# Keep the title's XAPI and its polling code. src/mando.c filters the level
# startup notification and traces the state that the title actually reads.
obiwan_rename_gen(sub_0009B700 obiwan_quitado_orig "controller removed event")
obiwan_rename_gen(Xbe_XInputGetState obiwan_pad_read_orig "XInputGetState")
# (2026-12-22) Recording and playback of a game for repeatable tests
# (src/tas.c): the main loop's frame, the title's clock and whether a voice
# is still playing.
obiwan_rename_gen(sub_0021BFF0 obiwan_frame_orig "main loop frame")
obiwan_rename_gen(sub_002DEC4A obiwan_qpc_orig "QueryPerformanceCounter")
obiwan_rename_gen(sub_002CAFA0 obiwan_voice_orig "voice still playing")
# (2026-11-29) Every level unlocked: the file that holds LoadProfileSavegame
# and RunFrontEndFlow also calls them, so instead of a rename it gets
# src/desbloqueo_gen.h forced in, which renames only the two definitions;
# src/desbloqueo.c takes their place.
function(obiwan_force_include_gen _sub _hdr _what)
  obiwan_generated_file("${_sub}" "${_what}" _file)
  set_property(SOURCE "${_file}" APPEND PROPERTY OBJECT_DEPENDS "${_hdr}")
  if(MSVC)
    set_property(SOURCE "${_file}" APPEND PROPERTY COMPILE_OPTIONS "/FI${_hdr}")
  else()
    set_property(SOURCE "${_file}" APPEND PROPERTY COMPILE_OPTIONS -include "${_hdr}")
  endif()
endfunction()
obiwan_force_include_gen(LoadProfileSavegame "${CMAKE_CURRENT_SOURCE_DIR}/src/desbloqueo_gen.h" "profile savegame load")
obiwan_force_include_gen(sub_00370460 "${CMAKE_CURRENT_SOURCE_DIR}/src/submit_gpu_gen.h" "NV2A pushbuffer submission")
obiwan_force_include_gen(sub_0036B1D0 "${CMAKE_CURRENT_SOURCE_DIR}/src/submit_gpu_gen.h" "D3D vertex buffer lock")
obiwan_force_include_gen(sub_0036AFA0 "${CMAKE_CURRENT_SOURCE_DIR}/src/submit_gpu_gen.h" "D3D Swap")
obiwan_force_include_gen(sub_00062AB0 "${CMAKE_CURRENT_SOURCE_DIR}/src/sombras_gen.h" "shadow caster draw")
obiwan_force_include_gen(sub_00233350 "${CMAKE_CURRENT_SOURCE_DIR}/src/sombras_blob_gen.h" "blob shadow build")
obiwan_force_include_gen(sub_000E31D0 "${CMAKE_CURRENT_SOURCE_DIR}/src/ambito_gen.h" "script scope variable lookup")
obiwan_force_include_gen(sub_001D21F0 "${CMAKE_CURRENT_SOURCE_DIR}/src/postura_gen.h" "actor animation table index")
if(MSVC AND DEFINED ENV{OBIWAN_BUILD_PYTHON} AND NOT "$ENV{RECOMP_FIX_BUILD_SPLIT}" STREQUAL "0")
  set(_chunk "${CMAKE_CURRENT_SOURCE_DIR}/src/recomp/gen/recomp_0048.c")
  if(_chunk IN_LIST GENERATED)
    file(SIZE "${_chunk}" _chunk_size)
    get_source_file_property(_chunk_defs "${_chunk}" COMPILE_DEFINITIONS)
    get_source_file_property(_chunk_options "${_chunk}" COMPILE_OPTIONS)
    if(_chunk_size GREATER 4194304 AND NOT _chunk_defs AND NOT _chunk_options)
      set(_split_script "${CMAKE_CURRENT_SOURCE_DIR}/tools/split_build_chunk.py")
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_chunk}" "${_split_script}")
      execute_process(COMMAND "$ENV{OBIWAN_BUILD_PYTHON}" -B "${_split_script}" "${_chunk}"
                      "${CMAKE_CURRENT_BINARY_DIR}/split"
                      RESULT_VARIABLE _split_result OUTPUT_VARIABLE _split_parts
                      OUTPUT_STRIP_TRAILING_WHITESPACE)
      if(NOT _split_result STREQUAL "0")
        message(FATAL_ERROR "Could not split recomp_0048.c (${_split_result})")
      endif()
      string(REPLACE "\n" ";" _split_parts "${_split_parts}")
      list(REMOVE_ITEM GENERATED "${_chunk}")
      list(APPEND GENERATED ${_split_parts})
      if(OBIWAN_LOCAL_REGS)
        obiwan_local_regs(GENERATED regs_locales_split "${_split_parts}")
      endif()
    endif()
  endif()
endif()
# (2026-12-07) MSVC gives up optimising a function past an internal size
# limit (warning C4883, off by default) and emits it as if /Od: every guest
# register access recomputes its thread-local address. The hottest game-thread
# function of a level (sub_0010BD40, a per-triangle loop) is one of them.
# /d2OptimizeHugeFunctions lifts the limit. The files listed in
# OBIWAN_MSVC_OPT_HUGE_SKIP hold functions of 5 000 to 44 000 lines that would
# take far too long to optimise; they keep the default behaviour.
# On by default since 0.5.1; OBIWAN_MSVC_OPT_HUGE=OFF compiles every file as
# before (much faster to build, slower to run).
option(OBIWAN_MSVC_OPT_HUGE "Force MSVC to optimise very large translated functions" ON)
set(OBIWAN_MSVC_OPT_HUGE_SKIP
  "recomp_0005.c;recomp_0009.c;recomp_0023.c;recomp_0048.c;recomp_0049.c;recomp_0123.c;recomp_0210.c;recomp_0211.c;recomp_0216.c;recomp_0222.c;recomp_0228.c;recomp_0269.c;recomp_0270.c;recomp_0271.c"
  CACHE STRING "Generated files left to MSVC's default size limit")
if(MSVC AND OBIWAN_MSVC_OPT_HUGE)
  set(_huge_files "")
  foreach(_g IN LISTS GENERATED)
    get_filename_component(_huge_name "${_g}" NAME)
    # recomp_0048_NN.c are the parts the split above cuts recomp_0048.c into.
    if(_huge_name MATCHES "^recomp_entry_|^recomp_0048_" OR _huge_name IN_LIST OBIWAN_MSVC_OPT_HUGE_SKIP)
      continue()
    endif()
    set_property(SOURCE "${_g}" APPEND PROPERTY COMPILE_OPTIONS /d2OptimizeHugeFunctions)
    list(APPEND _huge_files "${_huge_name}")
  endforeach()
  list(LENGTH _huge_files _huge_count)
  message(STATUS "MSVC huge-function optimisation: ${_huge_count} generated files")
endif()
add_executable(obiwan_recomp src/main.c src/manual.c src/perfil.c src/panoramica.c src/desbloqueo.c src/apu_rapido.c src/mando.c src/submit_gpu.c src/sombras.c src/ambito.c src/postura.c src/recuperado.c src/menu_secreto.c src/tas.c ${GENERATED})
target_include_directories(obiwan_recomp PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/recomp/gen")
if(WIN32)
  # UTF-8 process code page for non-ASCII install and save folders (see the file).
  target_sources(obiwan_recomp PRIVATE src/obiwan_recomp.manifest)
  # CNG hashes the XBE; dbghelp names the host function in a fatal report.
  target_link_libraries(obiwan_recomp PRIVATE xboxrecomp bcrypt dbghelp)
  target_compile_definitions(obiwan_recomp PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
  # MSVC does not optimise on strict aliasing or signed overflow; the
  # generated files need the larger section limit.
  target_compile_options(obiwan_recomp PRIVATE /bigobj)
  target_link_options(obiwan_recomp PRIVATE /LARGEADDRESSAWARE)
  option(OBIWAN_MSVC_IPO "Optimize translated game code across generated partitions" OFF)
  if(OBIWAN_MSVC_IPO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT _ipo_supported OUTPUT _ipo_info LANGUAGES C)
    if(NOT _ipo_supported)
      message(FATAL_ERROR "MSVC IPO is unavailable: ${_ipo_info}")
    endif()
    set_property(TARGET obiwan_recomp PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
    target_link_options(obiwan_recomp PRIVATE /INCREMENTAL:NO /OPT:REF /OPT:NOICF)
  endif()
else()
  target_link_libraries(obiwan_recomp PRIVATE xboxrecomp OpenSSL::Crypto)
  # Start with debug-friendly code; guest semantics must not depend on host aliasing rules.
  target_compile_options(obiwan_recomp PRIVATE -fno-strict-aliasing -fwrapv)
  target_link_options(obiwan_recomp PRIVATE -rdynamic)
endif()
