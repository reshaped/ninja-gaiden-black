cmake_minimum_required(VERSION 3.24)
set(CMAKE_OSX_ARCHITECTURES arm64 CACHE STRING "Mac architecture")
project(ngb_source LANGUAGES C CXX ASM)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin" OR NOT CMAKE_OSX_ARCHITECTURES STREQUAL "arm64")
    message(FATAL_ERROR "The source task test requires arm64 macOS")
endif()

set(Boost_USE_STATIC_LIBS ON)
find_package(Boost CONFIG REQUIRED COMPONENTS context)
# The profile's tables are STRICT.
find_package(SQLite3 3.37 REQUIRED)
if(NOT TARGET SQLite3::SQLite3)
    add_library(SQLite3::SQLite3 ALIAS SQLite::SQLite3)
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
enable_testing()
find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# A later compiler can warn about more. Someone who only wants to play turns
# this off.
set(CMAKE_COMPILE_WARNING_AS_ERROR ON CACHE BOOL "Stop at a warning in the port's own code")
get_filename_component(repo "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)

add_library(ngb_source OBJECT
    ../src/system/task.c
    ../src/system/task.cpp
    ../src/system/task_hold.cpp
    ../src/file/partition_wait.cpp
    platform/fiber.cpp)
target_include_directories(ngb_source PUBLIC platform ../src)
target_include_directories(ngb_source SYSTEM PUBLIC ../sdk/include ../sdk)
target_compile_definitions(ngb_source PUBLIC __stdcall= __fastcall= __forceinline=inline NGB_ARM64)
# The Xbox compiler never assumes that a signed sum fits, and the game's checksums
# and counters wrap.
target_compile_options(ngb_source PUBLIC -fms-extensions -ffp-contract=off
    -fno-strict-aliasing -fwrapv -Wall -Wextra
    -UNDEBUG $<$<CONFIG:Debug>:-O0> $<$<CONFIG:Release>:-O2>)
# Some of the game's code reads a local that nothing has set. The Xbox takes what
# its stack holds, and here that would differ from run to run. A Release build
# reads zero instead. A Debug build reads a NaN, a bad address or a large number,
# so that a test which gets there can fail.
target_compile_options(ngb_source PUBLIC
    -ftrivial-auto-var-init=$<IF:$<CONFIG:Debug>,pattern,zero>)
# An address in the file heap needs more than 32 bits. Refuse the casts that
# would cut one short. src/file/pointer_word.h marks the words the game keeps in
# pointers.
target_compile_options(ngb_source PUBLIC
    -Werror=pointer-to-int-cast -Werror=void-pointer-to-int-cast
    -Werror=int-to-pointer-cast -Werror=int-to-void-pointer-cast
    -Werror=return-stack-address)
target_link_libraries(ngb_source PUBLIC Boost::context)

function(ngb_test name)
    add_executable(${name} tests/${name}.cpp)
    target_link_libraries(${name} PRIVATE ngb_source ${ARGN})
    target_link_options(${name} PRIVATE
        "LINKER:-map,${CMAKE_CURRENT_BINARY_DIR}/${name}.map" LINKER:-dead_strip)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 30)
endfunction()

ngb_test(source_task)
add_test(NAME source_task_failure COMMAND source_task --fail-task)
set_tests_properties(source_task_failure PROPERTIES TIMEOUT 30)

# Name the generated headers for Ninja. A stamp may survive a deleted header.
# Each game or SDK source includes only the tables in its own directory.
function(ngb_table_outputs result directory)
    set(outputs)
    foreach(source IN LISTS ARGN)
        get_filename_component(path "${source}" ABSOLUTE)
        file(RELATIVE_PATH relative "${repo}" "${path}")
        string(REGEX MATCH "^[^/]+" root "${relative}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")
        file(STRINGS "${path}" lines REGEX [[^[ 	]*#[ 	]*include[ 	]*"[^"]+[.]inc"]])
        foreach(line IN LISTS lines)
            string(REGEX MATCH [["([^"]+[.]inc)"]] include "${line}")
            list(APPEND outputs "${directory}/${root}/${CMAKE_MATCH_1}")
        endforeach()
    endforeach()
    list(REMOVE_DUPLICATES outputs)
    set("${result}" "${outputs}" PARENT_SCOPE)
endfunction()

# Only synthetic fixtures can use the Xbox build's placeholder initializers.
function(ngb_fixture_tables target source)
    set(out "${CMAKE_CURRENT_BINARY_DIR}/fixture")
    ngb_table_outputs(generated "${out}" "${repo}/${source}")
    add_custom_command(OUTPUT "${out}/${source}.ok" BYPRODUCTS ${generated}
        COMMAND "${Python3_EXECUTABLE}" tools/data.py --stub "${source}" "${out}"
        WORKING_DIRECTORY "${repo}"
        DEPENDS "${repo}/${source}" "${repo}/config/data.txt"
            "${repo}/tools/data.py" "${repo}/tools/config.py" VERBATIM)
    set_property(SOURCE "../${source}" APPEND PROPERTY COMPILE_OPTIONS
        -Wno-missing-field-initializers -Wno-missing-braces)
    target_sources(${target} PRIVATE "${out}/${source}.ok")
    target_include_directories(${target} SYSTEM PRIVATE "${out}/src" "${out}/sdk")
endfunction()

add_library(scene_request OBJECT ../src/scene/list.cpp ../src/scene/scene.c)
target_link_libraries(scene_request PRIVATE ngb_source)
ngb_fixture_tables(scene_request src/scene/list.cpp)
add_library(source_blocks OBJECT
    ../src/file/block_heap.cpp ../src/file/find.cpp ../src/file/load_queue.c)
target_link_libraries(source_blocks PRIVATE ngb_source)
# The recovered code warns about what the Xbox's compiler let pass.
set_target_properties(scene_request source_blocks PROPERTIES COMPILE_WARNING_AS_ERROR OFF)
ngb_test(source_scene_request scene_request source_blocks)
# Flash Step is an addition by the port. The game sees its setting and hooks
# in platform/flash_step_hooks.h. flash_step/numbers.h has all its numbers, and a
# build can try another one for how long he is away.
set(NGB_FLASH_SHOWN_AT "" CACHE STRING "Steps that Flash Step hides the player for")
if(NOT NGB_FLASH_SHOWN_AT STREQUAL "")
    file(GLOB flash_sources flash_step/*.cpp tests/*flash*.cpp tests/disc_events.cpp)
    set_property(SOURCE ${flash_sources} APPEND PROPERTY
        COMPILE_DEFINITIONS "NGB_FLASH_SHOWN_AT=${NGB_FLASH_SHOWN_AT}")
endif()
ngb_test(flash_step_way)
target_sources(flash_step_way PRIVATE flash_step/way.cpp)
target_include_directories(flash_step_way PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(flash_step_way PRIVATE cxx_std_20)
ngb_test(flash_step_cues)
ngb_test(flash_step_voice ngb_sound)
target_sources(flash_step_voice PRIVATE flash_step/voice.cpp)
foreach(name IN ITEMS flash_step_cues flash_step_voice)
    target_sources(${name} PRIVATE flash_step/cues.cpp)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_features(${name} PRIVATE cxx_std_20)
endforeach()
ngb_test(flash_step_strokes)
target_sources(flash_step_strokes PRIVATE flash_step/strokes.cpp frame/frame.cpp)
target_include_directories(flash_step_strokes PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(flash_step_strokes PRIVATE cxx_std_20)
ngb_test(vertex_program)
target_sources(vertex_program PRIVATE platform/vertex_program.cpp)
target_compile_features(vertex_program PRIVATE cxx_std_20)

# The command switch retains callers throughout the world. Keep a positive
# source list so the build fails on new dependencies until they are reviewed.
set(manifest "${CMAKE_CURRENT_SOURCE_DIR}/world.txt")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${manifest}")
file(STRINGS "${manifest}" world_sources)
list(TRANSFORM world_sources PREPEND "${repo}/")
set(placeholders "${CMAKE_CURRENT_BINARY_DIR}/fixture")
# Assigning an address to a short variable needs no cast. Refuse that too in
# every unit that handles file addresses. SHORT_VALUE in src/file/pointer_word.h
# marks the sizes, counts and differences that are meant to be shorter.
# Libraries of their own build these, outside the world's list.
set(address_sources file/block_heap.cpp file/find.cpp scene/list.cpp)
list(TRANSFORM address_sources PREPEND "${repo}/src/")
# This and the split below go by the text of the sources, so read them again after
# an edit.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${world_sources} ${address_sources})
foreach(source IN LISTS world_sources address_sources)
    file(STRINGS "${source}" addresses LIMIT_COUNT 1
        REGEX "FileAddress|file_heap_|loaded_files.*[.]end|map_file_base|[( )]DATA_FILE")
    if(addresses)
        set_property(SOURCE "${source}" APPEND PROPERTY COMPILE_OPTIONS
            -Werror=shorten-64-to-32)
    endif()
endforeach()

# Only units with generated declarations need separate data for synthetic
# and local disc runs. Keep the same code, platform and globals in both.
set(initialized_sources)
set(common_sources)
foreach(source IN LISTS world_sources)
    file(STRINGS "${source}" includes LIMIT_COUNT 1 REGEX "^[ 	]*#[ 	]*include.*[.]inc")
    if(includes)
        list(APPEND initialized_sources "${source}")
    else()
        list(APPEND common_sources "${source}")
    endif()
endforeach()

ngb_table_outputs(generated "${placeholders}" ${initialized_sources})
add_custom_command(OUTPUT "${placeholders}/tables.stamp" BYPRODUCTS ${generated}
    COMMAND "${Python3_EXECUTABLE}" native/tools/fixture_tables.py
        "${placeholders}" "${manifest}"
    WORKING_DIRECTORY "${repo}"
    DEPENDS "${manifest}" ${world_sources} tools/fixture_tables.py
        "${repo}/config/data.txt" "${repo}/tools/data.py" "${repo}/tools/config.py"
    VERBATIM)

function(ngb_world target)
    add_library(${target} OBJECT ${ARGN})
    target_link_libraries(${target} PRIVATE ngb_source)
    set_target_properties(${target} PROPERTIES COMPILE_WARNING_AS_ERROR OFF)
    target_compile_options(${target} PRIVATE
        "SHELL:-include '${CMAKE_CURRENT_SOURCE_DIR}/platform/arm_random.h'"
        "SHELL:-include '${CMAKE_CURRENT_SOURCE_DIR}/platform/arm_clock.h'"
        "SHELL:-include '${CMAKE_CURRENT_SOURCE_DIR}/platform/arm_math.h'"
        -Wno-missing-field-initializers -Wno-missing-braces -Wno-c++11-narrowing)
endfunction()
ngb_world(source_world ${common_sources}
    platform/units.cpp platform/arm_math.cpp platform/arm_save_text.cpp platform/texture.cpp)
ngb_world(fixture_world ${initialized_sources} "${placeholders}/tables.stamp")
target_include_directories(fixture_world SYSTEM PRIVATE
    "${placeholders}/src" "${placeholders}/sdk")
ngb_test(source_scene scene_request source_blocks source_world fixture_world)
target_sources(source_scene PRIVATE platform/device_traps.S platform/device_traps.cpp tests/platform.cpp
    tests/map_scene.cpp tests/scene_read.cpp tests/snapshot.cpp tests/scene_fog.cpp
    tests/pack_bindings.cpp tests/limb_overrun.cpp tests/array_bounds.cpp
    tests/addresses.cpp tests/sparks.cpp tests/swarm.cpp tests/mission_texts.cpp
    tests/stops.cpp tests/arithmetic.cpp tests/unset_values.cpp
    tests/flash_step_areas.cpp flash_step/areas.cpp
    tests/flash_step_picture.cpp flash_step/view.cpp)
target_include_directories(source_scene PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
# Keep fixture code warning-clean. The same recovered headers are diagnosed
# in the original translation units that exercise their inline routines.
target_include_directories(source_scene SYSTEM PRIVATE ../src)

# The voices that a sound chip would play. They know nothing of the game either.
add_library(ngb_sound STATIC sound/ring.cpp sound/clip.cpp sound/reverb.cpp
    sound/output_queue.cpp)
target_include_directories(ngb_sound PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(ngb_sound PUBLIC cxx_std_20)
target_compile_options(ngb_sound PRIVATE -Wall -Wextra -ffp-contract=off)
# The recovered DirectSound library works out what the calls for a buffer mean.
# Its own buffers and its chip are not here, and -dead_strip drops what would
# need them.
set(dsound_names apu.cpp directsound.cpp heap.cpp hrtf.cpp memory.cpp reverb.cpp voice.cpp)
list(TRANSFORM dsound_names PREPEND ../sdk/dsound/ OUTPUT_VARIABLE dsound_sources)
set_property(SOURCE ${dsound_sources} APPEND PROPERTY COMPILE_OPTIONS -Wno-multichar -Wno-unused-parameter
    -include "${CMAKE_CURRENT_SOURCE_DIR}/platform/arm_minmax.h")
set(sound_devices platform/stream_buffer.cpp platform/bank_buffer.cpp
    platform/sound_device.cpp platform/sound_output.cpp)
ngb_world(fixture_sound ${dsound_sources} platform/arm_math.cpp)
foreach(name IN ITEMS directsound hrtf memory reverb voice)
    ngb_fixture_tables(fixture_sound sdk/dsound/${name}.cpp)
endforeach()
foreach(name IN ITEMS stream_buffer bank_buffer)
    ngb_test(${name} fixture_sound ngb_sound)
    target_sources(${name} PRIVATE ${sound_devices})
    target_compile_features(${name} PRIVATE cxx_std_20)
endforeach()
ngb_test(output_queue ngb_sound)
# The 32 startup phases alone check 92 million individual stereo samples.
set_tests_properties(output_queue PROPERTIES TIMEOUT 360)

# These readers own immutable bytes. They have no dependency on game state.
add_library(ngb_content STATIC content/afs.cpp content/directory.cpp
    content/disc.cpp content/texture.cpp content/pack.cpp content/map.cpp content/xbe.cpp content/xpr.cpp content/unit.cpp)
target_include_directories(ngb_content PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(ngb_content PUBLIC cxx_std_20)
target_compile_options(ngb_content PRIVATE -Wall -Wextra -ffp-contract=off)
add_library(source_packs OBJECT platform/pack_bindings.cpp platform/profile.cpp
    platform/model_bindings.cpp platform/motion_bindings.cpp
    platform/text_bindings.cpp platform/unit_bindings.cpp platform/group_bindings.cpp platform/graphics_memory.cpp
    platform/push_commands.cpp platform/game_clock.cpp platform/stop.cpp)
target_link_libraries(source_packs PRIVATE ngb_source ngb_content PUBLIC SQLite3::SQLite3)
target_include_directories(source_packs SYSTEM PRIVATE ../src)
target_link_libraries(source_scene PRIVATE source_packs ngb_content)
# The default clock starts at midnight. Run once more at 13:30:45, where the
# hour, minute and second all differ.
add_test(NAME source_stops COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_stops.py" "$<TARGET_FILE:source_scene>")
set_tests_properties(source_stops PROPERTIES TIMEOUT 60)
add_test(NAME source_scene_afternoon COMMAND source_scene)
set_tests_properties(source_scene_afternoon PROPERTIES TIMEOUT 30
    ENVIRONMENT NGB_TEST_CLOCK=1127223045)
# The profile's records are synthetic, so CI can check it without a disc.
ngb_test(source_profile scene_request source_blocks source_world fixture_world
    source_packs ngb_content)
target_sources(source_profile PRIVATE tests/profile_storage.cpp app/save_devices.cpp
    platform/device_traps.S platform/device_traps.cpp tests/scene_fog.cpp)
target_include_directories(source_profile PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(source_profile SYSTEM PRIVATE ../src)
target_compile_definitions(source_profile PRIVATE NGB_SAVE_DEVICES)
add_test(NAME source_profile_stops COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_stops.py" "$<TARGET_FILE:source_profile>")
set_tests_properties(source_profile_stops PROPERTIES TIMEOUT 60)
add_test(NAME compile_lines COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/compile_lines.py")
add_test(NAME synthetic_selection COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_starts.py")
add_test(NAME content_layout COMMAND "${Python3_EXECUTABLE}"
    native/tools/layout.py --check-inputs native/content/layout.h)
set_tests_properties(content_layout PROPERTIES WORKING_DIRECTORY "${repo}")
add_executable(content_corpus tests/content_corpus.cpp)
target_include_directories(content_corpus PRIVATE ../src)
target_compile_definitions(content_corpus PRIVATE NGB_ARM64)
target_link_libraries(content_corpus PRIVATE ngb_content)
target_compile_options(content_corpus PRIVATE -Wall -Wextra)
# How the app starts and finds its disc, which needs neither a disc nor the game to check.
add_library(ngb_app_start STATIC app/arguments.cpp app/disc_folder.cpp app/stop_notice.cpp)
target_link_libraries(ngb_app_start PUBLIC ngb_content)
target_include_directories(ngb_app_start PRIVATE platform)
target_compile_options(ngb_app_start PRIVATE -Wall -Wextra)
add_executable(app_folder tests/app_folder.cpp)
target_link_libraries(app_folder PRIVATE ngb_app_start)
target_compile_options(app_folder PRIVATE -Wall -Wextra -UNDEBUG)
add_test(NAME app_folder COMMAND app_folder)
add_executable(stop_notice tests/stop_notice.cpp)
target_link_libraries(stop_notice PRIVATE ngb_app_start)
target_include_directories(stop_notice PRIVATE platform)
target_compile_options(stop_notice PRIVATE -Wall -Wextra -UNDEBUG)
add_test(NAME stop_notice COMMAND stop_notice)
set_tests_properties(stop_notice PROPERTIES TIMEOUT 300)
# What a copy on the utility drive keeps, over a synthetic disc.
add_executable(copied_file tests/copied_file.cpp platform/copied_file.cpp)
target_include_directories(copied_file PRIVATE platform)
target_compile_features(copied_file PRIVATE cxx_std_20)
target_compile_options(copied_file PRIVATE -Wall -Wextra -UNDEBUG)
add_test(NAME copied_file COMMAND copied_file)
set_tests_properties(copied_file PROPERTIES TIMEOUT 60)
# What the player holds. It needs no device, so CI can check it.
add_library(ngb_pads STATIC mac/pads.cpp)
target_include_directories(ngb_pads PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(ngb_pads PUBLIC cxx_std_20)
target_compile_options(ngb_pads PRIVATE -Wall -Wextra -UNDEBUG)
add_executable(pads tests/pads.cpp)
target_link_libraries(pads PRIVATE ngb_pads)
target_compile_options(pads PRIVATE -Wall -Wextra -UNDEBUG)
add_test(NAME pads COMMAND pads)
set_tests_properties(pads PROPERTIES TIMEOUT 30)
enable_language(OBJCXX)
# The device that plays the mix. Only a window that somebody plays in opens it.
add_library(ngb_audio STATIC mac/audio.mm)
target_link_libraries(ngb_audio PUBLIC ngb_sound "-framework AVFAudio" "-framework Foundation")
add_executable(audio_output tests/audio_output.mm)
target_link_libraries(audio_output PRIVATE ngb_audio)
# The Mac's controllers. Only such a window looks for one or moves a motor.
add_library(ngb_controllers STATIC mac/controllers.mm mac/motors.mm)
target_link_libraries(ngb_controllers PUBLIC ngb_pads "-framework GameController"
    "-framework CoreHaptics" "-framework Foundation")
add_executable(controllers tests/controllers.mm)
target_link_libraries(controllers PRIVATE ngb_controllers)
# What keeps the display on. Its test asks the Mac who holds it on.
add_library(ngb_display_wake STATIC mac/display_wake.mm)
target_include_directories(ngb_display_wake PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(ngb_display_wake PUBLIC "-framework Foundation")
add_executable(display_wake tests/display_wake.mm)
target_link_libraries(display_wake PRIVATE ngb_display_wake "-framework IOKit")
foreach(name IN ITEMS ngb_audio audio_output ngb_controllers controllers ngb_display_wake display_wake)
    set_target_properties(${name} PROPERTIES OBJCXX_STANDARD 20 OBJCXX_STANDARD_REQUIRED ON)
    target_compile_options(${name} PRIVATE -Wall -Wextra -UNDEBUG -fobjc-arc)
endforeach()
add_test(NAME audio_output COMMAND audio_output)
add_test(NAME controllers COMMAND controllers)
add_test(NAME display_wake COMMAND display_wake)
set_tests_properties(audio_output controllers display_wake PROPERTIES TIMEOUT 60)
add_subdirectory(metal)

add_library(ngb_media STATIC sound/movie.cpp sound/sofdec.cpp mac/audio_video.mm
    mac/player_profile.mm)
target_include_directories(ngb_media PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(ngb_media PUBLIC cxx_std_20)
set_target_properties(ngb_media PROPERTIES OBJCXX_STANDARD 20 OBJCXX_STANDARD_REQUIRED ON)
target_compile_options(ngb_media PRIVATE -Wall -Wextra
    $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
target_link_libraries(ngb_media PUBLIC "-framework Foundation" "-framework CoreMedia"
    "-framework CoreVideo" "-framework VideoToolbox")
ngb_test(movie ngb_media)
add_executable(player_profile tests/player_profile.cpp)
target_link_libraries(player_profile PRIVATE ngb_media)
target_compile_options(player_profile PRIVATE -Wall -Wextra -UNDEBUG)
add_test(NAME player_profile COMMAND player_profile)
add_library(source_archives OBJECT platform/archive_device.cpp platform/copied_file.cpp platform/movie_device.cpp platform/movie_sound.cpp
    platform/stream_device.cpp ${sound_devices})
target_link_libraries(source_archives PRIVATE ngb_source ngb_content ngb_sound)
target_include_directories(source_archives SYSTEM PRIVATE ../src)

# Compile the same adapters with and without a mounted disc. The initial
# render state is the only part of the session that needs extracted tables.
add_library(source_geometry OBJECT platform/source_frame.cpp platform/vertex_light.cpp
    platform/vertex_program.cpp platform/kept_inputs.cpp)
target_link_libraries(source_geometry PRIVATE ngb_source ngb_content ngb_frame)
target_compile_definitions(source_geometry PRIVATE NGB_MOUNTED_ARCHIVES)
target_include_directories(source_geometry SYSTEM PRIVATE ../src)
ngb_test(source_capture source_geometry ngb_content ngb_frame)
target_sources(source_capture PRIVATE platform/push_commands.cpp)
target_include_directories(source_capture SYSTEM PRIVATE ../src)

add_library(source_session OBJECT app/session.cpp app/console.cpp app/draws.cpp app/picture.cpp
    app/file_cache.cpp app/utility_drive.cpp app/save_devices.cpp app/teardown.cpp
    platform/network_device.cpp platform/display_device.cpp
    platform/device_traps.cpp platform/device_traps.S
    flash_step/flash_step.cpp flash_step/body.cpp flash_step/areas.cpp flash_step/landing.cpp
    flash_step/way.cpp flash_step/air.cpp flash_step/view.cpp flash_step/cues.cpp flash_step/voice.cpp flash_step/sounds.cpp
    flash_step/ink.cpp flash_step/sen.cpp flash_step/strokes.cpp)
target_link_libraries(source_session PRIVATE ngb_source ngb_content ngb_sound ngb_media ngb_window
    SQLite3::SQLite3)
target_compile_definitions(source_session PRIVATE NGB_MOUNTED_ARCHIVES)
target_include_directories(source_session SYSTEM PRIVATE ../src)

add_library(app_main OBJECT app/main.mm)
target_link_libraries(app_main PRIVATE ngb_source ngb_media ngb_window ngb_app_start)
set_target_properties(app_main PROPERTIES OBJCXX_STANDARD 20 OBJCXX_STANDARD_REQUIRED ON)
target_compile_options(app_main PRIVATE -fobjc-arc)

include(disc_root.cmake)
# The app opens the folder that it was built from. A build without a disc only
# compiles this file.
target_compile_definitions(app_main PRIVATE NGB_DISC_ROOT="${NGB_DISC_ROOT}")
# A wrong folder stops the configure step with a sentence.
add_test(NAME disc_root_tilde COMMAND "${CMAKE_COMMAND}" "-DNGB_DISC_ROOT=~/disc"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/disc_root.cmake")
set_tests_properties(disc_root_tilde PROPERTIES PASS_REGULAR_EXPRESSION "The shell leaves the ~")
add_test(NAME disc_root_wrong COMMAND "${CMAKE_COMMAND}" "-DNGB_DISC_ROOT=${CMAKE_CURRENT_SOURCE_DIR}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/disc_root.cmake")
set_tests_properties(disc_root_wrong PROPERTIES PASS_REGULAR_EXPRESSION "There is no default.xbe in")
if(NGB_DISC_ROOT)
    add_test(NAME content_corpus COMMAND content_corpus "${NGB_DISC_ROOT}")
    add_test(NAME source_restore_pair COMMAND source_scene "${NGB_DISC_ROOT}")
    set_tests_properties(content_corpus PROPERTIES TIMEOUT 300)

    # The tables' types come through a header of the Xbox compiler. Install the
    # archive that the Makefile pins, as it does, unless it is there.
    set(msvc "${repo}/tools/msvc71")
    if(NOT EXISTS "${msvc}/Include/xstring")
        file(STRINGS "${repo}/Makefile" archive REGEX "^MSVC_ARCHIVE := ")
        string(REPLACE "MSVC_ARCHIVE := " "" archive "${archive}")
        file(STRINGS "${repo}/tools/SHA256SUMS" digest REGEX "  tools/msvc71.tar.gz$")
        string(REGEX REPLACE " .*" "" digest "${digest}")
        message(STATUS "Fetching Visual C++ 7.1 for its headers, 32 MB")
        file(DOWNLOAD "${archive}" "${msvc}.tar.gz" STATUS status INACTIVITY_TIMEOUT 120)
        # A failed EXPECTED_HASH would not keep CMake from the lines below.
        file(SHA256 "${msvc}.tar.gz" arrived)
        if(NOT arrived STREQUAL digest)
            file(REMOVE "${msvc}.tar.gz")
            message(FATAL_ERROR "Cannot fetch ${archive} as tools/SHA256SUMS has it: ${status}")
        endif()
        file(REMOVE_RECURSE "${msvc}" "${msvc}.part")
        file(ARCHIVE_EXTRACT INPUT "${msvc}.tar.gz" DESTINATION "${msvc}.part")
        file(WRITE "${msvc}.part/installed.txt" "${archive} ${digest}\n")
        file(RENAME "${msvc}.part" "${msvc}")
        file(REMOVE "${msvc}.tar.gz")
    endif()

    set(local "${CMAKE_CURRENT_BINARY_DIR}/local")
    set(image "${NGB_DISC_ROOT}/default.xbe")
    file(GLOB_RECURSE headers CONFIGURE_DEPENDS "${repo}/src/*.h" "${repo}/sdk/*.h")
    # The ADX library's players, from their calls down to the rings they fill.
    # platform/stream_device.cpp has its threads' work and its file device.
    set(adx_names adx_crs.c adx_fs_server.c adx_header.c adxamp.c adxb.c adxb_ext.c
        adxb_pcm.c adxerr.c adxm_server.c adxpd.c adxpd_decode.c adxrna.c adxsjd.c
        adxstm.c adxt.c adxt_init.c adxt_server.c adxxb.c cvfs.c lsc.c lsc_error.c
        lsc_init.c lsc_server.c mfci.c mwerr.c mwrna.c mwrna_hook.c mwsnd.c rnadmy.c
        sj.c sj_util.c sjmem.c sjrbf.c sjuni.c svm.c)
    list(TRANSFORM adx_names PREPEND ../sdk/adx/ OUTPUT_VARIABLE adx_sources)
    # The Xbox compiler keeps a body for an inline function in C. Clang needs
    # one in each file, for the calls that a Debug build leaves.
    set_property(SOURCE ${adx_sources} APPEND PROPERTY COMPILE_OPTIONS "-D__inline=static inline")
    set_property(SOURCE ../sdk/adx/mfci.c ../sdk/adx/mwrna.c ../sdk/adx/sjmem.c APPEND
        PROPERTY COMPILE_OPTIONS -include "${CMAKE_CURRENT_SOURCE_DIR}/platform/arm_minmax.h")
    set(disc_sources ../sdk/d3d8/math/matrix_multiply.cpp
        ../sdk/d3d8/math/float.cpp ../sdk/d3d8/math/power.cpp ../sdk/d3d8/math/vector.cpp
        ../sdk/d3d8/format/describe.cpp ../sdk/d3d8/format/level_size.cpp
        ../sdk/d3d8/surface_level.cpp
        ../sdk/xgraphics/format.cpp
        ../sdk/d3d8/gamma_ramp.cpp
        ../sdk/d3d8/screen_offset.cpp
        ../sdk/d3d8/state/texture_stage_state.cpp
        ../sdk/d3d8/pixel_shader_constant.cpp
        ../sdk/d3d8/state/shadow_func.cpp
        ../sdk/d3d8/state/z_bias.cpp
        ../sdk/d3d8/state/texcoord_index.cpp
        ../sdk/d3d8/state/fill_mode.cpp
        ../sdk/d3d8/state/vertex_blend.cpp
        ../sdk/d3d8/texture_set.cpp
        ../sdk/d3d8/state/simple.cpp
        ../sdk/d3d8/state/cull_depth_stencil.cpp
        ../sdk/d3d8/vertex_format.cpp
        ../sdk/d3d8/vertex_select.cpp
        ../sdk/d3d8/vertex_shader.cpp
        ../sdk/d3d8/resource_release.cpp
        ../sdk/d3d8/format/target_format.cpp
        ../sdk/d3d8/control.cpp
        ../sdk/d3d8/viewport_commands.cpp
        ../sdk/d3d8/scissors.cpp
        ../sdk/d3d8/state/multisample.cpp
        ../sdk/d3d8/state/line_width.cpp
        ../sdk/d3d8/state/edge_antialias.cpp
        ../sdk/d3d8/state/occlusion_cull.cpp
        ../sdk/d3d8/clear.cpp
        ../sdk/d3d8/visibility.cpp
        ../sdk/d3d8/push/push.cpp
        ../sdk/d3d8/transform_light.cpp ../sdk/d3d8/render_target.cpp
        ${adx_sources} ${dsound_sources} ../sdk/sofdec/mwsfd/player.c ../sdk/sofdec/cmptime.c
        ${initialized_sources} ../src/scene/list.cpp ../src/scene/scene.c)
    # The SDK's device initializers supply the two default-state objects.
    # All other tables come from the same list as the compiler's inputs.
    set(table_sources ${disc_sources} ../sdk/d3d8/device.cpp)
    ngb_table_outputs(generated "${local}" ${table_sources})
    set(table_manifest "${local}/sources.txt")
    set(names "")
    foreach(source IN LISTS table_sources)
        get_filename_component(path "${source}" ABSOLUTE)
        file(RELATIVE_PATH relative "${repo}" "${path}")
        string(APPEND names "${relative}\n")
    endforeach()
    file(CONFIGURE OUTPUT "${table_manifest}" CONTENT "${names}")
    add_custom_command(OUTPUT "${local}/tables.stamp" BYPRODUCTS ${generated}
        COMMAND "${Python3_EXECUTABLE}" native/tools/source_tables.py
            "${CMAKE_C_COMPILER}" "${local}" "${table_manifest}" "${image}"
        WORKING_DIRECTORY "${repo}"
        DEPENDS "${image}" "${table_manifest}" ${table_sources} ${headers}
            tools/source_tables.py tools/fixture_tables.py
            ../config/data.txt ../config/layout.txt ../config/symbols.txt
            ../tools/data.py ../tools/config.py ../tools/xbe.py
            ../tools/coff.py ../tools/codeview.py ../tools/image.py
            ../tools/msvc71/Include/xstring ../SHA256SUMS
        VERBATIM)
    ngb_world(disc_world ${disc_sources} "${local}/tables.stamp")
    target_include_directories(disc_world SYSTEM PRIVATE "${local}/src" "${local}/sdk")

    add_library(source_defaults OBJECT app/render_states.cpp platform/display_defaults.cpp)
    target_link_libraries(source_defaults PRIVATE ngb_source ngb_content)
    target_include_directories(source_defaults SYSTEM PRIVATE ../src "${local}/src" "${local}/sdk")
    add_dependencies(source_defaults disc_world)

    # The app and the disc runner link one session. Keep test observers out of the app.
    set(session_parts ngb_source source_world source_blocks disc_world source_packs source_archives
        source_session source_geometry source_defaults ngb_content ngb_sound ngb_media ngb_window
        "-framework CoreGraphics")
    add_executable(source_disc tests/source_disc.cpp tests/disc_read.cpp tests/disc_watch.cpp
        tests/disc_model.cpp tests/disc_motion.cpp tests/disc_groups.cpp tests/disc_swarms.cpp tests/disc_events.cpp tests/disc_pieces.cpp tests/disc_records.cpp tests/disc_screens.cpp tests/disc_movie.cpp tests/disc_utility.cpp
        tests/disc_flash_step.cpp tests/disc_flash_air.cpp tests/disc_flash_motion.cpp tests/disc_flash_camera.cpp tests/disc_flash_ink.cpp
        tests/disc_flash_video.cpp tests/disc_flash_search.cpp
        tests/disc_route.cpp tests/disc_trail.cpp tests/disc_encounter.cpp tests/disc_crossing.cpp tests/disc_save_point.cpp tests/disc_save.cpp tests/disc_fortress.cpp tests/disc_village.cpp tests/disc_glare.cpp tests/disc_controls.cpp tests/disc_menus.cpp tests/disc_restart.cpp tests/disc_retry.cpp tests/disc_link.cpp tests/disc_link_fault.cpp tests/disc_link_return.cpp tests/disc_attract.cpp tests/disc_stream.cpp tests/disc_stops.cpp tests/disc_starts.cpp tests/disc_borrow.cpp tests/synthetic_starts.cpp
        tests/disc_picture.cpp tests/disc_pixels.cpp tests/disc_fades.cpp tests/disc_shapes.cpp tests/disc_water.cpp tests/disc_shadow.cpp tests/disc_receivers.cpp tests/shadow_fill.cpp tests/disc_vertices.cpp tests/profile_storage.cpp tests/disc_title.cpp
        tests/disc_audio.cpp tests/disc_sound.cpp tests/disc_clips.cpp tests/disc_streams.cpp tests/sound_reference.cpp tests/disc_banks.cpp tests/disc_buffers.cpp tests/disc_trace.cpp
        tests/array_bounds.cpp tests/device_math.cpp)
    target_link_libraries(source_disc PRIVATE ${session_parts} ngb_app_start picture_metal)
    target_compile_definitions(source_disc PRIVATE NGB_MOUNTED_ARCHIVES
        NGB_SHADER_DIRECTORY="${ngb_shader_directory}")
    target_include_directories(source_disc SYSTEM PRIVATE ../src "${local}/sdk")
    target_link_options(source_disc PRIVATE
        "LINKER:-map,${CMAKE_CURRENT_BINARY_DIR}/source_disc.map" LINKER:-dead_strip)
    # Its icon is drawn from the title logo on the user's disc.
    add_executable(app_icon tools/app_icon.cpp)
    target_link_libraries(app_icon PRIVATE ngb_content "-framework CoreGraphics" "-framework ImageIO"
        "-framework CoreFoundation")
    target_compile_options(app_icon PRIVATE -Wall -Wextra)
    set(icon "${CMAKE_CURRENT_BINARY_DIR}/NGB.icns")
    add_custom_command(OUTPUT "${icon}" COMMAND app_icon "${NGB_DISC_ROOT}" "${icon}"
        DEPENDS app_icon "${NGB_DISC_ROOT}/demo.afs" VERBATIM)
    add_executable(ngb_app MACOSX_BUNDLE $<TARGET_OBJECTS:app_main> ${ngb_resources} "${icon}")
    target_link_libraries(ngb_app PRIVATE ${session_parts} ngb_app_start)
    add_dependencies(ngb_app ngb_shaders)
    set_source_files_properties(${ngb_resources} "${icon}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set_target_properties(ngb_app PROPERTIES OUTPUT_NAME NGB LINKER_LANGUAGE OBJCXX
        MACOSX_BUNDLE_BUNDLE_NAME NGB MACOSX_BUNDLE_GUI_IDENTIFIER local.ngb.app
        MACOSX_BUNDLE_ICON_FILE NGB
        MACOSX_BUNDLE_BUNDLE_VERSION 1 MACOSX_BUNDLE_SHORT_VERSION_STRING 0.1)
    target_link_options(ngb_app PRIVATE "LINKER:-map,${CMAKE_CURRENT_BINARY_DIR}/ngb_app.map" LINKER:-dead_strip)
    add_custom_command(TARGET ngb_app POST_BUILD COMMAND "${CMAKE_COMMAND}" -E echo
        "Do not redistribute NGB.app. It contains copyrighted game data and artwork from your disc." VERBATIM)
    # The linker signs the program alone. Seal the folder around it as well, and
    # again when only a file in there is new.
    foreach(file IN LISTS ngb_resources icon)
        get_filename_component(name "${file}" NAME)
        set_property(TARGET ngb_app APPEND PROPERTY LINK_DEPENDS
            "${CMAKE_CURRENT_BINARY_DIR}/NGB.app/Contents/Resources/${name}")
    endforeach()
    add_custom_command(TARGET ngb_app POST_BUILD
        COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:ngb_app>" VERBATIM)
    add_test(NAME ngb_app_signature COMMAND codesign --verify --strict "$<TARGET_BUNDLE_DIR:ngb_app>")
    add_executable(bundle_icon tests/bundle_icon.cpp)
    target_link_libraries(bundle_icon PRIVATE "-framework CoreGraphics" "-framework ImageIO"
        "-framework CoreFoundation")
    target_compile_features(bundle_icon PRIVATE cxx_std_20)
    target_compile_options(bundle_icon PRIVATE -Wall -Wextra)
    add_test(NAME ngb_app_icon COMMAND bundle_icon "$<TARGET_BUNDLE_DIR:ngb_app>")
    add_test(NAME ngb_app_parts COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_source.py" "${CMAKE_CURRENT_BINARY_DIR}" ngb_app)
    # The same session around a window that is never shown.
    add_executable(app_session tests/app_session.cpp tests/appkit_quit.mm)
    set_target_properties(app_session PROPERTIES OBJCXX_STANDARD 20 OBJCXX_STANDARD_REQUIRED ON)
    target_compile_options(app_session PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    target_link_libraries(app_session PRIVATE ${session_parts} ngb_app_start)
    target_compile_definitions(app_session PRIVATE NGB_SHADER_DIRECTORY="${ngb_shader_directory}")
    target_link_options(app_session PRIVATE LINKER:-dead_strip)
    # A pad that presses at random in the same session. Run by hand.
    add_executable(app_hunt EXCLUDE_FROM_ALL tests/app_hunt.cpp tests/app_hunt.mm tests/disc_trace.cpp)
    target_link_libraries(app_hunt PRIVATE ${session_parts} ngb_app_start ngb_metal)
    target_compile_definitions(app_hunt PRIVATE NGB_SHADER_DIRECTORY="${ngb_shader_directory}")
    target_include_directories(app_hunt SYSTEM PRIVATE ../src "${local}/sdk")
    target_link_options(app_hunt PRIVATE LINKER:-dead_strip)
    add_test(NAME app_session COMMAND app_session "${NGB_DISC_ROOT}" 300)
    add_test(NAME app_session_flash_step COMMAND app_session "${NGB_DISC_ROOT}" 180 --flash-step)
    add_test(NAME app_session_saved_flash_step COMMAND app_session "${NGB_DISC_ROOT}" 180 --saved-flash-step)
    add_test(NAME app_session_wide COMMAND app_session "${NGB_DISC_ROOT}" 180 --wide)
    add_test(NAME app_session_stop COMMAND app_session "${NGB_DISC_ROOT}" --stop)
    add_test(NAME app_session_appkit_quit COMMAND app_session "${NGB_DISC_ROOT}" --quit)
    set_tests_properties(app_session app_session_flash_step app_session_saved_flash_step
        app_session_wide app_session_stop PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
    add_test(NAME app_session_unsaved COMMAND app_session "${NGB_DISC_ROOT}" --unsaved)
    add_test(NAME app_session_leave COMMAND app_session "${NGB_DISC_ROOT}" --leave)
    add_test(NAME app_session_profile_busy COMMAND app_session "${NGB_DISC_ROOT}" --profile-busy)
    add_test(NAME app_session_profile_newer COMMAND app_session "${NGB_DISC_ROOT}" --profile-newer)
    set_tests_properties(app_session_appkit_quit app_session_unsaved app_session_leave
        app_session_profile_busy app_session_profile_newer PROPERTIES TIMEOUT 120)
    # The player may quit before the game's first turn or during the next ones.
    foreach(turn RANGE 3)
        add_test(NAME app_session_quit_${turn} COMMAND app_session "${NGB_DISC_ROOT}" ${turn})
        set_tests_properties(app_session_quit_${turn} PROPERTIES TIMEOUT 120)
    endforeach()

    add_test(NAME source_disc COMMAND source_disc "${NGB_DISC_ROOT}")
    add_test(NAME source_disc_parts COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_source.py" "${CMAKE_CURRENT_BINARY_DIR}" source_disc)
    add_test(NAME source_disc_stops COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_stops.py" "$<TARGET_FILE:source_disc>" "${NGB_DISC_ROOT}")
    set_tests_properties(source_disc_stops PROPERTIES TIMEOUT 120)
    add_test(NAME source_blend_presets COMMAND source_disc --blend-presets)
    add_test(NAME source_stencil_states COMMAND source_disc --stencil-states)
    add_test(NAME source_texture_operands COMMAND source_disc --texture-operands)
    add_test(NAME source_image_reuse COMMAND source_disc --image-reuse)
    add_test(NAME source_screen_pixels COMMAND source_disc --screen-pixels)
    set_tests_properties(source_screen_pixels PROPERTIES SKIP_RETURN_CODE 77)
    add_test(NAME source_strip_vertices COMMAND source_disc --strip-vertices)
    add_test(NAME source_effect_rows COMMAND source_disc --effect-rows)
    add_test(NAME source_device_math COMMAND source_disc --device-math)
    add_test(NAME source_title COMMAND source_disc "${NGB_DISC_ROOT}" --title "${CMAKE_CURRENT_BINARY_DIR}/menu-pictures")
    set_tests_properties(source_title PROPERTIES TIMEOUT 900)
    # The bounded run of --window-smoke, without its window.
    add_test(NAME source_smoke COMMAND source_disc "${NGB_DISC_ROOT}" --smoke)
    set_tests_properties(source_smoke PROPERTIES TIMEOUT 300)
    # The loop of a window, around one that is never shown.
    add_test(NAME source_window COMMAND source_disc "${NGB_DISC_ROOT}" --unshown-window)
    # The same from the first fight on, behind the recorded way there.
    add_test(NAME source_window_from_fight COMMAND source_disc "${NGB_DISC_ROOT}" --unshown-window --from-fight)
    set_tests_properties(source_window PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
    set_tests_properties(source_window_from_fight PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900)
    add_test(NAME source_failed_read COMMAND source_disc "${NGB_DISC_ROOT}" --failed-read)
    set_tests_properties(source_failed_read PROPERTIES TIMEOUT 120)
    # These copy archives at the rate of a window. A turn here is too short for
    # a real read, so each read waits for its bytes instead.
    set(played_copy "NGB_TEST_PLAYED_COPY=1;NGB_TEST_READ_POLLS=2")
    add_test(NAME source_played_failed_read COMMAND source_disc "${NGB_DISC_ROOT}" --failed-read)
    add_test(NAME source_played_dead_drive COMMAND source_disc "${NGB_DISC_ROOT}" --dead-drive)
    set_tests_properties(source_played_failed_read source_played_dead_drive PROPERTIES
        ENVIRONMENT "${played_copy}" TIMEOUT 120)
    # A read that waits for its bytes is never late, so this one has real reads.
    add_test(NAME source_played_slow_drive COMMAND source_disc "${NGB_DISC_ROOT}" --slow-drive)
    set_tests_properties(source_played_slow_drive PROPERTIES
        ENVIRONMENT NGB_TEST_PLAYED_COPY=1 TIMEOUT 120)
    # Boot over a synthetic profile whose settings are damaged, or in order but
    # for a count that the save list would follow past its arrays.
    add_test(NAME source_damaged_settings COMMAND source_disc "${NGB_DISC_ROOT}" --damaged-settings)
    add_test(NAME source_damaged_order COMMAND source_disc "${NGB_DISC_ROOT}" --damaged-order)
    set_tests_properties(source_damaged_settings source_damaged_order PROPERTIES TIMEOUT 900)
    add_test(NAME source_options COMMAND source_disc "${NGB_DISC_ROOT}" --options)
    add_test(NAME flash_step_options COMMAND source_disc "${NGB_DISC_ROOT}" --options)
    set_tests_properties(flash_step_options PROPERTIES ENVIRONMENT NGB_TEST_FLASH_OPTIONS=1)
    set_tests_properties(source_options flash_step_options PROPERTIES TIMEOUT 900)
    add_test(NAME source_connected COMMAND source_disc "${NGB_DISC_ROOT}" --connected
        "${CMAKE_CURRENT_BINARY_DIR}/connected-pictures")
    # The same route with every read busy for two polls. It repeats one fight.
    # The attract loop below needs that too. The other routes keep the disc's
    # own timing, as a window session does.
    add_test(NAME source_connected_replay COMMAND source_disc "${NGB_DISC_ROOT}" --connected)
    set_tests_properties(source_connected_replay PROPERTIES ENVIRONMENT NGB_TEST_READ_POLLS=2)
    # The same again without pictures and with one on every turn. The game must
    # not notice them, and none may stop. Unoptimized, the pictures of the
    # install screen alone can outlast the minute the route gives it.
    if(CMAKE_BUILD_TYPE STREQUAL "Release")
        add_test(NAME source_connected_pictures COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_pictures.py"
            $<TARGET_FILE:source_disc> "${NGB_DISC_ROOT}" --connected)
        set_tests_properties(source_connected_pictures PROPERTIES TIMEOUT 3600)
    endif()
    # Goes on where the connected route ends. Its fights can be lost, so each
    # read takes the same time and every run plays the same fights.
    add_test(NAME source_save_point COMMAND source_disc "${NGB_DISC_ROOT}" --save-point
        "${CMAKE_CURRENT_BINARY_DIR}/save-point-pictures")
    set_tests_properties(source_save_point PROPERTIES ENVIRONMENT NGB_TEST_READ_POLLS=2)
    # Save there, then load that save in processes of their own. Defeat and a
    # refused write must each leave the save as it was. Then save over it.
    add_test(NAME source_save COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_save.py"
        $<TARGET_FILE:source_disc> "${NGB_DISC_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/save-pictures")
    set_tests_properties(source_save PROPERTIES ENVIRONMENT NGB_TEST_READ_POLLS=2 TIMEOUT 3600)
    # Play on from there. A step begins with one save and leaves another. The first
    # has the game played up to the statue, and the well must save nothing.
    function(add_step step before after)
        string(REPLACE _ - option ${step})
        add_test(NAME source_${step} COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/fortress_runs.py"
            $<TARGET_FILE:source_disc> "${NGB_DISC_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}" --${option}
            "${before}" "${after}" "${CMAKE_CURRENT_BINARY_DIR}/${option}-pictures")
        set_tests_properties(source_${step} PROPERTIES ENVIRONMENT NGB_TEST_READ_POLLS=2 TIMEOUT 3600
            FIXTURES_REQUIRED "${before}" FIXTURES_SETUP "${after}")
    endfunction()
    add_step(fortress_key "" fortress-key.sqlite)
    add_step(fortress_chapter-2 fortress-key.sqlite fortress-chapter-2.sqlite)
    add_step(fortress_well fortress-chapter-2.sqlite "")
    add_step(village_river fortress-chapter-2.sqlite village-river.sqlite)
    add_step(village_yard village-river.sqlite village-yard.sqlite)
    # With slow reads the game holds the world on the way to load a stage.
    set_tests_properties(source_fortress_chapter-2 source_fortress_well PROPERTIES ENVIRONMENT
        "NGB_TEST_READ_POLLS=60;NGB_TEST_READ_SEED=1")
    add_test(NAME source_retry COMMAND source_disc "${NGB_DISC_ROOT}" --retry)
    add_test(NAME source_quit COMMAND source_disc "${NGB_DISC_ROOT}" --quit)
    set_tests_properties(source_connected source_connected_replay source_retry source_quit PROPERTIES TIMEOUT 900)
    # Its 27,000 turns take a debug build 20 minutes on a busy Mac.
    set_tests_properties(source_save_point PROPERTIES TIMEOUT 2700)
    # Through a link to another map and back, from synthetic saved games that need
    # no fight to be won first. The first test makes them.
    add_test(NAME source_make_synthetic_starts COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/link_runs.py"
        $<TARGET_FILE:source_disc> "${NGB_DISC_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(source_make_synthetic_starts PROPERTIES FIXTURES_SETUP synthetic_starts TIMEOUT 1800)
    set(links link link_fault link_return)
    if(NOT CMAKE_BUILD_TYPE STREQUAL "Debug") # as for source_connected_pictures
        list(APPEND links link_pictures)
    endif()
    foreach(link IN LISTS links)
        add_test(NAME source_${link}_synthetic_start COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_${link}.py" $<TARGET_FILE:source_disc>
            "${NGB_DISC_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/link-pictures")
        set_tests_properties(source_${link}_synthetic_start PROPERTIES
            FIXTURES_REQUIRED synthetic_starts TIMEOUT 3600)
    endforeach()
    add_test(NAME source_restart COMMAND source_disc "${NGB_DISC_ROOT}" --restart)
    set_tests_properties(source_restart PROPERTIES TIMEOUT 900)
    add_test(NAME source_attract COMMAND source_disc "${NGB_DISC_ROOT}" --attract)
    add_test(NAME source_attract_start COMMAND source_disc "${NGB_DISC_ROOT}" --attract-start)
    add_test(NAME source_attract_pictures COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_pictures.py"
        $<TARGET_FILE:source_disc> "${NGB_DISC_ROOT}" --attract "${CMAKE_CURRENT_BINARY_DIR}/attract-pictures")
    # The source leaves out a demo that has not loaded when the title's wait
    # ends. Without pictures or pacing that wait takes only milliseconds.
    set_tests_properties(source_attract source_attract_start source_attract_pictures PROPERTIES ENVIRONMENT NGB_TEST_READ_POLLS=2)
    set_tests_properties(source_attract PROPERTIES TIMEOUT 900)
    set_tests_properties(source_attract_pictures PROPERTIES TIMEOUT 3600)
    # Play a route here and in a build of the other configuration, turn by turn.
    # The Release tree registers it, for a Debug tree beside it.
    if(CMAKE_BUILD_TYPE STREQUAL "Release")
        get_filename_component(beside "${CMAKE_BINARY_DIR}" DIRECTORY)
        get_filename_component(other "${CMAKE_BINARY_DIR}" NAME)
        string(REPLACE "Release" "Debug" other "${other}")
        string(REPLACE "release" "debug" other "${other}")
        set(NGB_DEBUG_BUILD "${beside}/${other}" CACHE PATH "Debug build to compare with this one")
        foreach(route connected attract)
            add_test(NAME source_builds_${route} COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/compare_builds.py" "${CMAKE_BINARY_DIR}"
                "${NGB_DEBUG_BUILD}" "${NGB_DISC_ROOT}" --${route})
        endforeach()
        set_tests_properties(source_builds_connected source_builds_attract PROPERTIES
            SKIP_RETURN_CODE 77 RUN_SERIAL TRUE TIMEOUT 1800)
    endif()
    # source_profile again, with the retail tables and save names.
    add_test(NAME source_profile_disc COMMAND source_disc "${NGB_DISC_ROOT}" --profile)
    add_test(NAME source_archive_pieces COMMAND source_disc "${NGB_DISC_ROOT}" --archive-pieces)
    set_tests_properties(source_archive_pieces PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
    add_test(NAME source_banks COMMAND source_disc "${NGB_DISC_ROOT}" --banks)
    # Every stream of the disc, by the library and by a decoder of the test's own.
    add_test(NAME source_streams COMMAND source_disc "${NGB_DISC_ROOT}" --streams)
    set_tests_properties(source_streams PROPERTIES TIMEOUT 1200)
    # What a route plays, and that the game does not notice who listens.
    foreach(route connected attract)
        add_test(NAME source_sound_${route} COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_sound.py"
            $<TARGET_FILE:source_disc> "${NGB_DISC_ROOT}" --${route})
        set_tests_properties(source_sound_${route} PROPERTIES TIMEOUT 1800)
    endforeach()
    # The menus and a fight, with each sound of the banks by its turn, level and side.
    add_test(NAME source_sound_options COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_sound.py"
        $<TARGET_FILE:source_disc> "${NGB_DISC_ROOT}" --options)
    add_test(NAME source_sound_menus COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_sound.py"
        $<TARGET_FILE:source_disc> "${NGB_DISC_ROOT}" --menus "${CMAKE_CURRENT_BINARY_DIR}/entry.sqlite")
    add_test(NAME source_sound_combo COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_sound.py"
        $<TARGET_FILE:source_disc> "${NGB_DISC_ROOT}" --combo "${CMAKE_CURRENT_BINARY_DIR}/trail.sqlite")
    set_tests_properties(source_sound_menus PROPERTIES FIXTURES_REQUIRED watched_entry)
    set_tests_properties(source_sound_combo PROPERTIES FIXTURES_REQUIRED watched_trail)
    set_tests_properties(source_sound_options source_sound_menus source_sound_combo PROPERTIES TIMEOUT 900)
    add_test(NAME source_models COMMAND source_disc "${NGB_DISC_ROOT}" --models)
    add_test(NAME source_motion COMMAND source_disc "${NGB_DISC_ROOT}" --motion)
    add_test(NAME source_groups COMMAND source_disc "${NGB_DISC_ROOT}" --groups)
    add_test(NAME source_pieces COMMAND source_disc "${NGB_DISC_ROOT}" --pieces)
    add_test(NAME source_records COMMAND source_disc "${NGB_DISC_ROOT}" --records)
    # The short routes start at the game's own boot, like the title. The game
    # lets a player skip only what the settings say was watched. So one run
    # watches the opening and the entry scene and keeps the profile that the
    # game wrote, one goes on from there to the end of the trail, and the
    # others start from a copy of either.
    set(entry "${CMAKE_CURRENT_BINARY_DIR}/entry.sqlite")
    set(trail "${CMAKE_CURRENT_BINARY_DIR}/trail.sqlite")
    add_test(NAME source_entry COMMAND source_disc "${NGB_DISC_ROOT}" --watch-entry "${entry}")
    set_tests_properties(source_entry PROPERTIES FIXTURES_SETUP watched_entry TIMEOUT 900)
    add_test(NAME source_entry_skip COMMAND source_disc "${NGB_DISC_ROOT}" --skip-entry "${entry}")
    # With the app's own rule, from a new profile.
    add_test(NAME source_entry_skip_unseen COMMAND source_disc "${NGB_DISC_ROOT}" --skip-unseen)
    add_test(NAME source_menus COMMAND source_disc "${NGB_DISC_ROOT}" --menus "${entry}")
    add_test(NAME source_trail COMMAND source_disc "${NGB_DISC_ROOT}" --watch-trail "${entry}" "${trail}")
    set_tests_properties(source_entry_skip source_menus source_trail PROPERTIES FIXTURES_REQUIRED watched_entry)
    set_tests_properties(source_trail PROPERTIES FIXTURES_SETUP watched_trail)
    add_test(NAME source_controls COMMAND source_disc "${NGB_DISC_ROOT}" --controls "${trail}")
    add_test(NAME source_one_press COMMAND source_disc "${NGB_DISC_ROOT}" --one-press "${trail}")
    add_test(NAME source_support COMMAND source_disc "${NGB_DISC_ROOT}" --support "${trail}")
    add_test(NAME source_fortress COMMAND source_disc "${NGB_DISC_ROOT}" --fortress "${trail}")
    add_test(NAME source_picture COMMAND source_disc "${NGB_DISC_ROOT}" --combo "${trail}"
        "${CMAKE_CURRENT_BINARY_DIR}/pictures")
    set_tests_properties(source_picture PROPERTIES SKIP_RETURN_CODE 77)
    set_tests_properties(source_controls source_one_press source_support source_fortress source_picture PROPERTIES
        FIXTURES_REQUIRED watched_trail)
    add_test(NAME flash_step_start COMMAND source_disc "${NGB_DISC_ROOT}" --flash-step-start "${trail}")
    set_tests_properties(flash_step_start PROPERTIES FIXTURES_REQUIRED watched_trail
        ENVIRONMENT NGB_TEST_READ_POLLS=2 TIMEOUT 120)
    foreach(direction IN ITEMS 2 4 12 14)
        add_test(NAME flash_step_wall_${direction} COMMAND source_disc "${NGB_DISC_ROOT}" --flash-step-start "${trail}")
        set_tests_properties(flash_step_wall_${direction} PROPERTIES FIXTURES_REQUIRED watched_trail
            ENVIRONMENT "NGB_TEST_READ_POLLS=2;NGB_TEST_FLASH_WALL=${direction}" TIMEOUT 120)
    endforeach()
    add_test(NAME flash_step_fight COMMAND source_disc "${NGB_DISC_ROOT}" --flash-step-fight "${trail}")
    add_test(NAME flash_step_air COMMAND source_disc "${NGB_DISC_ROOT}" --flash-step-air "${trail}")
    add_test(NAME flash_step_charge COMMAND source_disc "${NGB_DISC_ROOT}" --flash-step-charge "${trail}")
    add_test(NAME flash_step_jump COMMAND source_disc "${NGB_DISC_ROOT}" --flash-step-jump "${trail}")
    add_test(NAME flash_step_camera COMMAND source_disc "${NGB_DISC_ROOT}" --flash-step-camera "${trail}")
    set_tests_properties(flash_step_fight flash_step_air flash_step_charge flash_step_jump flash_step_camera PROPERTIES ENVIRONMENT NGB_TEST_READ_POLLS=2)
    add_test(NAME flash_step_unused COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_flash_step.py"
        $<TARGET_FILE:source_disc> "${NGB_DISC_ROOT}" --flash-step-unused "${trail}")
    add_test(NAME flash_step_sound COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_flash_step.py"
        $<TARGET_FILE:source_disc> "${NGB_DISC_ROOT}" --flash-step-fight "${trail}")
    # Its ink, with a second picture of each turn that goes without.
    add_test(NAME flash_step_ink COMMAND source_disc "${NGB_DISC_ROOT}" --flash-step-ink "${trail}")
    set_tests_properties(flash_step_ink PROPERTIES ENVIRONMENT "NGB_TEST_READ_POLLS=2;NGB_TEST_PICTURES=2"
        SKIP_RETURN_CODE 77)
    add_test(NAME flash_step_pictures COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_pictures.py"
        $<TARGET_FILE:source_disc> "${NGB_DISC_ROOT}" --flash-step-fight --from "${trail}")
    set_tests_properties(flash_step_pictures PROPERTIES FIXTURES_REQUIRED watched_trail TIMEOUT 3600)
    set_tests_properties(flash_step_fight flash_step_air flash_step_charge flash_step_jump flash_step_camera flash_step_unused flash_step_sound
        PROPERTIES FIXTURES_REQUIRED watched_trail TIMEOUT 900)
    # It took 660 seconds in a Debug build.
    set_tests_properties(flash_step_ink PROPERTIES FIXTURES_REQUIRED watched_trail TIMEOUT 1800)
    # Synthetic. Where it would take him all around in the rooms of nine maps.
    foreach(map RANGE 8)
        add_test(NAME flash_step_search_${map} COMMAND source_disc "${NGB_DISC_ROOT}" --synthetic-search ${map} "${entry}")
        set_tests_properties(flash_step_search_${map} PROPERTIES FIXTURES_REQUIRED watched_entry TIMEOUT 900
            ENVIRONMENT NGB_TEST_READ_POLLS=2)
    endforeach()
    # Synthetic. No menu offers difficulty 0, so the run writes it over the one
    # that New Game chose.
    add_test(NAME source_synthetic_difficulty COMMAND source_disc "${NGB_DISC_ROOT}" --synthetic-difficulty-0)
    # One seed must repeat every turn of a route and another must not.
    add_test(NAME source_read_seed COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_read_seed.py"
        $<TARGET_FILE:source_disc> "${NGB_DISC_ROOT}" --synthetic-difficulty-0)
    set_tests_properties(source_entry_skip source_entry_skip_unseen source_menus source_trail source_controls
        source_one_press source_support source_fortress source_picture source_synthetic_difficulty source_read_seed PROPERTIES TIMEOUT 300)
    # A few synthetic starts of difficulty 1, which choose their map and stage.
    # Between them they run many of the handlers that a whole sweep reaches. Map
    # 2 draws rain, 16 a scrolling texture, 22 a mirror and 24 a distortion. Map
    # 27 ends with a pooled vertex copy as its last draw.
    add_test(NAME source_synthetic_starts COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/synthetic_starts.py" $<TARGET_FILE:source_disc> "${NGB_DISC_ROOT}"
        --out "${CMAKE_CURRENT_BINARY_DIR}/synthetic-starts" --check --drew-on 22 "mirror strips" --kind default
        --map 2 --map 3 --map 4 --map 14 --map 16 --map 19 --map 20 --map 22 --map 24 --map 25 --map 27)
    # Starts at other places than a map's first entrance: a link's own entrance,
    # a save and a place beside an object that draws bursts. On map 22 the beam of
    # a UFO begins as a strip of two vertices. Object 318 is the pyramid's mirror.
    add_test(NAME source_synthetic_places COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/synthetic_starts.py" $<TARGET_FILE:source_disc> "${NGB_DISC_ROOT}"
        --out "${CMAKE_CURRENT_BINARY_DIR}/synthetic-places" --check --at-place
        --start 1-13-27-13-2 --start 1-4-10-83-saved --start 1-12-22-101-2 --start 1-2-3-204-object-276
        --start 1-13-25-106-object-318)
    # A stage built in part from the next map, while no other map is loaded.
    add_test(NAME source_synthetic_lone_map COMMAND source_disc "${NGB_DISC_ROOT}" --synthetic-start 1 3 4 81 0)
    set_tests_properties(source_synthetic_starts source_synthetic_places source_synthetic_lone_map
        PROPERTIES TIMEOUT 900)
    # The first stage of play, before its first turn. New Game offers only
    # difficulty 1, so the other four are synthetic in the same way.
    foreach(difficulty RANGE 0 4)
        add_test(NAME source_stage_${difficulty} COMMAND source_disc "${NGB_DISC_ROOT}" --stage ${difficulty} "${entry}")
        set_tests_properties(source_stage_${difficulty} PROPERTIES FIXTURES_REQUIRED watched_entry TIMEOUT 300)
    endforeach()
    # New Game to the chapter's prompt, copying at the rate of a window.
    add_test(NAME source_played_chapter COMMAND source_disc "${NGB_DISC_ROOT}" --stage 1 "${entry}")
    set_tests_properties(source_played_chapter PROPERTIES FIXTURES_REQUIRED watched_entry
        ENVIRONMENT "${played_copy}" TIMEOUT 300)
    # Synthetic. The game builds each stage, but the test chooses it.
    foreach(kind pieces records)
        add_test(NAME source_synthetic_${kind} COMMAND source_disc "${NGB_DISC_ROOT}" --synthetic-${kind} "${entry}")
        set_tests_properties(source_synthetic_${kind} PROPERTIES FIXTURES_REQUIRED watched_entry TIMEOUT 300)
    endforeach()
    add_test(NAME source_synthetic_events COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_stops.py" "$<TARGET_FILE:source_disc>" "${NGB_DISC_ROOT}" --events "${entry}")
    set_tests_properties(source_synthetic_events PROPERTIES FIXTURES_REQUIRED watched_entry TIMEOUT 600)
    # Scenes that borrow a map, on the player's map and on another one. Each runs
    # again while a third map takes the frame that is not in play.
    foreach(run scene evict)
        add_test(NAME source_synthetic_${run}_here COMMAND source_disc "${NGB_DISC_ROOT}"
            --synthetic-start 1 1 1 92 saved ${run}-65)
        add_test(NAME source_synthetic_${run}_away COMMAND source_disc "${NGB_DISC_ROOT}"
            --synthetic-start 1 8 20 15 saved ${run}-55)
        set_tests_properties(source_synthetic_${run}_here source_synthetic_${run}_away PROPERTIES
            ENVIRONMENT NGB_TEST_READ_POLLS=2 TIMEOUT 300)
    endforeach()
    set_tests_properties(source_disc source_banks source_models source_motion source_groups source_pieces source_records PROPERTIES TIMEOUT 300)
endif()
