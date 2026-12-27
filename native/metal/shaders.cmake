set(shaders "${CMAKE_CURRENT_LIST_DIR}/shaders")
set(ngb_resources "${shaders}/raster.metal" "${shaders}/textures.metal")
set(shader_headers "${shaders}/combine.h" "${shaders}/stages.h")
execute_process(COMMAND xcrun --sdk macosx metal --version
    RESULT_VARIABLE no_metal ERROR_VARIABLE metal_error OUTPUT_QUIET)
execute_process(COMMAND xcrun --sdk macosx --find metallib
    RESULT_VARIABLE no_metallib ERROR_VARIABLE metallib_error OUTPUT_QUIET)
if(no_metal OR no_metallib)
    if(NGB_REQUIRE_METALLIB)
        message(FATAL_ERROR "A packaged build needs the Xcode Metal toolchain\n"
            "${metal_error}${metallib_error}")
    endif()
    set(shader_mode source)
    list(APPEND ngb_resources ${shader_headers})
    message(STATUS "No offline Metal tools. Compiling bundled MSL at launch")
else()
    set(shader_mode metallib)
    target_compile_definitions(ngb_metal PRIVATE NGB_BUNDLED_METALLIB=1)
    foreach(source IN LISTS ngb_resources)
        get_filename_component(name "${source}" NAME_WE)
        set(air "${CMAKE_CURRENT_BINARY_DIR}/${name}.air")
        add_custom_command(OUTPUT "${air}"
            COMMAND xcrun --sdk macosx metal -c -std=metal3.1 -fno-fast-math
                "-mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}"
                -MMD -MF "${air}.d" "${source}" -o "${air}"
            DEPENDS "${source}" ${shader_headers} DEPFILE "${air}.d" VERBATIM)
        list(APPEND objects "${air}")
    endforeach()
    set(ngb_resources "${CMAKE_CURRENT_BINARY_DIR}/default.metallib")
    add_custom_command(OUTPUT "${ngb_resources}"
        COMMAND xcrun --sdk macosx metallib ${objects} -o "${ngb_resources}"
        DEPENDS ${objects} VERBATIM)
endif()
