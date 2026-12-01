cmake_minimum_required(VERSION 3.24)
project(OpenEMEditor VERSION 0.2.1 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()
# Static runtime on Windows: the editor runs without the Visual C++ redistributable
if(MSVC)
    if(NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_compile_options(/utf-8 /W3)
endif()
enable_testing()

# File formats of the original game (no UI): images, palettes, names, team tables, goal scenes, sounds
add_library(em_formats STATIC
    src/formats/binary.cpp
    src/formats/db.cpp
    src/formats/teamdata.cpp
    src/formats/tore.cpp
    src/formats/vga.cpp
    src/formats/voc.cpp)
target_include_directories(em_formats PUBLIC src)

# Document logic of the editor (no UI, built and tested everywhere)
add_library(em_editor_lib STATIC
    src/editor/pixel_editor.cpp
    src/editor/palette_doc.cpp
    src/editor/team_doc.cpp
    src/editor/map_doc.cpp
    src/editor/scene_doc.cpp
    src/editor/sound_doc.cpp
    src/editor/modpack.cpp)
target_link_libraries(em_editor_lib PUBLIC em_formats)

# EddiS2000 core: game detection and safe writing, shared by all game modules
add_library(eddi_core STATIC src/core/leagues.cpp src/core/game_module.cpp src/core/safe_write.cpp)
target_include_directories(eddi_core PUBLIC src)
add_executable(eddi_core_tests tests/core_tests.cpp)
target_link_libraries(eddi_core_tests PRIVATE eddi_core)
add_test(NAME eddi_core COMMAND eddi_core_tests)

# BMH module: M3D.MAN database (clubs, players)
add_library(eddi_bmh STATIC src/formats/m3d.cpp src/formats/fbm.cpp src/editor/player_fields.cpp src/editor/bmh_db_doc.cpp src/editor/bmh_save_doc.cpp src/formats/bmh_vga.cpp src/editor/bmh_assets.cpp src/editor/bmh_desktop_doc.cpp src/editor/bmh_desk_preview.cpp src/editor/bmh_crest_doc.cpp src/editor/font_doc.cpp src/editor/bmh_text_doc.cpp src/editor/text_hints.cpp src/editor/bm98_db_doc.cpp src/editor/bm98_save_doc.cpp src/editor/bm98_wav_doc.cpp src/editor/bm98_pcx_doc.cpp src/editor/bm98_all_doc.cpp src/editor/bm98_crest_doc.cpp src/editor/bm98_records_doc.cpp src/editor/bm98_ptr_doc.cpp src/editor/bm98_formation_doc.cpp src/editor/bm98_gfx_doc.cpp src/formats/bm98_m3d.cpp src/formats/bm98_allf.cpp src/formats/bm98_crestgen.cpp src/formats/bmp_man.cpp src/formats/bmp_pic.cpp src/editor/bmp_docs.cpp src/editor/bmp_pic_doc.cpp src/editor/bmp_font_doc.cpp src/formats/bmp_exe.cpp src/formats/bmp_cmf.cpp src/editor/bmp_sound_doc.cpp src/editor/bmp_scene_doc.cpp src/formats/bmp_tore.cpp src/formats/bm98_font.cpp src/editor/bm98_font_doc.cpp src/formats/bmh_le.cpp src/formats/bmh_font.cpp)
target_link_libraries(eddi_bmh PUBLIC em_formats eddi_core)
add_executable(bmh_db_tests tests/bmh_db_tests.cpp)
target_link_libraries(bmh_db_tests PRIVATE eddi_bmh)
add_executable(bmh_save_tests tests/bmh_save_tests.cpp)
target_link_libraries(bmh_save_tests PRIVATE eddi_bmh)
add_executable(bmh_save_dump tests/bmh_save_dump.cpp)
target_link_libraries(bmh_save_dump PRIVATE eddi_bmh)
add_executable(bmh_desktop_tests tests/bmh_desktop_tests.cpp)
target_link_libraries(bmh_desktop_tests PRIVATE eddi_bmh)
add_executable(bmh_crest_tests tests/bmh_crest_tests.cpp)
target_link_libraries(bmh_crest_tests PRIVATE eddi_bmh)
add_executable(font_tests tests/font_tests.cpp)
target_link_libraries(font_tests PRIVATE eddi_bmh)
add_executable(bmh_text_tests tests/bmh_text_tests.cpp)
target_link_libraries(bmh_text_tests PRIVATE eddi_bmh)
add_executable(fltd_tests tests/fltd_tests.cpp)
target_link_libraries(fltd_tests PRIVATE eddi_bmh eddi_core)
add_test(NAME leagues COMMAND fltd_tests)
add_executable(allf_tests tests/allf_tests.cpp)
target_link_libraries(allf_tests PRIVATE eddi_bmh)
add_executable(bmp_tests tests/bmp_tests.cpp)
target_link_libraries(bmp_tests PRIVATE eddi_bmh)
add_executable(bm98_save_tests tests/bm98_save_tests.cpp)
target_link_libraries(bm98_save_tests PRIVATE eddi_bmh)
add_executable(bm98_crests tools/bm98_crests.cpp src/editor/svg_util.cpp src/editor/wic_util.cpp)
target_link_libraries(bm98_crests PRIVATE eddi_bmh)
add_executable(bm98_crest_tests tests/bm98_crest_tests.cpp)
target_link_libraries(bm98_crest_tests PRIVATE eddi_bmh)
add_executable(bm98_extra_tests tests/bm98_extra_tests.cpp)
target_link_libraries(bm98_extra_tests PRIVATE eddi_bmh)
add_executable(bm98_tests tests/bm98_tests.cpp)
target_link_libraries(bm98_tests PRIVATE eddi_bmh)
add_executable(bmh_assets_tests tests/bmh_assets_tests.cpp)
target_link_libraries(bmh_assets_tests PRIVATE eddi_bmh)
if(IS_DIRECTORY "${BMH_DATA}")
    add_test(NAME bmh_db_original COMMAND bmh_db_tests "${BMH_DATA}")
    add_test(NAME bmh_desktop_original COMMAND bmh_desktop_tests "${BMH_DATA}" "${BMH_DATA}/AUTOSAVE.FBM")
    add_test(NAME bmh_crest_original COMMAND bmh_crest_tests "${BMH_DATA}")
    add_test(NAME font_bmh COMMAND font_tests "${BMH_DATA}")
    add_test(NAME bmh_text_original COMMAND bmh_text_tests "${BMH_DATA}")
    add_test(NAME bmh_assets_original COMMAND bmh_assets_tests "${BMH_DATA}")
    file(GLOB BMH_SAVES "${BMH_DATA}/*.FBM")
    if(BMH_SAVES)
        add_test(NAME bmh_save_original COMMAND bmh_save_tests ${BMH_SAVES})
    endif()
endif()

add_executable(em_editor_tests tests/editor_tests.cpp)
target_link_libraries(em_editor_tests PRIVATE em_editor_lib)
target_compile_definitions(em_editor_tests PRIVATE EM_TEST_DATA="${CMAKE_SOURCE_DIR}/tests/data")
add_executable(em_format_tests tests/format_tests.cpp)
target_link_libraries(em_format_tests PRIVATE em_formats)
# Pass the folder of the original game: cmake -S . -B build -DEM_DATA="<folder with EM.EXE>"
if(IS_DIRECTORY "${FLTD_DATA}")
    add_test(NAME fltd_original COMMAND fltd_tests "${FLTD_DATA}")
endif()
if(IS_DIRECTORY "${BMP_DATA}")
    add_test(NAME bmp_original COMMAND bmp_tests "${BMP_DATA}")
endif()
if(EXISTS "${BM98_SAVE}")
    add_test(NAME bm98_save_original COMMAND bm98_save_tests "${BM98_SAVE}")
endif()
if(IS_DIRECTORY "${BM98_DATA}")
    add_test(NAME allf_original COMMAND allf_tests "${BM98_DATA}")
    add_test(NAME bm98_original COMMAND bm98_tests "${BM98_DATA}")
    add_test(NAME bm98_crest COMMAND bm98_crest_tests "${BM98_DATA}")
    add_test(NAME bm98_extra COMMAND bm98_extra_tests "${BM98_DATA}" "${BM98_SAVE}")
endif()
if(IS_DIRECTORY "${EM_DATA}")
    add_test(NAME font_em COMMAND font_tests "" "${EM_DATA}")
    add_test(NAME editor_original COMMAND em_editor_tests "${EM_DATA}")
    add_test(NAME formats_original COMMAND em_format_tests "${EM_DATA}")
endif()

# Windows front end: native Win32 with Common Controls 6. eddis2000.exe also contains the former em_editor
# (win_main.cpp with wWinMain renamed), so there is no separate em_editor target any more.
if(WIN32)
    add_executable(eddis2000 WIN32 src/editor/eddi_main.cpp src/editor/eddi_assets.cpp src/editor/eddi_savepages.cpp src/editor/eddi_desktop.cpp src/editor/eddi_crest.cpp src/editor/eddi_fonts.cpp src/editor/eddi_texts.cpp src/editor/eddi_bm98.cpp src/editor/eddi_bmp.cpp src/editor/ui_shell.cpp src/editor/wic_util.cpp src/editor/svg_util.cpp src/editor/eddi_crest_wizard.cpp src/editor/eddi_bm98_extra.cpp src/editor/win_main.cpp src/editor/em_editor.manifest)
    target_compile_definitions(eddis2000 PRIVATE UNICODE _UNICODE)
    # The Eishockey Manager pages live in win_main.cpp; its entry point is renamed and called by eddi_main.cpp
    set_source_files_properties(src/editor/win_main.cpp PROPERTIES COMPILE_DEFINITIONS "wWinMain=em_editor_main")
    target_link_libraries(eddis2000 PRIVATE eddi_bmh em_editor_lib)
    install(TARGETS eddis2000 RUNTIME DESTINATION .)
endif()
install(FILES README.md LICENSE DESTINATION .)
install(DIRECTORY docs DESTINATION .)
