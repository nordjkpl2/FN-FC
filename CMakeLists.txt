# ## (c) 2025 FunkinCengine by nordjkpl2 ## #
cmake_minimum_required(VERSION 3.21)

# COMPILADOR
# Padrao: clang. Se nenhum compilador foi passado, procura o clang no PATH antes do project().
# GCC (GNU) nao e padrao: so entra no else, e so com confirmacao: -DFNF_ALLOW_GCC=ON.
option(FNF_ALLOW_GCC "Confirma o uso do GCC (GNU) quando o clang nao for usado/funcionar" OFF)
if(NOT CMAKE_C_COMPILER AND NOT DEFINED ENV{CC})
    find_program(FNF_CLANG_EXE NAMES clang)
    if(FNF_CLANG_EXE)
        set(CMAKE_C_COMPILER "${FNF_CLANG_EXE}")
    endif()
endif()

project(FNF_C_ENGINE LANGUAGES C)
set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    set(FNF_TOOLCHAIN clang)
elseif(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    if(NOT FNF_ALLOW_GCC)
        message(FATAL_ERROR
            "Compilador GNU (gcc) detectado, mas o padrao e o clang.\n"
            "Para usar o gcc mesmo assim, reconfigure com -DFNF_ALLOW_GCC=ON.")
    endif()
    message(WARNING "Compilando com GCC (GNU): suporte nao e o principal, pode quebrar.")
    set(FNF_TOOLCHAIN gcc)
else()
    message(FATAL_ERROR "Compilador nao suportado: ${CMAKE_C_COMPILER_ID}. Use clang (padrao).")
endif()

# PLATAFORMA
# Windows: exe GUI (WIN32). Linux: exe de console comum, linkando pthread/dl/m/X11.
if(WIN32)
    enable_language(RC)
    set(FNF_PLATFORM windows)
    set(FNF_EXE_TYPE WIN32)
    # Icone do exe/janela (res/icon.ico: 1 PNG 256px, 64 cores).
    set(FNF_PLATFORM_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/res/app.rc")
    set_source_files_properties(${FNF_PLATFORM_SOURCES}
        PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/res/icon.ico")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(FNF_PLATFORM linux)
    set(FNF_EXE_TYPE "")
else()
    message(FATAL_ERROR "Plataforma ainda nao suportada: ${CMAKE_SYSTEM_NAME}")
endif()

# ARQUITETURA: WIN32 aqui e so o subsistema (GUI), nao a arquitetura.
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Build 64-bit obrigatorio (use clang x86_64/x64).")
endif()
message(STATUS "FNF_C_ENGINE: ${FNF_PLATFORM} / ${FNF_TOOLCHAIN} / arquitetura ${CMAKE_C_COMPILER_ARCHITECTURE_ID} (64-bit)")

# FLAGS
set(FNF_COMPILE_FLAGS
    -Os
    -ffunction-sections
    -fdata-sections
    -fmerge-all-constants
    -funroll-loops
    -fomit-frame-pointer
    -fno-math-errno
    -fno-common
    -fno-ident
    -DNDEBUG
    -DPLATFORM_DESKTOP
    -DGRAPHICS_API_OPENGL_33
)
# LTO e linker: full/thin/lld/icf so no clang; gcc usa -flto normal e o ld padrao.
# Full: um modulo so (exe menor, link mais lento). Thin: -DFNF_LTO_FULL=OFF.
option(FNF_LTO_FULL "LTO completo em vez de thin (clang)" ON)
if(FNF_TOOLCHAIN STREQUAL "clang")
    if(FNF_LTO_FULL)
        set(FNF_LTO_MODE -flto=full)
    else()
        set(FNF_LTO_MODE -flto=thin)
    endif()
    list(APPEND FNF_COMPILE_FLAGS ${FNF_LTO_MODE})
    set(FNF_LINK_FLAGS -Os ${FNF_LTO_MODE} -fuse-ld=lld -Wl,--gc-sections,--icf=all,-O12)
    set(FNF_NOLTO_FLAGS -fno-lto -fuse-ld=lld)
else()
    list(APPEND FNF_COMPILE_FLAGS -flto)
    set(FNF_LINK_FLAGS -Os -flto -Wl,--gc-sections,--icf=all,-O12)
    set(FNF_NOLTO_FLAGS -fno-lto)
endif()
list(APPEND FNF_NOLTO_FLAGS -ffunction-sections -fdata-sections -funroll-loops -fomit-frame-pointer
     -fno-math-errno -fno-stack-protector -fno-common -fno-ident -DNDEBUG)

# PGO (so clang): o compilador mede onde o jogo gasta tempo e decide inline/layout com esses dados.
#   1) cmake -B build-pgo -G Ninja -DCMAKE_C_COMPILER=clang -DFNF_PGO_GEN=ON
#      cmake --build build-pgo ; rodar o jogo, jogar algumas musicas (gera *.profraw)
#   2) llvm-profdata merge -output=engine.profdata <*.profraw>
#   3) cmake -B build-pgo-use -G Ninja -DCMAKE_C_COMPILER=clang -DFNF_PGO_USE=<caminho>/engine.profdata
#      cmake --build build-pgo-use
# CSPGO (opcional, 2o estagio): mede de novo depois do inline, em cima do perfil do passo 2.
#   3b) cmake -B build-cspgo -G Ninja -DCMAKE_C_COMPILER=clang -DFNF_PGO_USE=<caminho>/engine.profdata -DFNF_CSPGO_GEN=ON
#       cmake --build build-cspgo ; rodar o jogo de novo (gera default_*.profraw)
#   3c) llvm-profdata merge -output=engine-cs.profdata engine.profdata <default_*.profraw>
#   3d) passo 3 com -DFNF_PGO_USE=<caminho>/engine-cs.profdata (e FNF_CSPGO_GEN=OFF)
option(FNF_PGO_GEN "PGO: build instrumentado (gera perfil ao rodar)" OFF)
set(FNF_PGO_USE "" CACHE FILEPATH "PGO: arquivo .profdata (llvm-profdata merge) para otimizar com o perfil")
option(FNF_CSPGO_GEN "CSPGO: 2o estagio instrumentado (precisa FNF_PGO_USE)" OFF)
if(FNF_PGO_GEN AND FNF_PGO_USE)
    message(FATAL_ERROR "Use FNF_PGO_GEN ou FNF_PGO_USE, nao os dois.")
endif()
if(FNF_CSPGO_GEN AND NOT FNF_PGO_USE)
    message(FATAL_ERROR "FNF_CSPGO_GEN precisa de FNF_PGO_USE (perfil do 1o estagio).")
endif()
if((FNF_PGO_GEN OR FNF_PGO_USE) AND NOT FNF_TOOLCHAIN STREQUAL "clang")
    message(FATAL_ERROR "PGO so esta configurado para clang.")
endif()
if(FNF_PGO_GEN)
    list(APPEND FNF_COMPILE_FLAGS -fprofile-instr-generate -fcoverage-mapping)
    list(APPEND FNF_NOLTO_FLAGS -fprofile-instr-generate -fcoverage-mapping)
    list(APPEND FNF_LINK_FLAGS -fprofile-instr-generate)
    message(STATUS "FNF_C_ENGINE: PGO gerar perfil (instrumentado)")
elseif(FNF_PGO_USE)
    file(TO_CMAKE_PATH "${FNF_PGO_USE}" FNF_PGO_USE_PATH)
    if(NOT EXISTS "${FNF_PGO_USE_PATH}")
        message(FATAL_ERROR "FNF_PGO_USE nao encontrado: ${FNF_PGO_USE_PATH}")
    endif()
    list(APPEND FNF_COMPILE_FLAGS -fprofile-instr-use=${FNF_PGO_USE_PATH} -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date)
    list(APPEND FNF_NOLTO_FLAGS -fprofile-instr-use=${FNF_PGO_USE_PATH} -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date)
    list(APPEND FNF_LINK_FLAGS -fprofile-instr-use=${FNF_PGO_USE_PATH})
    message(STATUS "FNF_C_ENGINE: PGO usando ${FNF_PGO_USE_PATH}")
    if(FNF_CSPGO_GEN)
        list(APPEND FNF_COMPILE_FLAGS -fcs-profile-generate)
        list(APPEND FNF_NOLTO_FLAGS -fcs-profile-generate)
        list(APPEND FNF_LINK_FLAGS -fcs-profile-generate)
        message(STATUS "FNF_C_ENGINE: CSPGO gerar perfil (2o estagio instrumentado)")
    endif()
endif()

# Strip (opcional): remove a tabela de simbolos do exe. Menor, mas stack traces ficam sem nomes.
# Ligar: cmake -DFNF_STRIP=ON (reconfigurar o cache).
option(FNF_STRIP "Remove simbolos do executavel (menor, sem nomes em crash)" OFF)
if(FNF_STRIP)
    list(APPEND FNF_LINK_FLAGS -Wl,--strip-all)
endif()

# ## Raylib by Ramon Santamaria ## #
set(RAYLIB_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/lib/raylib55")
set(RAYLIB_SRC "${RAYLIB_ROOT}/src")
if(NOT EXISTS "${RAYLIB_SRC}/raylib.h")
    message(FATAL_ERROR "raylib.h not found in lib/raylib55.")
endif()

# ENGINE SOURCES
file(GLOB_RECURSE ENGINE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c"
)
# OTHER LIBRARIES
file(GLOB_RECURSE LIB_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/lib/*.c"
)
list(FILTER LIB_SOURCES EXCLUDE REGEX "raylib55")
list(FILTER LIB_SOURCES EXCLUDE REGEX "wuffs")
# Lua 5.4 (lib/lua54): so a VM. lua.c/luac.c tem main() proprio.
list(FILTER LIB_SOURCES EXCLUDE REGEX "lua54/src/luac?\\.c$")
set(LUA_SOURCES ${LIB_SOURCES})
list(FILTER LUA_SOURCES INCLUDE REGEX "lua54/src/")
# Compat Psych (LuaJIT/5.1): math.pow etc e float->int sem erro (string.sub(s, 2.5)).
set_source_files_properties(${LUA_SOURCES} PROPERTIES
    COMPILE_DEFINITIONS "LUA_COMPAT_5_3;LUA_FLOORN2I=F2Ifloor")
# RAYLIB 5.5
set(RAYLIB_MODULES
    "${RAYLIB_SRC}/raudio.c"
    "${RAYLIB_SRC}/rcore.c"
    "${RAYLIB_SRC}/rmodels.c"
    "${RAYLIB_SRC}/rshapes.c"
    "${RAYLIB_SRC}/rtext.c"
    "${RAYLIB_SRC}/rtextures.c"
    "${RAYLIB_SRC}/utils.c"
    "${RAYLIB_SRC}/rglfw.c"
)

# Overlay de debug (F3): tempos do quadro e draw calls. Desligado por padrao.
# Ligar: cmake -DFNF_DEBUG_STATS=ON (reconfigurar o cache).
option(FNF_DEBUG_STATS "F3 overlay with frame times and draw calls" OFF)
if(FNF_DEBUG_STATS)
    list(APPEND FNF_COMPILE_FLAGS -DFNF_DEBUG_STATS)
endif()

# Dependencias do Linux: X11 (headers do raylib/GLFW), threads e libm.
set(FNF_RAYLIB_INCLUDES
    "${RAYLIB_SRC}"
    "${RAYLIB_SRC}/external/glfw/include"
)
if(FNF_PLATFORM STREQUAL "linux")
    find_package(X11 REQUIRED)
    find_package(Threads REQUIRED)
    list(APPEND FNF_RAYLIB_INCLUDES "${X11_INCLUDE_DIR}")
endif()

# =========
# RAYLIB OBJECT LIBRARY
# =========
add_library(raylib_objects OBJECT
    ${RAYLIB_MODULES}
)

target_include_directories(raylib_objects PRIVATE
    ${FNF_RAYLIB_INCLUDES}
)

target_compile_options(raylib_objects PRIVATE
    ${FNF_COMPILE_FLAGS}
)

# (Wuffs) sem lto (fito)
set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/src/rendering/cpu/PngDecode.c"
    PROPERTIES COMPILE_OPTIONS "-O3;${FNF_NOLTO_FLAGS}")
set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/lib/wuffs-unsupported-snapshot.c"
    PROPERTIES COMPILE_OPTIONS "-Os;${FNF_NOLTO_FLAGS}")

add_executable(FunkinCengine ${FNF_EXE_TYPE}
    main.c
    ${ENGINE_SOURCES}
    ${LIB_SOURCES}
    ${FNF_PLATFORM_SOURCES}
    $<TARGET_OBJECTS:raylib_objects>
)

target_link_options(FunkinCengine PRIVATE
    ${FNF_LINK_FLAGS}
)

if(FNF_PLATFORM STREQUAL "windows")
    target_link_libraries(FunkinCengine PRIVATE
        opengl32
        gdi32
        winmm
        user32
        shell32
    )
else()
    target_link_libraries(FunkinCengine PRIVATE
        ${X11_LIBRARIES}
        Threads::Threads
        m
        ${CMAKE_DL_LIBS}
    )
endif()

target_include_directories(FunkinCengine PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/headers"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/lib"
    ${FNF_RAYLIB_INCLUDES}
)
target_compile_options(FunkinCengine PRIVATE
    ${FNF_COMPILE_FLAGS}
)

set_target_properties(FunkinCengine PROPERTIES
    OUTPUT_NAME "FNFC"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
)
