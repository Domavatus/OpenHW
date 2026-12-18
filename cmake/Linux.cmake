# Native Linux build: the shared engine with the native Vulkan renderer.
# Included by the top-level CMakeLists.txt, which returns right afterwards.

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "OpenHW requires a 64-bit toolchain.")
endif()
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

option(HW_ENABLE_DIAGNOSTICS "Compile engine logging, profiling and captures" ON)
option(HW_ENABLE_LIVE_MAP_AUTHORING "Live map/lighting editors" ON)
option(HW_ENABLE_ASAN "Enable AddressSanitizer" OFF)
set(HW_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(HW_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(HW_LINUX_DIR "${HW_SOURCE_DIR}/src/Linux")

find_package(SDL2 CONFIG REQUIRED)
find_package(BISON REQUIRED)
find_package(FLEX REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(Threads REQUIRED)
find_package(OpenSSL REQUIRED)
find_program(HW_DXC_EXECUTABLE NAMES dxc HINTS "${HW_SOURCE_DIR}/.deps/dxc/bin")
if(NOT HW_DXC_EXECUTABLE)
    message(FATAL_ERROR "dxc was not found. Run Linux/bootstrap.sh or set HW_DXC_EXECUTABLE.")
endif()

include(FetchContent)
FetchContent_Declare(stb_truetype
    URL https://raw.githubusercontent.com/nothings/stb/f0569113c93ad095470c54bf34a17b36646bbbb5/stb_truetype.h
    URL_HASH SHA256=ecd30b05e0dd4fea3a13c26810dd9e1992dc379049482c393d5a19e6b5090aab
    DOWNLOAD_NO_EXTRACT TRUE)
FetchContent_Declare(vulkan_headers
    GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers.git
    GIT_TAG 29f979ee5aa58b7b005f805ea8df7a855c39ff37)
FetchContent_Declare(volk
    GIT_REPOSITORY https://github.com/zeux/volk.git
    GIT_TAG 59d26900f53c7621a8ba8ab0e3f18d3bd883fa9a)
FetchContent_Declare(spirv_headers
    GIT_REPOSITORY https://github.com/KhronosGroup/SPIRV-Headers.git
    GIT_TAG 2a9b6f951c7d6b04b6c21fe1bf3f475b68b84801)
FetchContent_Declare(directx_headers
    GIT_REPOSITORY https://github.com/microsoft/DirectX-Headers.git
    GIT_TAG bd514ce9b0c3504610e27a5d51a2f9c31063c281)
FetchContent_Declare(directxmath
    GIT_REPOSITORY https://github.com/microsoft/DirectXMath.git
    GIT_TAG d9639569f69b0c3557ccfeeccca0c84f251555ab)
FetchContent_Declare(directxtex
    GIT_REPOSITORY https://github.com/microsoft/DirectXTex.git
    GIT_TAG ae4370c788f4cd52b347eba30912ab255cfc90ec
    SOURCE_SUBDIR unused)
# DXGI/D3D compiler declarations only; DirectX-Headers does not carry them.
FetchContent_Declare(mingw_directx_headers
    GIT_REPOSITORY https://github.com/misyltoad/mingw-directx-headers.git
    GIT_TAG 9df86f2341616ef1888ae59919feaa6d4fad693d)
set(VOLK_PULL_IN_VULKAN OFF CACHE BOOL "" FORCE)
set(DXHEADERS_BUILD_TEST OFF CACHE BOOL "" FORCE)
set(DXHEADERS_BUILD_GOOGLE_TEST OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(vulkan_headers volk spirv_headers directx_headers directxmath
    directxtex mingw_directx_headers stb_truetype)
target_link_libraries(volk PUBLIC Vulkan::Headers)

# The shared sources address volk through renamed symbols (VulkanDispatch.h).
file(STRINGS "${volk_SOURCE_DIR}/volk.h" _hw_volk_declarations REGEX "^extern PFN_vk")
set(_hw_volk_symbols "#pragma once\n")
foreach(_hw_volk_declaration IN LISTS _hw_volk_declarations)
    if(_hw_volk_declaration MATCHES " (vk[A-Za-z0-9_]+)")
        string(APPEND _hw_volk_symbols "#define ${CMAKE_MATCH_1} hw_${CMAKE_MATCH_1}\n")
    endif()
endforeach()
file(GENERATE OUTPUT "${HW_GENERATED_DIR}/Vulkan/VulkanDispatchSymbols.h" CONTENT "${_hw_volk_symbols}")
target_compile_options(volk PRIVATE -include "${HW_GENERATED_DIR}/Vulkan/VulkanDispatchSymbols.h")

# dxgi*.h, d3d11*.h and d3dcompiler.h must not shadow DirectX-Headers' d3d12.h.
set(HW_DXGI_INCLUDE "${CMAKE_CURRENT_BINARY_DIR}/dxgi-include")
foreach(_header dxgi.h dxgi1_2.h dxgi1_3.h dxgi1_4.h dxgi1_5.h dxgi1_6.h dxgitype.h d3dcompiler.h d3d11shader.h _mingw_unicode.h)
    if(EXISTS "${mingw_directx_headers_SOURCE_DIR}/${_header}")
        configure_file("${mingw_directx_headers_SOURCE_DIR}/${_header}" "${HW_DXGI_INCLUDE}/${_header}" COPYONLY)
    endif()
endforeach()

add_library(hw_directx_types INTERFACE)
target_include_directories(hw_directx_types SYSTEM INTERFACE
    "${HW_LINUX_DIR}/include"
    "${directx_headers_SOURCE_DIR}/include"
    "${directx_headers_SOURCE_DIR}/include/directx"
    "${directx_headers_SOURCE_DIR}/include/dxguids"
    "${directx_headers_SOURCE_DIR}/include/wsl/stubs"
    "${directxmath_SOURCE_DIR}/Inc"
    "${directxtex_SOURCE_DIR}/DirectXTex"
    "${HW_DXGI_INCLUDE}")

# CPU image codec only: DDS container, BC decode, convert, resize and mips.
add_library(hw_directxtex STATIC
    "${directxtex_SOURCE_DIR}/DirectXTex/BC.cpp"
    "${directxtex_SOURCE_DIR}/DirectXTex/BC4BC5.cpp"
    "${directxtex_SOURCE_DIR}/DirectXTex/BC6HBC7.cpp"
    "${directxtex_SOURCE_DIR}/DirectXTex/DirectXTexCompress.cpp"
    "${directxtex_SOURCE_DIR}/DirectXTex/DirectXTexConvert.cpp"
    "${directxtex_SOURCE_DIR}/DirectXTex/DirectXTexDDS.cpp"
    "${directxtex_SOURCE_DIR}/DirectXTex/DirectXTexImage.cpp"
    "${directxtex_SOURCE_DIR}/DirectXTex/DirectXTexMipmaps.cpp"
    "${directxtex_SOURCE_DIR}/DirectXTex/DirectXTexMisc.cpp"
    "${directxtex_SOURCE_DIR}/DirectXTex/DirectXTexResize.cpp"
    "${directxtex_SOURCE_DIR}/DirectXTex/DirectXTexUtil.cpp")
target_link_libraries(hw_directxtex PUBLIC hw_directx_types)
target_compile_features(hw_directxtex PUBLIC cxx_std_17)
target_compile_options(hw_directxtex PRIVATE -w)

# --- Mission scripts -------------------------------------------------------
file(MAKE_DIRECTORY "${HW_GENERATED_DIR}/kas2c" "${HW_GENERATED_DIR}/Game"
    "${HW_GENERATED_DIR}/Missions" "${HW_GENERATED_DIR}/Modern" "${HW_GENERATED_DIR}/Vulkan")
BISON_TARGET(KasParser "${HW_SOURCE_DIR}/tools/kas2c/parser.y" "${HW_GENERATED_DIR}/kas2c/parser.c"
    DEFINES_FILE "${HW_GENERATED_DIR}/kas2c/parser.h")
FLEX_TARGET(KasLexer "${HW_SOURCE_DIR}/tools/kas2c/lexer.l" "${HW_GENERATED_DIR}/kas2c/lexer.c"
    COMPILE_FLAGS "-i")
ADD_FLEX_BISON_DEPENDENCY(KasLexer KasParser)
add_executable(kas2c "${HW_SOURCE_DIR}/tools/kas2c/kas2c.c" ${BISON_KasParser_OUTPUTS} ${FLEX_KasLexer_OUTPUTS})
target_include_directories(kas2c PRIVATE "${HW_SOURCE_DIR}/tools/kas2c" "${HW_SOURCE_DIR}/src/Game"
    "${HW_GENERATED_DIR}/kas2c")
target_link_libraries(kas2c PRIVATE SDL2::SDL2)
target_compile_definitions(kas2c PRIVATE SDL_MAIN_HANDLED _GNU_SOURCE)
target_compile_options(kas2c PRIVATE -std=gnu11 -w)

set(HW_PREPROCESS_SCRIPT "${HW_SOURCE_DIR}/cmake/Preprocess.cmake")
set(HW_MISSION_SOURCES)
file(GLOB HW_KAS_HEADERS CONFIGURE_DEPENDS "${HW_SOURCE_DIR}/src/Missions/SinglePlayer/*.kash")
file(GLOB HW_KAS_FILES CONFIGURE_DEPENDS "${HW_SOURCE_DIR}/src/Missions/SinglePlayer/Mission*.kas")
foreach(_input IN LISTS HW_KAS_FILES ITEMS "${HW_SOURCE_DIR}/src/Missions/Tutorials/Tutorial1.kas")
    get_filename_component(_name "${_input}" NAME_WE)
    set(_base "${HW_GENERATED_DIR}/Missions/${_name}")
    add_custom_command(OUTPUT "${_base}.c" "${_base}.h" "${_base}.func.c"
        COMMAND "${CMAKE_COMMAND}" "-DHW_COMPILER=${CMAKE_C_COMPILER}" -DHW_MODE=GNU
            "-DHW_INPUT=${_input}" "-DHW_OUTPUT=${_base}.kp" -P "${HW_PREPROCESS_SCRIPT}"
        COMMAND kas2c "${_base}.kp" "${_base}.c" "${_base}.h" "${_base}.func.c"
        DEPENDS kas2c "${_input}" ${HW_KAS_HEADERS} "${HW_PREPROCESS_SCRIPT}"
        COMMENT "Generating ${_name} mission sources" VERBATIM)
    list(APPEND HW_MISSION_SOURCES "${_base}.c" "${_base}.h" "${_base}.func.c")
endforeach()

set(HW_WRAPPED_FUNCTIONS "${HW_GENERATED_DIR}/Game/wrapped_functions.h")
add_custom_command(OUTPUT "${HW_WRAPPED_FUNCTIONS}"
    COMMAND "${CMAKE_COMMAND}" "-DHW_COMPILER=${CMAKE_C_COMPILER}" -DHW_MODE=GNU
        "-DHW_INPUT=${HW_SOURCE_DIR}/src/Game/functions.h" "-DHW_OUTPUT=${HW_WRAPPED_FUNCTIONS}"
        -P "${HW_PREPROCESS_SCRIPT}"
    DEPENDS "${HW_SOURCE_DIR}/src/Game/functions.h" "${HW_SOURCE_DIR}/src/Game/wrap.h"
        "${HW_SOURCE_DIR}/src/Game/wrap_types.h" "${HW_PREPROCESS_SCRIPT}"
    VERBATIM)
set_source_files_properties("${HW_SOURCE_DIR}/src/Game/ETG.c" PROPERTIES OBJECT_DEPENDS "${HW_WRAPPED_FUNCTIONS}")

# --- Shaders ---------------------------------------------------------------
set(HW_VULKAN_HEADERS)
foreach(_name VulkanShaders VulkanRayShaders VulkanCompositeShaders VulkanFullRasterShaders VulkanBackgroundShaders)
    list(APPEND HW_VULKAN_HEADERS "${HW_GENERATED_DIR}/Vulkan/${_name}.h")
endforeach()
set(_modern "${HW_SOURCE_DIR}/src/Modern")
add_custom_command(OUTPUT ${HW_VULKAN_HEADERS}
    COMMAND "${Python3_EXECUTABLE}" "${HW_SOURCE_DIR}/tools/build_vulkan_shaders.py"
        "${_modern}" "${HW_GENERATED_DIR}/Vulkan" "${HW_DXC_EXECUTABLE}"
    DEPENDS "${HW_SOURCE_DIR}/tools/build_vulkan_shaders.py"
        "${_modern}/LegacyD3D11Renderer.inc" "${_modern}/LegacyD3D12GL.cpp" "${_modern}/ShipReflection.hlsli"
        "${_modern}/ModernRaytracing.hlsl" "${_modern}/ModernGraphics.cpp" "${_modern}/GoodGodRaysShader.h"
        "${_modern}/RasterMissionLightingShader.inc" "${_modern}/RemasteredSceneD3D12.inc" "${_modern}/FGEffectGuides.cpp"
    COMMENT "Compiling HLSL to SPIR-V" VERBATIM)
add_custom_target(hw_vulkan_shaders DEPENDS ${HW_VULKAN_HEADERS})
file(READ "${_modern}/ShipReflection.hlsli" HW_SHIP_REFLECTION_SOURCE)
configure_file(src/Modern/ShipReflectionShader.inc.in "${HW_GENERATED_DIR}/Modern/ShipReflectionShader.inc" @ONLY)

# --- Engine ----------------------------------------------------------------
file(GLOB HW_GAME_SOURCES CONFIGURE_DEPENDS "${HW_SOURCE_DIR}/src/Game/*.c")
list(REMOVE_ITEM HW_GAME_SOURCES "${HW_SOURCE_DIR}/src/Game/ModernDustCloud.c")
file(GLOB HW_SDL_SOURCES CONFIGURE_DEPENDS "${HW_SOURCE_DIR}/src/SDL/*.c")
file(GLOB HW_SHIP_SOURCES CONFIGURE_DEPENDS "${HW_SOURCE_DIR}/src/Ships/*.c")
set(HW_ENGINE_CXX)
foreach(_name BadgeLibrary MissionLoadProgress RemasteredPresentationEvents RemasteredWeaponPresentation
        RemasteredSoundBank RemasteredFxGraph RemasteredFxPlayback RemasteredFxResources RemasteredSoundPlayback
        RemasteredShipHod RemasteredShipMad RemasteredSubsystem RemasteredVisualAsset RemasteredVisualPackage
        OpenHWArchive OpenHWMods CataclysmData CataclysmMission01 CataclysmMission02 ShipAuthoringObj
        WindowsStartupProgress)
    list(APPEND HW_ENGINE_CXX "${_modern}/${_name}.cpp")
endforeach()
set(HW_RENDERER_SOURCES
    "${_modern}/ModernGraphics.cpp"
    "${_modern}/LegacyD3D12GL.cpp"
    "${_modern}/ModernRaytracing.cpp"
    "${_modern}/SamplerFeedbackTexture.cpp"
    "${_modern}/FGEffectGuides.cpp"
    "${_modern}/FGZoomCapture.cpp"
    "${HW_LINUX_DIR}/Direct3DStubs.cpp"
    "${directx_headers_SOURCE_DIR}/src/dxguids.cpp")
file(GLOB HW_LINUX_SOURCES CONFIGURE_DEPENDS "${HW_LINUX_DIR}/*.c" "${HW_LINUX_DIR}/*.cpp")
list(REMOVE_ITEM HW_LINUX_SOURCES "${HW_LINUX_DIR}/Direct3DStubs.cpp")

add_library(hw_meshoptimizer STATIC
    "${HW_SOURCE_DIR}/src/ThirdParty/meshoptimizer/src/simplifier.cpp"
    "${HW_SOURCE_DIR}/src/ThirdParty/meshoptimizer/src/indexgenerator.cpp"
    "${HW_SOURCE_DIR}/src/ThirdParty/meshoptimizer/src/allocator.cpp")
target_compile_features(hw_meshoptimizer PUBLIC cxx_std_17)

# Multiplayer compatibility identity, the same recipe as the Windows build.
file(GLOB_RECURSE OH_ID_SOURCES CONFIGURE_DEPENDS RELATIVE "${HW_SOURCE_DIR}"
    "${HW_SOURCE_DIR}/src/Game/*.[ch]" "${HW_SOURCE_DIR}/src/Game/*.inc"
    "${HW_SOURCE_DIR}/src/Ships/*.[ch]" "${HW_SOURCE_DIR}/src/Ships/*.inc"
    "${HW_SOURCE_DIR}/src/SDL/*.[ch]" "${HW_SOURCE_DIR}/src/SDL/*.inc"
    "${HW_SOURCE_DIR}/src/Modern/*.[ch]" "${HW_SOURCE_DIR}/src/Modern/*.cpp" "${HW_SOURCE_DIR}/src/Modern/*.inc"
    "${HW_SOURCE_DIR}/src/Network/*.[ch]" "${HW_SOURCE_DIR}/src/Network/*.cpp"
    "${HW_SOURCE_DIR}/src/ThirdParty/musl-math/*.[ch]")
list(SORT OH_ID_SOURCES)
set(OH_ID_TEXT "OpenHW dedicated protocol 1\n")
foreach(OH_ID_SOURCE IN LISTS OH_ID_SOURCES)
    file(SHA256 "${HW_SOURCE_DIR}/${OH_ID_SOURCE}" OH_FILE_HASH)
    string(APPEND OH_ID_TEXT "${OH_ID_SOURCE}:${OH_FILE_HASH}\n")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${HW_SOURCE_DIR}/${OH_ID_SOURCE}")
endforeach()
string(SHA256 OH_ID_HASH "${OH_ID_TEXT}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/server-fingerprint.txt" "${OH_ID_HASH}\n")
file(GENERATE OUTPUT "${HW_GENERATED_DIR}/Game/OnlineBuild.h" CONTENT "#define OH_BUILD_FINGERPRINT \"${OH_ID_HASH}\"\n")

add_library(hw_engine_options INTERFACE)
target_include_directories(hw_engine_options INTERFACE
    "${HW_SOURCE_DIR}/src/Network" "${HW_SOURCE_DIR}/src/Game" "${HW_SOURCE_DIR}/src/SDL"
    "${HW_SOURCE_DIR}/src/Ships" "${HW_SOURCE_DIR}/src/Missions/SinglePlayer"
    "${HW_SOURCE_DIR}/src/Missions/Tutorials" "${HW_SOURCE_DIR}/src/ThirdParty/CRC"
    "${HW_SOURCE_DIR}/src/ThirdParty/LZSS" "${HW_SOURCE_DIR}/src/ThirdParty/Titan"
    "${HW_SOURCE_DIR}/src/ThirdParty/stb" "${_modern}" "${HW_LINUX_DIR}"
    "${HW_GENERATED_DIR}/Modern" "${HW_GENERATED_DIR}/Game" "${HW_GENERATED_DIR}/Missions"
    "${HW_GENERATED_DIR}/Vulkan")
target_compile_definitions(hw_engine_options INTERFACE
    HW_LINUX SDL_MAIN_HANDLED HW_GAME_HOMEWORLD GENERIC_ETGCALLFUNCTION
    _X86_64 _X86_64_FIX_ME _LINUX_FIX_ME _GNU_SOURCE
    HW_MODERN_FORCE_LOD0 HW_MODERN_DISABLE_NLIPS HW_MODERN_INFINITE_DRAW_DISTANCE
    # The shared draw recorder and presenter keep their historical names. On
    # Linux they feed the native Vulkan renderer exclusively.
    HW_ENABLE_D3D12_BACKEND HW_ENABLE_D3D12_NATIVE_RASTER HW_ENABLE_VULKAN
    HW_ENABLE_DIAGNOSTICS=$<BOOL:${HW_ENABLE_DIAGNOSTICS}>
    HW_ENABLE_LIVE_MAP_AUTHORING=$<BOOL:${HW_ENABLE_LIVE_MAP_AUTHORING}>
    $<IF:$<CONFIG:Debug>,HW_BUILD_FOR_DEBUGGING,HW_BUILD_FOR_DISTRIBUTION>)
target_compile_features(hw_engine_options INTERFACE c_std_11 cxx_std_17)
target_compile_definitions(hw_engine_options INTERFACE $<$<COMPILE_LANGUAGE:C>:_stricmp=strcasecmp;_strnicmp=strncasecmp;strtok_s=strtok_r>)
# The 1999 C sources rely on implicit pointer conversions that GCC 14+ rejects,
# on type punning and on plain char being signed. Missing declarations stay
# errors: they would truncate returned pointers.
target_compile_options(hw_engine_options INTERFACE
    -fno-strict-aliasing -fwrapv -fsigned-char -ffp-contract=off
    $<$<COMPILE_LANGUAGE:C>:-Wno-int-conversion;-Wno-incompatible-pointer-types;-Werror=implicit-function-declaration>)
if(HW_ENABLE_ASAN)
    target_compile_options(hw_engine_options INTERFACE -fsanitize=address -fno-omit-frame-pointer)
    target_link_options(hw_engine_options INTERFACE -fsanitize=address)
endif()
target_link_libraries(hw_engine_options INTERFACE SDL2::SDL2 volk SPIRV-Headers::SPIRV-Headers
    hw_meshoptimizer hw_directxtex Threads::Threads m ${CMAKE_DL_LIBS})

add_library(hw_renderer OBJECT ${HW_RENDERER_SOURCES})
target_compile_options(hw_renderer PRIVATE -include windows.h -w)
target_link_libraries(hw_renderer PUBLIC hw_engine_options)
add_dependencies(hw_renderer hw_vulkan_shaders)

add_executable(homeworld
    "${HW_SOURCE_DIR}/src/Network/DedicatedServer.c" "${HW_SOURCE_DIR}/src/Network/MatchRules.c"
    "${HW_SOURCE_DIR}/src/Network/CommandValidation.c" "${HW_SOURCE_DIR}/src/Network/OnlineSocket.cpp"
    "${HW_SOURCE_DIR}/src/Network/OnlineGame.c"
    ${HW_GAME_SOURCES} ${HW_SDL_SOURCES} ${HW_SHIP_SOURCES}
    "${HW_SOURCE_DIR}/src/ThirdParty/CRC/CRC32.c" "${HW_SOURCE_DIR}/src/ThirdParty/LZSS/BitIO.c"
    "${HW_SOURCE_DIR}/src/ThirdParty/LZSS/LZSS.c"
    ${HW_ENGINE_CXX} ${HW_LINUX_SOURCES} ${HW_MISSION_SOURCES} "${HW_WRAPPED_FUNCTIONS}")
set_target_properties(homeworld PROPERTIES OUTPUT_NAME openhw)
target_include_directories(homeworld PRIVATE "${stb_truetype_SOURCE_DIR}")
# Every participant of an online match must compute the same results, so the
# game uses its own math and sorting on all platforms. See Deterministic.h.
file(GLOB HW_MATH_SOURCES CONFIGURE_DEPENDS "${HW_SOURCE_DIR}/src/ThirdParty/musl-math/*.c")
add_library(hw_math STATIC ${HW_MATH_SOURCES})
set_target_properties(hw_math PROPERTIES C_STANDARD 11)
target_compile_options(hw_math PRIVATE -ffp-contract=off -fno-fast-math -w)
target_compile_options(homeworld PRIVATE
    "$<$<COMPILE_LANGUAGE:C>:SHELL:-include ${HW_SOURCE_DIR}/src/Game/Deterministic.h>")
target_link_libraries(homeworld PRIVATE hw_math hw_renderer OpenSSL::SSL OpenSSL::Crypto)
target_link_options(homeworld PRIVATE -rdynamic)
# Presentation assets are resolved beside the executable.
foreach(_assets UI Missions Planets Cursors Asteroids R1)
    add_custom_command(TARGET homeworld POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "${HW_SOURCE_DIR}/assets/${_assets}"
            "$<TARGET_FILE_DIR:homeworld>/Data/${_assets}" VERBATIM)
endforeach()

# GPU check of the renderer on synthetic scenes; needs no game data.
# Synthetic renderer checks: the smoke test and the point benchmark.
foreach(_tool vulkan_renderer_smoke vulkan_raster_benchmark)
    add_executable(${_tool} EXCLUDE_FROM_ALL
        "${HW_SOURCE_DIR}/tools/${_tool}.cpp"
        "${_modern}/WindowsStartupProgress.cpp"
        "${HW_LINUX_DIR}/Win32.cpp" "${HW_LINUX_DIR}/Direct3DStubs.cpp"
        "${directx_headers_SOURCE_DIR}/src/dxguids.cpp")
    target_compile_options(${_tool} PRIVATE -include windows.h -w)
    target_link_libraries(${_tool} PRIVATE hw_engine_options)
    add_dependencies(${_tool} hw_vulkan_shaders)
endforeach()
