#include "metal/library.h"

#include <stdexcept>
#include <string>

namespace ngb
{

ShaderMode bundled_shaders()
{
#ifdef NGB_BUNDLED_METALLIB
    return ShaderMode::metallib;
#else
    return ShaderMode::source;
#endif
}

static std::runtime_error failure(NSString *path, NSError *error)
{
    auto reason = error.localizedDescription ?: @"Metal library unavailable";
    return std::runtime_error(std::string(path.UTF8String) + ": " +
                              reason.UTF8String);
}

ShaderLibrary::ShaderLibrary(id<MTLDevice> device, NSString *directory,
                             ShaderMode mode)
    : device_(device), directory_(directory ?: NSBundle.mainBundle.resourcePath)
{
    if (mode == ShaderMode::metallib) {
        auto path =
            [directory_ stringByAppendingPathComponent:@"default.metallib"];
        NSError *error = nil;
        compiled_ = [device newLibraryWithURL:[NSURL fileURLWithPath:path]
                                        error:&error];
        if (!compiled_) {
            throw failure(path, error);
        }
    }
}

id<MTLLibrary> ShaderLibrary::compile(NSString *file) const
{
    auto path = [directory_ stringByAppendingPathComponent:file];
    NSError *error = nil;
    auto source = [NSString stringWithContentsOfFile:path
                                            encoding:NSUTF8StringEncoding
                                               error:&error];
    if (!source) {
        throw failure(path, error);
    }
    // newLibraryWithSource has no filesystem include search path.
    for (NSString *name in @[ @"combine.h", @"stages.h" ]) {
        auto header = [directory_ stringByAppendingPathComponent:name];
        auto text = [NSString stringWithContentsOfFile:header
                                              encoding:NSUTF8StringEncoding
                                                 error:&error];
        if (!text) {
            throw failure(header, error);
        }
        auto line = [NSString stringWithFormat:@"#include \"%@\"", name];
        source = [source stringByReplacingOccurrencesOfString:line
                                                   withString:text];
    }
    auto options = [MTLCompileOptions new];
    options.languageVersion = MTLLanguageVersion3_1;
    // Match the offline compiler's -fno-fast-math.
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 150000
    if (@available(macOS 15.0, *)) {
        options.mathMode = MTLMathModeSafe;
        options.mathFloatingPointFunctions =
            MTLMathFloatingPointFunctionsPrecise;
    } else
#endif
    {
        options.fastMathEnabled = NO;
    }
    auto library = [device_ newLibraryWithSource:source
                                         options:options
                                           error:&error];
    if (!library) {
        throw failure(path, error);
    }
    return library;
}

id<MTLLibrary> ShaderLibrary::raster() const
{
    return compiled_ ?: compile(@"raster.metal");
}

id<MTLLibrary> ShaderLibrary::textures() const
{
    return compiled_ ?: compile(@"textures.metal");
}

} // namespace ngb
