# Crimson Skies: High Road to Revenge (original Xbox), statically recompiled

cmake_minimum_required(VERSION 3.25)
project(game LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# the SDK: sdk/ here, two folders up inside the SDK's templates, a checkout beside this repository, else downloaded
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/sdk/cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/sdk)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../..)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../XboxXBE-Recomp/cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../XboxXBE-Recomp)
else()
    # (review 2026-11-28) no download of an unpinned SDK: this project's sdk/ carries the patches it needs
    message(FATAL_ERROR "The SDK folder (sdk/) is missing: it comes with this repository. Download the repository again.")
endif()
include(${SDK}/cmake/XbeRecomp.cmake)

file(GLOB XBE_HOST_SOURCES CONFIGURE_DEPENDS src/*/*.cpp)
list(FILTER XBE_HOST_SOURCES EXCLUDE REGEX "/src/game[^/]*/")  # src/game, src/game_us: one image each

# ncnn (Tencent, BSD-3) for the upscaler built into the game (src/common/live_infer.cpp): its Windows release in
# deps/ncnn (not in git); without it that file is left out and the program beside the exe does the upscaling
# (Windows on ARM: ncnn's own arm64 build from the same release)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "ARM64|aarch64")
    set(NCNN_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/deps/ncnn/ncnn-20261020-windows-vs2022-shared/arm64)
else()
    set(NCNN_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/deps/ncnn/ncnn-20261020-windows-vs2022-shared/x64)
endif()
# not there yet: fetched once from ncnn's official GitHub release (Shagg 2026-11-06: nothing that can't go on GitHub;
# the project carries no third-party binaries). CS_NO_NCNN_DOWNLOAD=ON builds without it.
if(WIN32 AND NOT CS_NO_NCNN_DOWNLOAD AND NOT EXISTS ${NCNN_ROOT}/lib/cmake/ncnn/ncnnConfig.cmake)
    set(NCNN_ZIP ${CMAKE_CURRENT_SOURCE_DIR}/deps/ncnn/ncnn.zip)
    message(STATUS "Downloading ncnn 20261020 (official GitHub release)")
    file(DOWNLOAD https://github.com/Tencent/ncnn/releases/download/20261020/ncnn-20261020-windows-vs2022-shared.zip
         ${NCNN_ZIP} STATUS NCNN_DL TLS_VERIFY ON
         EXPECTED_HASH SHA256=7f39107af5ee4c1e657b8fd01e8b3cad6c0ab7fdbb0713532f01937134285b3d)  # the published file only
    list(GET NCNN_DL 0 NCNN_DL_CODE)
    if(NCNN_DL_CODE EQUAL 0)
        file(ARCHIVE_EXTRACT INPUT ${NCNN_ZIP} DESTINATION ${CMAKE_CURRENT_SOURCE_DIR}/deps/ncnn)
    else()
        message(WARNING "ncnn could not be downloaded (${NCNN_DL}); building without the built-in upscaler")
    endif()
endif()
if(EXISTS ${NCNN_ROOT}/lib/cmake/ncnn/ncnnConfig.cmake)
    find_package(ncnn CONFIG REQUIRED PATHS ${NCNN_ROOT}/lib/cmake/ncnn NO_DEFAULT_PATH)
    set(GAME_NCNN ON)
else()
    list(FILTER XBE_HOST_SOURCES EXCLUDE REGEX "/live_infer\\.cpp$")
    set(GAME_NCNN OFF)
endif()

# miniupnpc (BSD-3) for opening the game's ports on the player's router (src/common/upnp.cpp, online plan step 2):
# its source fetched from the official GitHub at a fixed release and built in. CS_NO_UPNP=ON builds without it.
if(NOT CS_NO_UPNP)
    include(FetchContent)
    set(UPNPC_BUILD_STATIC ON CACHE BOOL "" FORCE)
    set(UPNPC_BUILD_SHARED OFF CACHE BOOL "" FORCE)
    set(UPNPC_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(UPNPC_BUILD_SAMPLE OFF CACHE BOOL "" FORCE)
    set(UPNPC_NO_INSTALL ON CACHE BOOL "" FORCE)
    FetchContent_Declare(miniupnpc GIT_REPOSITORY https://github.com/miniupnp/miniupnp.git GIT_TAG miniupnpc_2_3_3
                         SOURCE_SUBDIR miniupnpc)
    FetchContent_MakeAvailable(miniupnpc)
    set(GAME_UPNP ON)
else()
    list(FILTER XBE_HOST_SOURCES EXCLUDE REGEX "/upnp\\.cpp$")
    set(GAME_UPNP OFF)
endif()

# the in-game menu's fonts (sdk/runtime/app/menu_look.cpp, patch 0032; chosen to match the game's own menus): free
# SIL Open Font Licence files from Google Fonts' official GitHub, checked against their SHA-256 and put in fonts\
# beside the exes (never committed). Missing (offline): the menu uses its plain font. Each: path|name|SHA-256.
set(CS_FONTS
    "racingsansone/RacingSansOne-Regular.ttf|RacingSansOne-Regular.ttf|8b5cada83e3e4692f624f1b583a069b34e457e07a4210ceddbb1133b3383673e"
    "archivoblack/ArchivoBlack-Regular.ttf|ArchivoBlack-Regular.ttf|dd9a89a019b4849f66ab75455fe7bdf931311042cbb0f0f97acc061539703180"
    "arimo/Arimo%5Bwght%5D.ttf|Arimo-Regular.ttf|e43898b143ec826ac8cb4034816458a7047fbe0836558de2a1f8c6223ae3e0ca"
    "sairacondensed/SairaCondensed-SemiBold.ttf|SairaCondensed-SemiBold.ttf|30f8ed4d078211003a9715c80c51ce031bab5c9a17e8771182e4c4599205634b")
foreach(font IN LISTS CS_FONTS)
    string(REPLACE "|" ";" font "${font}")
    list(GET font 0 path)
    list(GET font 1 name)
    list(GET font 2 sum)
    set(dest ${CMAKE_BINARY_DIR}/fonts/${name})
    if(NOT EXISTS ${dest})
        # downloaded beside, kept only if its SHA-256 is the one above (a changed file is left as .download, unused)
        file(DOWNLOAD https://raw.githubusercontent.com/google/fonts/cc39c4c2c304bc368c9b7c311ea2bcc6013299fe/ofl/${path} ${dest}.download STATUS st TLS_VERIFY ON)
        list(GET st 0 code)
        set(got "")
        if(code EQUAL 0)
            file(SHA256 ${dest}.download got)
        endif()
        if(code EQUAL 0 AND got STREQUAL sum)
            file(RENAME ${dest}.download ${dest})
        else()
            message(WARNING "menu font ${name} not downloaded or not the expected file; the in-game menu uses its plain font")
        endif()
    endif()
endforeach()

# partitions as xbe_symbols wrote them into config/game.toml
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS config/game.toml)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/config/game.toml)
    file(STRINGS config/game.toml GAME_PARTITIONS REGEX "^partitions *=")
    string(REGEX MATCH "[0-9]+" GAME_PARTITIONS "${GAME_PARTITIONS}")
endif()
# no config yet: build.bat writes it with xbe_symbols, the change reconfigures
if(NOT GAME_PARTITIONS)
    set(GAME_PARTITIONS 8)
endif()

# target name = GAME_EXE in build.bat, xbe = GAME_XBE
add_xbe_image(CrimsonSkies default.xbe game.toml ${GAME_PARTITIONS} game)

# the US disc (version 1): its own recompiled image, config/game_us.toml, src/game_us; the rest is shared
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/games/xbox-us/crimson-skies/default.xbe AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/config/game_us.toml)
    # (to-do 2026-12-03) the US image's own partition count, from its own config (it was the Japanese one's)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS config/game_us.toml)
    file(STRINGS config/game_us.toml GAME_US_PARTITIONS REGEX "^partitions *=")
    string(REGEX MATCH "[0-9]+" GAME_US_PARTITIONS "${GAME_US_PARTITIONS}")
    if(NOT GAME_US_PARTITIONS)
        set(GAME_US_PARTITIONS ${GAME_PARTITIONS})
    endif()
    add_xbe_image(CrimsonSkiesUS ../games/xbox-us/crimson-skies/default.xbe game_us.toml ${GAME_US_PARTITIONS} game_us)
    target_compile_definitions(CrimsonSkiesUS PRIVATE CS_US=1)
endif()

# the built-in upscaler's runtime
if(GAME_NCNN)
    foreach(t CrimsonSkies CrimsonSkiesUS)
        if(TARGET ${t})
            target_link_libraries(${t} PRIVATE ncnn delayimp)
            # job 200: loaded only when the live upscaler first runs (live_infer.cpp), so the game starts without it
            target_link_options(${t} PRIVATE "LINKER:/DELAYLOAD:ncnn.dll")
            # job 178: ncnn's own include folder is include/ncnn; <ncnn/net.h> needs the one above it
            target_include_directories(${t} SYSTEM PRIVATE ${NCNN_ROOT}/include)
            # its DLL beside the exe, and the list of HUD and menu pictures the upscaler takes (hashes only)
            add_custom_command(TARGET ${t} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different ${NCNN_ROOT}/bin/ncnn.dll $<TARGET_FILE_DIR:${t}>
                COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:${t}>/realesrgan
                COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_CURRENT_SOURCE_DIR}/config/live_list.txt $<TARGET_FILE_DIR:${t}>/realesrgan/live_list.txt)
        endif()
    endforeach()
endif()

# the router port opener's library (src/common/upnp.cpp)
if(GAME_UPNP)
    foreach(t CrimsonSkies CrimsonSkiesUS)
        if(TARGET ${t})
            target_link_libraries(${t} PRIVATE libminiupnpc-static)
            target_compile_definitions(${t} PRIVATE CS_UPNP=1)  # game_info.cpp: the setting and its start-up call
        endif()
    endforeach()
endif()

# FSR (AMD) and DLSS (NVIDIA) for the Upscaler setting: their signed DLLs, fetched once from AMD's and NVIDIA's own
# GitHub releases into deps/upscalers (not in git), the zip and each DLL checked against its SHA-256, and put beside the
# exe (job 234 found these exact files there). The project carries no third-party binaries (Shagg 2026-11-06); the
# release ships them under AMD's and NVIDIA's licences (licenses/). About 390 MB to download, once.
# CS_NO_UPSCALER_DOWNLOAD=ON builds without them: the game then has no FSR or DLSS.
set(UPS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/deps/upscalers)
set(UPS_DLLS "")
function(cs_upscaler_package name url zip_sha256)
    # ARGN: entries "file|its path in the zip|its sha256"
    set(missing "")
    foreach(e ${ARGN})
        string(REPLACE "|" ";" p "${e}")
        list(GET p 0 f)
        list(GET p 1 inzip)
        list(GET p 2 h)
        set(ok OFF)
        if(EXISTS ${UPS_DIR}/${f})
            file(SHA256 ${UPS_DIR}/${f} have)
            if(have STREQUAL h)
                set(ok ON)
            endif()
        endif()
        if(NOT ok)
            list(APPEND missing "${e}")
        endif()
    endforeach()
    if(missing)
        set(zip ${UPS_DIR}/${name}.zip)
        if(EXISTS ${zip})
            file(SHA256 ${zip} zh)
            if(NOT zh STREQUAL zip_sha256)
                file(RENAME ${zip} ${zip}.not-the-release)
            endif()
        endif()
        if(NOT EXISTS ${zip})
            message(STATUS "Downloading ${name} (official GitHub release, once)")
            file(DOWNLOAD ${url} ${zip}.part STATUS st TLS_VERIFY ON)
            list(GET st 0 code)
            if(code EQUAL 0)
                file(SHA256 ${zip}.part zh)
                if(zh STREQUAL zip_sha256)
                    file(RENAME ${zip}.part ${zip})
                else()
                    message(WARNING "${name}: the download isn't the published file (its checksum differs); building without it")
                endif()
            else()
                message(WARNING "${name} could not be downloaded (${st}); building without it")
            endif()
        endif()
        if(EXISTS ${zip})
            set(paths "")
            foreach(e ${missing})
                string(REPLACE "|" ";" p "${e}")
                list(GET p 1 inzip)
                list(APPEND paths "${inzip}")
            endforeach()
            file(ARCHIVE_EXTRACT INPUT ${zip} DESTINATION ${UPS_DIR}/${name} PATTERNS ${paths})
            foreach(e ${missing})
                string(REPLACE "|" ";" p "${e}")
                list(GET p 0 f)
                list(GET p 1 inzip)
                list(GET p 2 h)
                if(EXISTS ${UPS_DIR}/${name}/${inzip})
                    file(SHA256 ${UPS_DIR}/${name}/${inzip} have)
                    if(have STREQUAL h)
                        file(COPY_FILE ${UPS_DIR}/${name}/${inzip} ${UPS_DIR}/${f})
                    else()
                        message(WARNING "${f} in ${name} isn't the expected file; left out")
                    endif()
                endif()
            endforeach()
        endif()
    endif()
    set(found ${UPS_DLLS})
    foreach(e ${ARGN})
        string(REPLACE "|" ";" p "${e}")
        list(GET p 0 f)
        list(GET p 2 h)
        if(EXISTS ${UPS_DIR}/${f})
            file(SHA256 ${UPS_DIR}/${f} have)
            if(have STREQUAL h)
                list(APPEND found ${UPS_DIR}/${f})
            endif()
        endif()
    endforeach()
    set(UPS_DLLS ${found} PARENT_SCOPE)
endfunction()
if(WIN32 AND NOT CS_NO_UPSCALER_DOWNLOAD)
    file(MAKE_DIRECTORY ${UPS_DIR})
    cs_upscaler_package(fsr-sdk-2.3.0
        https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases/download/v2.3.0/FidelityFX-Samples-v2.3.0-prebuilt.zip
        f90890b9323bb2f4f2404ac4cdc9395e8495ecdac6f7aa0bcdf1ad1848422273
        "amd_fidelityfx_loader_dx12.dll|Samples/Denoisers/FidelityFX_Denoiser/dx12/x64/Release/amd_fidelityfx_loader_dx12.dll|e2d85aa05a9bd9ed8b38935fdf5199372cca6f74c12015143bb6f945ee1608aa"
        "amd_fidelityfx_upscaler_dx12.dll|Samples/Denoisers/FidelityFX_Denoiser/dx12/x64/Release/amd_fidelityfx_upscaler_dx12.dll|d0dcccc74a43c44ba435b7a369b456e0970d8a4464e4bd683119b374f2c9fb46"
        "amd_fidelityfx_framegeneration_dx12.dll|Samples/Upscalers/FidelityFX_FSR/dx12/x64/Release/amd_fidelityfx_framegeneration_dx12.dll|02297beedd285e822d3a64f314cf00faf378dcec0edc47ff0c4dd71b3a8c2f18")
    cs_upscaler_package(streamline-2.14.16
        https://github.com/NVIDIA-RTX/Streamline/releases/download/v2.14.16/streamline-sdk-v2.14.16.zip
        32041e51db0cab709a271b72a352281b690c2abbd669a827809401a5dd23956b
        "sl.interposer.dll|bin/x64/sl.interposer.dll|b1d7395aebd7b9722841d64dcf7433680020b6a8e421f851c16d5ba0c2182edf"
        "sl.common.dll|bin/x64/sl.common.dll|38eea3b4209afc455636ea372b5933d65fcc13becec6c84d101dcfc4d8648f75"
        "sl.dlss.dll|bin/x64/sl.dlss.dll|18871eea87c90345da97d8109faa81ea7d5840e8d99b51b55b0e46cfa177f84e"
        "sl.dlss_g.dll|_artifacts/sl.dlss_g/Production_x64/sl.dlss_g.dll|3ed9538df724993bea8a050195a6a78b9c8c8a566d5b05ade477aab3c390e90f"
        "sl.pcl.dll|bin/x64/sl.pcl.dll|5698c38e722318681f215c9fe68e45b9bedd51378acc699d8eee26e961e57770"
        "sl.reflex.dll|bin/x64/sl.reflex.dll|443577e869352436ff7ec8f4d9c90418d3e95368436ce219261e0f4f07a38122"
        "nvngx_dlss.dll|bin/x64/nvngx_dlss.dll|d00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e"
        "nvngx_dlssg.dll|bin/x64/nvngx_dlssg.dll|8d59d49b36410dd6b62fef2503a5871d347415bd85d943fa0848563a95dd50c7")
    list(LENGTH UPS_DLLS n)
    message(STATUS "Upscaler DLLs ready: ${n} of 11")
    foreach(t CrimsonSkies CrimsonSkiesUS)
        if(TARGET ${t} AND UPS_DLLS)
            add_custom_command(TARGET ${t} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different ${UPS_DLLS} $<TARGET_FILE_DIR:${t}>)
        endif()
    endforeach()
endif()

# the live upscaler's list of HUD and menu pictures (hashes only), with or without ncnn: a release needs it
# (make_release.ps1) whether this build has the upscaler or not (review 2026-11-28)
foreach(t CrimsonSkies CrimsonSkiesUS)
    if(TARGET ${t})
        add_custom_command(TARGET ${t} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:${t}>/realesrgan
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_CURRENT_SOURCE_DIR}/config/live_list.txt $<TARGET_FILE_DIR:${t}>/realesrgan/live_list.txt)
    endif()
endforeach()

# the controllers' button pictures (src/common/button_prompts.cpp and the in-game menu, SDK patch 0041): Kenney's Input
# Prompts (CC0), kept in glyphs\ and copied beside the exes
foreach(t CrimsonSkies CrimsonSkiesUS)
    if(TARGET ${t} AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/glyphs)
        add_custom_command(TARGET ${t} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/glyphs $<TARGET_FILE_DIR:${t}>/glyphs)
    endif()
endforeach()

# the new launcher (Shagg 2026-11-29: rebuilt as Athelas and COGBox are, SDL3 + Dear ImGui, in the in-game menu's look):
# tools/launcher; make_release.ps1 ships it as CrimsonSkiesLauncher.exe (tools/launcher/lang: its translations).
if(WIN32)
    # miniz (MIT) for the zips: save backups, reports, mods, the AI upscaler's download; fetched at a fixed release
    # (its own CMakeLists is too old for this CMake: only its sources are used, SOURCE_SUBDIR keeps it out - job 410)
    include(FetchContent)
    FetchContent_Declare(miniz GIT_REPOSITORY https://github.com/richgel999/miniz.git GIT_TAG 3.0.2 GIT_SHALLOW TRUE
                         SOURCE_SUBDIR not-built)
    FetchContent_MakeAvailable(miniz)
    file(WRITE ${CMAKE_BINARY_DIR}/miniz_export/miniz_export.h "#pragma once\n#define MINIZ_EXPORT\n")
    add_library(skyroad_miniz STATIC ${miniz_SOURCE_DIR}/miniz.c ${miniz_SOURCE_DIR}/miniz_tdef.c ${miniz_SOURCE_DIR}/miniz_tinfl.c
                ${miniz_SOURCE_DIR}/miniz_zip.c)
    target_include_directories(skyroad_miniz PUBLIC ${miniz_SOURCE_DIR} ${CMAKE_BINARY_DIR}/miniz_export)
    target_compile_definitions(skyroad_miniz PRIVATE _CRT_SECURE_NO_WARNINGS)
    set(LN_DIR ${CMAKE_CURRENT_SOURCE_DIR}/tools/launcher)
    file(GLOB LN_LANGS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tools/launcher/lang/*.txt)
    set(LN_GEN ${CMAKE_BINARY_DIR}/launcher_new/lang_data.h)
    add_custom_command(OUTPUT ${LN_GEN}
        COMMAND ${CMAKE_COMMAND} -DDIR=${CMAKE_CURRENT_SOURCE_DIR}/tools/launcher/lang -DOUT=${LN_GEN} -P ${LN_DIR}/embed_lang.cmake
        DEPENDS ${LN_LANGS} ${LN_DIR}/embed_lang.cmake)
    add_executable(SkyRoadLauncher WIN32 ${LN_DIR}/main.cpp ${LN_DIR}/util.cpp ${LN_DIR}/features.cpp ${SDK}/runtime/app/menu_look.cpp ${LN_GEN}
        ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp ${imgui_SOURCE_DIR}/imgui_tables.cpp
        ${imgui_SOURCE_DIR}/imgui_widgets.cpp ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp)
    target_include_directories(SkyRoadLauncher PRIVATE ${SDK}/runtime ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends
        ${CMAKE_BINARY_DIR}/launcher_new)
    target_compile_definitions(SkyRoadLauncher PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
    # drawn with Direct3D 11: the SDK builds SDL without its renderer (for the game)
    target_link_libraries(SkyRoadLauncher PRIVATE SDL3::SDL3-static skyroad_miniz d3d11 dxgi d3dcompiler winhttp bcrypt ws2_32 ole32 shell32)
endif()
