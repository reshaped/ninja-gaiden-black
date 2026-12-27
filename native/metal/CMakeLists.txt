# Standalone raster consumer from the frozen comparison. No game or
# comparison devices are dependencies of these two libraries.
if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET 14.0)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_OBJCXX_STANDARD 20)
set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
set(CMAKE_OBJCXX_EXTENSIONS OFF)
add_compile_options(-Wall -Wextra -fno-fast-math -ffp-contract=off
                    "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")

add_library(ngb_frame STATIC ../frame/frame.cpp)
target_include_directories(ngb_frame PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_compile_features(ngb_frame PUBLIC cxx_std_20)
# Every number of every vertex is checked. Unoptimized, that more than doubles
# the time of a Debug run that builds a picture on every turn.
target_compile_options(ngb_frame PRIVATE "$<$<CONFIG:Debug>:-O1>")
add_library(ngb_metal STATIC library.mm quality.cpp renderer.mm textures.mm)
target_link_libraries(ngb_metal PUBLIC ngb_frame "-framework Metal"
    "-framework QuartzCore" "-framework Foundation")
include(shaders.cmake)
add_custom_target(ngb_shaders DEPENDS ${ngb_resources})
add_dependencies(ngb_metal ngb_shaders)

add_executable(frame_lifetime ../tests/renderer.cpp)
target_link_libraries(frame_lifetime PRIVATE ngb_frame)
target_compile_options(frame_lifetime PRIVATE -UNDEBUG)
add_test(NAME frame_lifetime COMMAND frame_lifetime)

add_library(ngb_window STATIC ../mac/window.mm)
target_link_libraries(ngb_window PUBLIC ngb_metal ngb_audio ngb_controllers ngb_display_wake
    "-framework AppKit")
add_executable(picture_quality ../tests/quality.cpp)
target_link_libraries(picture_quality PRIVATE ngb_metal)
target_compile_options(picture_quality PRIVATE -UNDEBUG)
add_test(NAME picture_quality COMMAND picture_quality)

if(NGB_DISC_ROOT)
    add_library(picture_metal STATIC ../tests/picture_metal.mm ../tests/video_recorder.mm)
    target_link_libraries(picture_metal PUBLIC ngb_window
        "-framework CoreGraphics" "-framework ImageIO" "-framework AVFoundation"
        "-framework CoreMedia" "-framework CoreVideo")
endif()

add_executable(raster_device ../tests/renderer_metal.mm)
target_link_libraries(raster_device PRIVATE ngb_metal)
target_compile_options(raster_device PRIVATE -UNDEBUG)
if(shader_mode STREQUAL "metallib")
    set(shader_directory "${CMAKE_CURRENT_BINARY_DIR}")
else()
    set(shader_directory "${shaders}")
endif()
add_test(NAME raster_device COMMAND raster_device "${shader_directory}" "${shader_mode}")
set_tests_properties(raster_device PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300)
# Metal checks each pass as well. A load of depth that nobody kept can look right.
# The virtual GPU of GitHub's Macs has no white border for a sampler, as every
# Apple silicon Mac has, and the checks would end the test there.
if(NOT "$ENV{GITHUB_ACTIONS}" STREQUAL "true")
    set_tests_properties(raster_device PROPERTIES ENVIRONMENT "MTL_DEBUG_LAYER=1")
endif()
add_executable(fine_textures ../tests/fine_textures.mm)
target_link_libraries(fine_textures PRIVATE ngb_metal)
target_compile_options(fine_textures PRIVATE -UNDEBUG)
add_test(NAME fine_textures COMMAND fine_textures "${shader_directory}" "${shader_mode}")
set_tests_properties(fine_textures PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
set(ngb_shader_directory "${shader_directory}" PARENT_SCOPE)
set(ngb_resources "${ngb_resources}" PARENT_SCOPE)
