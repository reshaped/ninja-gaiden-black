#ifndef NGB_TESTS_METAL_H
#define NGB_TESTS_METAL_H

#include "metal/library.h"

#include <cstdio>
#include <string_view>

struct ShaderInput {
    NSString *directory;
    ngb::ShaderMode mode;

    bool parse(int argc, char **argv)
    {
        if (argc != 3) {
            return false;
        }
        // Only an explicit development probe may override the format the
        // application expects. A mismatched package must fail before drawing.
        std::string_view requested(argv[2]);
        mode = ngb::bundled_shaders();
        auto packaged =
            mode == ngb::ShaderMode::metallib ? "metallib" : "source";
        if (requested == "development") {
            mode = ngb::ShaderMode::source;
        } else if (requested != packaged) {
            std::fprintf(stderr, "Expected %s shaders, got %s\n", packaged,
                         argv[2]);
            return false;
        }
        directory = [NSString stringWithUTF8String:argv[1]];
        std::fprintf(stderr, "Metal shaders (%s) in %s\n", argv[2], argv[1]);
        return directory != nil;
    }
};

#endif
