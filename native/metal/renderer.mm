// a single queue orders game pictures, their readbacks and display copies
#include "metal/renderer.h"
#include "metal/textures.h"
#include "metal/shaders/raster.metal"

#import <QuartzCore/CABase.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>
#include <utility>

namespace ngb
{
namespace
{

using namespace frame;
using Buffer = id<MTLBuffer>;
using Commands = id<MTLCommandBuffer>;
using Surface = id<MTLTexture>;
using Pipeline = id<MTLRenderPipelineState>;

static_assert(sizeof(RasterUniforms) == 448);
static_assert(sizeof(Vertex) == 92);
static_assert(offsetof(Vertex, u) == 12);
static_assert(offsetof(Vertex, color) == 20);
static_assert(offsetof(Vertex, nx) == 36);
static_assert(offsetof(Vertex, rhw) == 48);
static_assert(offsetof(Vertex, mask_u) == 52);
static_assert(offsetof(Vertex, extra_uv) == 60);
static_assert(offsetof(Vertex, specular) == 76);

constexpr auto color_format = MTLPixelFormatBGRA8Unorm;
constexpr auto depth_format = MTLPixelFormatDepth32Float_Stencil8;
constexpr auto sampled =
    MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
constexpr auto albedo_format = MTLPixelFormatRGBA8Unorm;

// How much denser than its frame says a depth pass is under a dense picture.
constexpr unsigned dense_depths = 2;

std::runtime_error failure(const char *operation, NSError *error)
{
    if (error) {
        return std::runtime_error(std::string(operation) + ": " +
                                  error.localizedDescription.UTF8String);
    }
    return std::runtime_error(operation);
}

void wait(Commands buffer)
{
    if (!buffer) {
        return;
    }
    if (buffer.status < MTLCommandBufferStatusCompleted) {
        [buffer waitUntilCompleted];
    }
    if (buffer.status != MTLCommandBufferStatusCompleted) {
        throw failure("Metal command failed", buffer.error);
    }
}

enum class Pass {
    raster,
    depth,
    cut_depth,
    display,
    fitted_display,
    stencil,
    average,
    antialias
};

id<MTLFunction> required_function(id<MTLLibrary> library, NSString *name)
{
    auto function = [library newFunctionWithName:name];
    if (!function) {
        throw std::runtime_error("missing Metal function " +
                                 std::string(name.UTF8String));
    }
    return function;
}

Pipeline pipeline(id<MTLDevice> device, id<MTLLibrary> library, Pass pass,
                  Blend blend = Blend::opaque,
                  BlendOperation operation = BlendOperation::add,
                  unsigned samples = 1, bool tested = false)
{
    auto descriptor = [MTLRenderPipelineDescriptor new];
    descriptor.rasterSampleCount = samples;
    bool display = pass == Pass::display || pass == Pass::fitted_display ||
                   pass == Pass::average || pass == Pass::antialias;
    NSString *vertex = display ? @"ngb_present_vertex" : @"ngb_vertex";
    NSString *fragment =
        pass == Pass::antialias        ? @"ngb_antialias"
        : pass == Pass::average        ? @"ngb_average"
        : pass == Pass::fitted_display ? @"ngb_present_fitted"
        : display                      ? @"ngb_present_fragment"
        : tested || pass == Pass::cut_depth || pass == Pass::stencil
            ? @"ngb_tested"
            : @"ngb_fragment";
    descriptor.vertexFunction = required_function(library, vertex);
    auto target = descriptor.colorAttachments[0];
    if (pass == Pass::depth) {
        // No color target and nothing to cut out, so there is no fragment.
        descriptor.label = @"Depth pass";
    } else {
        descriptor.label = fragment;
        descriptor.fragmentFunction = required_function(library, fragment);
        if (pass != Pass::cut_depth) {
            target.pixelFormat = color_format;
        }
    }
    if (!display) {
        descriptor.depthAttachmentPixelFormat = depth_format;
        descriptor.stencilAttachmentPixelFormat = depth_format;
    }
    if (pass == Pass::stencil) {
        target.writeMask = MTLColorWriteMaskNone;
    }
    if (blend != Blend::opaque) {
        target.blendingEnabled = YES;
        target.sourceRGBBlendFactor =
            (blend == Blend::one_add || blend == Blend::premultiplied)
                ? MTLBlendFactorOne
                : MTLBlendFactorSourceAlpha;
        if (blend == Blend::constant || blend == Blend::constant_add) {
            target.sourceRGBBlendFactor = MTLBlendFactorBlendColor;
        } else if (blend == Blend::constant_alpha) {
            target.sourceRGBBlendFactor = MTLBlendFactorBlendAlpha;
        }
        // D3D8 applies the selected factors and operation to alpha too.
        // The uncorrected result is observable in the capture buffers.
        target.sourceAlphaBlendFactor =
            target.sourceRGBBlendFactor == MTLBlendFactorBlendColor
                ? MTLBlendFactorBlendAlpha
                : target.sourceRGBBlendFactor;
        if (blend == Blend::invert) {
            target.sourceRGBBlendFactor =
                MTLBlendFactorOneMinusDestinationColor;
            target.sourceAlphaBlendFactor =
                MTLBlendFactorOneMinusDestinationAlpha;
        }
        target.destinationRGBBlendFactor =
            (blend == Blend::alpha || blend == Blend::premultiplied ||
             blend == Blend::constant || blend == Blend::invert)
                ? MTLBlendFactorOneMinusSourceAlpha
                : MTLBlendFactorOne;
        if (blend == Blend::constant_alpha) {
            target.destinationRGBBlendFactor = MTLBlendFactorOneMinusBlendAlpha;
        }
        if (blend == Blend::shade) {
            target.sourceRGBBlendFactor = MTLBlendFactorOneMinusSourceColor;
            target.sourceAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
            target.destinationRGBBlendFactor = MTLBlendFactorSourceColor;
        }
        target.destinationAlphaBlendFactor =
            target.destinationRGBBlendFactor == MTLBlendFactorSourceColor
                ? MTLBlendFactorSourceAlpha
                : target.destinationRGBBlendFactor;
        if (operation == BlendOperation::reverse_subtract) {
            target.rgbBlendOperation = MTLBlendOperationReverseSubtract;
            target.alphaBlendOperation = MTLBlendOperationReverseSubtract;
        }
    }
    NSError *error = nil;
    auto result = [device newRenderPipelineStateWithDescriptor:descriptor
                                                         error:&error];
    if (!result) {
        throw failure("cannot build render pipeline", error);
    }
    return result;
}

struct StencilMode {
    MTLCompareFunction compare;
    MTLStencilOperation pass;
    uint32_t mask;
};

StencilMode stencil_mode(Stencil mode)
{
    switch (mode) {
    case Stencil::keep:
        return {MTLCompareFunctionAlways, MTLStencilOperationKeep, 3};
    case Stencil::replace:
        return {MTLCompareFunctionAlways, MTLStencilOperationReplace, 3};
    case Stencil::invert:
        return {MTLCompareFunctionLessEqual, MTLStencilOperationInvert, 3};
    case Stencil::equal_zero:
        return {MTLCompareFunctionEqual, MTLStencilOperationZero, 3};
    case Stencil::equal:
        return {MTLCompareFunctionEqual, MTLStencilOperationKeep, 255};
    case Stencil::replace_all:
        return {MTLCompareFunctionAlways, MTLStencilOperationReplace, 255};
    case Stencil::equal_zero_all:
        return {MTLCompareFunctionEqual, MTLStencilOperationZero, 255};
    case Stencil::mark:
        return {MTLCompareFunctionAlways, MTLStencilOperationReplace, 0x80};
    case Stencil::unmarked:
        return {MTLCompareFunctionNotEqual, MTLStencilOperationKeep, 0x80};
    case Stencil::count:
        break;
    }
    throw std::invalid_argument("invalid stencil mode");
}

struct Pipelines {
    // How draws fill a pixel, at one place or at several.
    struct Raster {
        // by whether the function can leave out a pixel
        Pipeline blend[2][int(BlendOperation::count)][int(Blend::count)];
        Pipeline stencil;
    };
    ShaderLibrary shaders;
    id<MTLLibrary> library;
    std::map<unsigned, Raster> raster; // by the number of places
    Pipeline depth_only;
    Pipeline cut_depth;
    Pipeline display;
    Pipeline fitted_display;
    Pipeline average;
    Pipeline antialias;
    RenderQuality quality{};
    id<MTLDepthStencilState> depth[2][2][unsigned(Stencil::count)];
    id<MTLDepthStencilState> on_marked; // where either low bit is set
    id<MTLSamplerState> sampler[6][3][3]; // by filter, mips and address
    id<MTLSamplerState> compare[2]; // State::receiver, by filter

    void prepare(unsigned samples)
    {
        if (raster.contains(samples)) {
            return;
        }
        auto device = library.device;
        Raster made;
        for (int i = 0; i < 2 * int(Blend::count); ++i) {
            const bool tested = i % 2;
            const auto blend = Blend(i / 2);
            const auto make = [&](BlendOperation operation) {
                return pipeline(device, library, Pass::raster, blend, operation,
                                samples, tested);
            };
            auto &by_operation = made.blend[tested];
            auto &add = by_operation[int(BlendOperation::add)][int(blend)];
            add = make(BlendOperation::add);
            by_operation[int(BlendOperation::reverse_subtract)][int(blend)] =
                blend == Blend::opaque ? add
                                       : make(BlendOperation::reverse_subtract);
        }
        made.stencil = pipeline(device, library, Pass::stencil, Blend::opaque,
                                BlendOperation::add, samples);
        raster.emplace(samples, made);
    }

    Pipelines(id<MTLDevice> device, NSString *path, ShaderMode mode)
        : shaders(device, path, mode), library(shaders.raster())
    {
        prepare(1);
        depth_only = pipeline(device, library, Pass::depth);
        cut_depth = pipeline(device, library, Pass::cut_depth);
        display = pipeline(device, library, Pass::display);
        fitted_display = pipeline(device, library, Pass::fitted_display);
        average = pipeline(device, library, Pass::average);
        antialias = pipeline(device, library, Pass::antialias);
        for (int i = 0; i < 2; ++i) {
            for (int j = 0; j < 2; ++j) {
                auto d = [MTLDepthStencilDescriptor new];
                d.depthWriteEnabled = j;
                d.depthCompareFunction =
                    i ? MTLCompareFunctionLessEqual : MTLCompareFunctionAlways;
                for (unsigned k = 0; k < unsigned(Stencil::count); ++k) {
                    const auto mode = stencil_mode(Stencil(k));
                    auto state = [MTLStencilDescriptor new];
                    state.stencilCompareFunction = mode.compare;
                    state.depthStencilPassOperation = mode.pass;
                    state.readMask = state.writeMask = mode.mask;
                    d.frontFaceStencil = d.backFaceStencil = state;
                    depth[i][j][k] =
                        [device newDepthStencilStateWithDescriptor:d];
                    if (!depth[i][j][k]) {
                        throw std::runtime_error("cannot create depth state");
                    }
                }
            }
        }
        auto marked = [MTLStencilDescriptor new];
        marked.stencilCompareFunction = MTLCompareFunctionNotEqual;
        marked.readMask = 3;
        auto layer = [MTLDepthStencilDescriptor new];
        layer.depthCompareFunction = MTLCompareFunctionLessEqual;
        layer.frontFaceStencil = layer.backFaceStencil = marked;
        on_marked = [device newDepthStencilStateWithDescriptor:layer];
        if (!on_marked) {
            throw std::runtime_error("cannot create layer state");
        }
        for (int i = 0; i < 6; ++i) {
            constexpr MTLSamplerMipFilter mips[] = {
                MTLSamplerMipFilterNotMipmapped, MTLSamplerMipFilterNearest,
                MTLSamplerMipFilterLinear};
            constexpr MTLSamplerAddressMode modes[] = {
                MTLSamplerAddressModeClampToEdge, MTLSamplerAddressModeRepeat,
                MTLSamplerAddressModeMirrorRepeat};
            for (int j = 0; j < 9; ++j) {
                auto s = [MTLSamplerDescriptor new];
                s.sAddressMode = s.tAddressMode = modes[j % 3];
                s.mipFilter = mips[j / 3];
                s.maxAnisotropy = i > 1 ? 1U << (i - 1) : 1;
                s.minFilter = s.magFilter = i ? MTLSamplerMinMagFilterLinear
                                              : MTLSamplerMinMagFilterNearest;
                auto &made = sampler[i][j / 3][j % 3];
                made = [device newSamplerStateWithDescriptor:s];
                if (!made) {
                    throw std::runtime_error("cannot create sampler");
                }
            }
        }
        for (int i = 0; i < 2; ++i) {
            auto s = [MTLSamplerDescriptor new];
            s.sAddressMode = s.tAddressMode =
                MTLSamplerAddressModeClampToBorderColor;
            s.borderColor = MTLSamplerBorderColorOpaqueWhite;
            // The point's depth goes on the left of this one.
            s.compareFunction = MTLCompareFunctionLessEqual;
            s.minFilter = s.magFilter = i ? MTLSamplerMinMagFilterLinear
                                          : MTLSamplerMinMagFilterNearest;
            compare[i] = [device newSamplerStateWithDescriptor:s];
            if (!compare[i]) {
                throw std::runtime_error("cannot create depth sampler");
            }
        }
    }
};

Surface texture(id<MTLDevice> device, uint32_t width, uint32_t height,
                MTLPixelFormat format, MTLTextureUsage usage, NSString *label,
                MTLStorageMode storage = MTLStorageModePrivate,
                NSUInteger levels = 1, NSUInteger samples = 1)
{
    auto d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                width:width
                                                               height:height
                                                            mipmapped:NO];
    if (samples > 1) {
        d.textureType = MTLTextureType2DMultisample;
        d.sampleCount = samples;
    }
    d.storageMode = storage;
    d.mipmapLevelCount = levels;
    d.usage = usage;
    Surface image = [device newTextureWithDescriptor:d];
    if (!image) {
        throw std::runtime_error("cannot allocate Metal texture");
    }
    image.label = label;
    return image;
}

struct Uploads {
    // the cache can forget a version as soon as its CPU owner dies. commands
    // retain their exact GPU textures independently, including display reads
    // Subobjects can share an owner. Conversely, an address can be reused
    // by a new allocation before the expired entry is discarded.
    template <class T> struct Key {
        std::weak_ptr<const T> owner;
        const T *address;

        Key(const std::shared_ptr<const T> &asset)
            : owner(asset), address(asset.get())
        {
        }

        bool operator<(const Key &other) const
        {
            if (address != other.address) {
                return std::less<>{}(address, other.address);
            }
            return owner.owner_before(other.owner);
        }
    };
    using Images = std::map<Key<Image>, Surface>;
    Images images;
    struct Enlarged {
        uint64_t since; // the picture that showed the image first
        bool tried = false;
        Enlargement larger{};
    };
    std::map<std::pair<Key<Image>, Address>, Enlarged> enlarged;
    const FineTextures *fine = nullptr; // when the quality asks for them
    uint64_t picture = 0;
    unsigned share = 0;
    Texture white_image =
        make_texture(1, 1, std::array<uint8_t, 4>{255, 255, 255, 255});

    void discard_unused()
    {
        std::erase_if(images, [](const auto &entry) {
            return entry.first.owner.expired();
        });
        std::erase_if(enlarged, [](const auto &entry) {
            return entry.first.first.owner.expired();
        });
    }

    // Call this once for each picture of the game.
    void begin(const FineTextures *textures)
    {
        discard_unused();
        fine = textures;
        ++picture;
        // A turn of the camera brings up to about thirty new images at once,
        // and they are sharp from the start. A room can bring more than a
        // hundred, which would hold its first picture up.
        share = 32;
        if (!fine) {
            enlarged.clear();
        }
    }

    // The image of a stage at twice its size, or nil. One that the game has
    // written over may soon change again. It waits, so that it does not
    // flicker between soft and sharp.
    Surface larger(id<MTLCommandQueue> queue, const State &s, size_t stage)
    {
        if (!fine || !shows_picture(s, stage)) {
            return nil;
        }
        const auto &image = stage ? s.layers[stage - 1] : s.texture;
        const auto address = s.stage_address[stage].value_or(s.address);
        auto &entry = enlarged.try_emplace({image, address}, Enlarged{picture})
                          .first->second;
        constexpr uint64_t settled = 8;
        const bool waits =
            image->version.revision > 1 && picture - entry.since < settled;
        if (!entry.tried && !waits && share) {
            --share;
            entry.larger =
                fine->enlarge(queue, get(queue.device, image), address);
            entry.tried = true;
            images.erase(image);
        }
        return entry.larger.get();
    }

    Surface get(id<MTLDevice> device, const Texture &binding)
    {
        const auto &image = binding ? binding : white_image;
        auto found = images.find(image);
        if (found != images.end()) {
            return found->second;
        }
        // Sampling never goes past the last level that the image brings.
        auto result =
            texture(device, image->width, image->height, albedo_format,
                    MTLTextureUsageShaderRead, @"Texture upload",
                    MTLStorageModeShared, image->mips.size() + 1);
        uint32_t width = image->width;
        uint32_t height = image->height;
        for (NSUInteger i = 0; i <= image->mips.size(); ++i) {
            auto &pixels = i ? image->mips[i - 1] : image->rgba;
            [result replaceRegion:MTLRegionMake2D(0, 0, width, height)
                      mipmapLevel:i
                        withBytes:pixels.data()
                      bytesPerRow:width * 4];
            width = std::max(1U, width / 2);
            height = std::max(1U, height / 2);
        }
        images.emplace(image, result);
        return result;
    }
};

// What outlasts a submission. Each has a copy of its own until its command
// buffer is committed, so a rejected frame cannot replace the last picture.
struct Histories {
    uint64_t revision = 0; // of the last picture
    Surface shown = nil;
    // The images of finished pictures that a later frame can still ask for.
    std::map<Uploads::Key<Frame>, Surface> pictures;
    // The images that frames keep for later ones.
    std::map<std::weak_ptr<const Capture>, Surface, std::owner_less<>> kept;

    void discard_unused()
    {
        std::erase_if(pictures, [](const auto &entry) {
            return entry.first.owner.expired();
        });
        std::erase_if(kept,
                      [](const auto &entry) { return entry.first.expired(); });
    }

    Surface last() const
    {
        if (!shown) {
            throw std::logic_error("no picture before the first submission");
        }
        return shown;
    }
};

// Draw all of an image into another, by one of these two.
void resample(Commands commands, Surface source, Surface target,
              const Pipelines &pipelines, Pass by)
{
    auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
    auto color = pass.colorAttachments[0];
    color.texture = target;
    color.loadAction = MTLLoadActionDontCare;
    color.storeAction = MTLStoreActionStore;
    auto encoder = [commands renderCommandEncoderWithDescriptor:pass];
    if (!encoder) {
        throw std::runtime_error("cannot create resampling encoder");
    }
    if (by == Pass::average) {
        encoder.label = @"Averaged picture";
        [encoder setRenderPipelineState:pipelines.average];
        const float size[] = {float(target.width), float(target.height)};
        [encoder setFragmentBytes:size length:sizeof(size) atIndex:0];
    } else {
        encoder.label = @"World edge resolve";
        [encoder setRenderPipelineState:pipelines.antialias];
    }
    [encoder setFragmentTexture:source atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle
                vertexStart:0
                vertexCount:3];
    [encoder endEncoding];
}

void copy_picture(Commands commands, Surface source, Surface target)
{
    auto copy = [commands blitCommandEncoder];
    if (!copy) {
        throw std::runtime_error("cannot create snapshot encoder");
    }
    copy.label = @"Freeze picture";
    [copy copyFromTexture:source toTexture:target];
    [copy endEncoding];
}

// Whether a pass begins as a copy of the screen, at a size of its own. The
// glow's passes also take neighbors by whole texels, and so their look depends
// on the size.
bool copies_screen(const Frame &frame)
{
    const auto draws = frame.draws();
    return frame.reads_outer() && !draws.empty() && draws[0].state.screen &&
           draws[0].state.snapshot &&
           std::ranges::none_of(draws, [](const auto &draw) {
               return draw.state.screen_filter.has_value();
           });
}

// How many pixels the images of a submission have.
struct Grid {
    Extent frame; // of the outermost frame
    Extent drawn; // for that one

    // The game shows its copies of the screen in trails, in heat and over a
    // whole picture. They stay as coarse beside the picture as they were.
    Extent of(const Frame &pass) const
    {
        const Extent own{pass.width(), pass.height()};
        return own == frame || copies_screen(pass) ? scaled(own) : own;
    }

    // The size at which a pass takes an image whose frame has so many pixels.
    // One linear sample covers two texels each way. Where a pixel of the pass
    // spans more of them, it gets the average of its whole area instead.
    Extent read_by(const Frame &pass, Extent own, Extent image) const
    {
        const Extent reader{pass.width(), pass.height()};
        if (of(pass) == reader) {
            return own;
        }
        const bool fits =
            own.width <= 2 * reader.width && own.height <= 2 * reader.height;
        return fits ? image
                    : scaled({std::min(own.width, reader.width),
                              std::min(own.height, reader.height)});
    }

    Extent scaled(Extent own) const
    {
        const auto share = [](uint32_t n, uint32_t to, uint32_t from) {
            return uint32_t((uint64_t(n) * to + from / 2) / from);
        };
        return {share(own.width, drawn.width, frame.width),
                share(own.height, drawn.height, frame.height)};
    }
};

// The images that pictures are drawn into. A new one of the display's size
// costs more than many a pass, so each serves again as soon as no later frame,
// no command and no display copy can ask for it.
class Images
{
    struct Entry {
        Surface image;
        Extent frame; // the pixels that its frame has
        MTLTextureUsage usage;
        uint64_t used; // the last submission that could reach it
        std::vector<Surface> averages{}; // of a finished sharp image
        std::weak_ptr<const void> shown{};
    };
    std::vector<Entry> entries;
    uint64_t submission = 0;
    size_t made = 0;
    id<MTLDevice> device;

    Entry *find(Surface image)
    {
        const auto found = std::ranges::find_if(
            entries, [&](const Entry &e) { return e.image == image; });
        return found == entries.end() ? nullptr : &*found;
    }

    void reach(Surface image)
    {
        if (auto *entry = image ? find(image) : nullptr) {
            entry->used = submission;
            for (Surface average : entry->averages) {
                find(average)->used = submission;
            }
        }
    }

    // Earlier submissions may still draw into it or read it. The queue puts
    // them first, but it does not know of a display copy to come.
    bool free(const Entry &entry) const
    {
        return entry.used < submission && entry.shown.expired();
    }

  public:
    explicit Images(id<MTLDevice> device) : device(device)
    {
    }

    size_t allocations() const
    {
        return made;
    }

    // Call this before a submission draws, with everything that it can read.
    void begin(const Histories &history)
    {
        ++submission;
        reach(history.shown);
        for (const auto &[key, image] : history.pictures) {
            reach(image);
        }
        for (const auto &[key, image] : history.kept) {
            reach(image);
        }
        // One that nobody took for a while had the size of an older window, or
        // belonged to a menu.
        std::erase_if(entries, [&](const Entry &entry) {
            return free(entry) && entry.used + 4 <= submission;
        });
    }

    // What it holds is not known.
    Surface take(Extent frame, Extent size, MTLPixelFormat format,
                 MTLTextureUsage usage, NSString *label, unsigned samples = 1,
                 MTLStorageMode storage = MTLStorageModePrivate)
    {
        for (auto &entry : entries) {
            Surface image = entry.image;
            if (free(entry) && image.width == size.width &&
                image.height == size.height && image.pixelFormat == format &&
                image.sampleCount == samples && image.storageMode == storage &&
                entry.usage == usage) {
                entry.frame = frame;
                entry.used = submission;
                entry.averages.clear();
                image.label = label;
                return image;
            }
        }
        Surface image = texture(device, size.width, size.height, format, usage,
                                label, storage, 1, samples);
        entries.push_back({image, frame, usage, submission});
        ++made;
        return image;
    }

    // Until this is gone, a display copy can read the image.
    std::shared_ptr<const void> show(Surface image)
    {
        auto *entry = find(image);
        if (!entry) {
            return nullptr;
        }
        auto held = entry->shown.lock();
        if (!held) {
            held = std::make_shared<const int>();
            entry->shown = held;
        }
        return held;
    }

    // A pass takes few samples of a large image, as the game's smaller images
    // do. It would miss most of a sharp one, and so it gets the average of an
    // area for each pixel. Without a size that is each one of the frame.
    Surface average(Commands commands, Surface image,
                    const Pipelines &pipelines, std::optional<Extent> size = {})
    {
        const auto *entry = image ? find(image) : nullptr;
        if (!entry) {
            return image;
        }
        const auto frame = entry->frame;
        const auto [width, height] = size.value_or(frame);
        if (image.width <= width && image.height <= height) {
            return image;
        }
        auto small = take(frame, {width, height}, color_format, sampled,
                          @"Averaged picture");
        resample(commands, image, small, pipelines, Pass::average);
        return small;
    }

    // An image that nothing draws into any more, as a pass takes it.
    Surface finished(Commands commands, Surface image,
                     const Pipelines &pipelines, const Grid &grid,
                     const Frame &reader)
    {
        const auto *entry = image ? find(image) : nullptr;
        if (!entry) {
            return image;
        }
        const auto size =
            grid.read_by(reader, entry->frame,
                         {uint32_t(image.width), uint32_t(image.height)});
        for (Surface made : entry->averages) {
            if (made.width == size.width && made.height == size.height) {
                find(made)->used = submission;
                return made;
            }
        }
        auto small = average(commands, image, pipelines, size);
        if (small != image) {
            find(image)->averages.push_back(small);
        }
        return small;
    }
};

struct Attachments {
    Surface color;
    Surface places = nil; // each place in each pixel, averaged into color
    Surface depth;

    Attachments(Images &images, const Frame &frame, Extent size,
                unsigned samples)
    {
        const Extent whole{frame.width(), frame.height()};
        auto make = [&](MTLPixelFormat format, MTLTextureUsage usage,
                        NSString *label, unsigned count = 1) {
            return images.take(whole, size, format, usage, label, count);
        };
        color = make(color_format, sampled, @"Picture");
        if (samples > 1) {
            places = make(color_format, MTLTextureUsageRenderTarget,
                          @"Places of the picture", samples);
        }
        depth =
            make(depth_format, MTLTextureUsageRenderTarget, @"Depth", samples);
    }

    // The first pass begins with a clear. known says whether the depth image
    // still holds what the pass before left there. used says whether a later
    // pass will look at it, and more whether one draws at the same places.
    MTLRenderPassDescriptor *pass(const Clear *clear, bool known, bool used,
                                  bool more)
    {
        auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
        auto c = pass.colorAttachments[0];
        c.texture = color;
        c.loadAction = clear ? MTLLoadActionClear : MTLLoadActionLoad;
        c.storeAction = MTLStoreActionStore;
        if (places) {
            c.texture = places;
            c.resolveTexture = color;
            c.storeAction = more ? MTLStoreActionStoreAndMultisampleResolve
                                 : MTLStoreActionMultisampleResolve;
        }
        const auto load = clear   ? MTLLoadActionClear
                          : known ? MTLLoadActionLoad
                                  : MTLLoadActionDontCare;
        const auto store = used ? MTLStoreActionStore : MTLStoreActionDontCare;
        pass.depthAttachment.texture = depth;
        pass.depthAttachment.loadAction = load;
        pass.depthAttachment.storeAction = store;
        pass.stencilAttachment.texture = depth;
        pass.stencilAttachment.loadAction = load;
        pass.stencilAttachment.storeAction = store;
        if (clear) {
            const auto fill = *clear->color;
            c.clearColor =
                MTLClearColorMake(fill[0], fill[1], fill[2], fill[3]);
            pass.depthAttachment.clearDepth = clear->depth;
            pass.stencilAttachment.clearStencil = clear->stencil;
        }
        return pass;
    }
};

// collect all frame-local vertices and indices in one shared upload. all
// offsets are multiples of four, including odd triangle strip lengths
struct TransientArena {
    Buffer buffer = nil;
    size_t offset = 0;
    size_t requested = 0; // all passes of this submission, including spills
    size_t high_water = 0;
    size_t allocations = 0;
};

// Whether a stage hides its picture where the texture is clear.
constexpr bool scaled_by_texture(Combine alpha)
{
    switch (alpha) {
    case Combine::texture:
    case Combine::modulate:
    case Combine::texture_factor:
    case Combine::texture_diffuse:
    case Combine::modulate_2x:
    case Combine::modulate_4x:
    case Combine::texture_factor_2x:
        return true;
    default:
        return false;
    }
}

// Whether an operation reads what the stage before it left.
bool takes_current(Combine c)
{
    switch (c) {
    case Combine::texture:
    case Combine::factor:
    case Combine::diffuse:
    case Combine::texture_factor:
    case Combine::texture_diffuse:
    case Combine::texture_factor_2x:
        return false;
    default:
        return true;
    }
}

// The game lays flat pictures side by side, some with a gap or an overlap that
// is narrower than its pixels. No center of a pixel lies there, but a dense
// picture has some. So there each covers the pixels that it covers in the
// game's own picture, and what it shows stays in its place.
void cover_whole_pixels(std::array<Vertex, 4> &corners)
{
    const auto from = corners;
    for (size_t i = 0; i < from.size(); ++i) {
        const auto &corner = from[i];
        const Vertex *across = nullptr, *down = nullptr;
        for (const auto &other : from) {
            if (other.y == corner.y && other.x != corner.x) {
                across = &other;
            } else if (other.x == corner.x && other.y != corner.y) {
                down = &other;
            }
        }
        // A thin line would get another weight or be gone.
        constexpr float thin = 2;
        if (!across || !down || std::abs(across->x - corner.x) < thin ||
            std::abs(down->y - corner.y) < thin) {
            corners = from;
            return;
        }
        auto &moved = corners[i];
        moved.x = std::ceil(corner.x - 0.5F);
        moved.y = std::ceil(corner.y - 0.5F);
        const float right = (moved.x - corner.x) / (across->x - corner.x);
        const float below = (moved.y - corner.y) / (down->y - corner.y);
        const auto follow = [&](auto member) {
            const float here = member(corner);
            member(moved) = here + (member(*across) - here) * right +
                            (member(*down) - here) * below;
        };
        follow([](auto &v) -> auto & { return v.u; });
        follow([](auto &v) -> auto & { return v.v; });
        follow([](auto &v) -> auto & { return v.mask_u; });
        follow([](auto &v) -> auto & { return v.mask_v; });
        for (size_t j = 0; j < corner.extra_uv.size(); ++j) {
            follow([j](auto &v) -> auto & { return v.extra_uv[j]; });
        }
    }
}

// Many of the game's flat pictures are parts of one image. Between two texels
// a dense picture would mix in the part beside. This is from the center of the
// first texel to that of the last one, across and down.
void keep_to_part(const Draw &draw, float (&area)[4])
{
    const auto &s = draw.state;
    if (!s.screen || s.snapshot || !s.texture || draw.vertices.empty()) {
        constexpr float all = 1.0e6F;
        area[0] = area[1] = -all;
        area[2] = area[3] = all;
        return;
    }
    const auto hold = [&](auto member, uint32_t texels, float &first,
                          float &last) {
        const auto [low, high] =
            std::ranges::minmax(draw.vertices | std::views::transform(member));
        const float middle = (low + high) / 2, half = 0.5F / float(texels);
        first = std::min(low + half, middle);
        last = std::max(high - half, middle);
    };
    hold(&Vertex::u, s.texture->width, area[0], area[2]);
    hold(&Vertex::v, s.texture->height, area[1], area[3]);
}

struct DrawBuffers {
    struct Binding {
        Buffer buffer;
        NSUInteger offset = 0;
    };
    std::vector<Binding> bindings;
    std::vector<std::array<Surface, 4>> textures;
    std::vector<std::array<bool, 4>> large; // by draw and stage
    Surface grain;

    DrawBuffers(Commands commands, const Frame &frame, Uploads &uploads,
                TransientArena &transient, bool dense)
    {
        auto device = commands.device;
        auto allocate = [&](size_t size, NSString *name) {
            Buffer buffer =
                [device newBufferWithLength:size
                                    options:MTLResourceStorageModeShared];
            if (!buffer) {
                throw std::runtime_error("cannot allocate geometry upload");
            }
            buffer.label = name;
            return buffer;
        };
        auto align16 = [](size_t n) { return (n + 15U) & ~size_t(15U); };
        // pack the draws into the in-flight slot's reusable ring arena
        size_t size = 0;
        for (const auto &draw : frame.draws()) {
            auto bytes =
                align16(draw.vertices.size_bytes() + draw.indices.size_bytes());
            if (bytes > device.maxBufferLength - size) {
                throw std::runtime_error("geometry exceeds Metal buffer limit");
            }
            size += bytes;
        }
        Buffer arena = nil;
        size_t offset = 0;
        if (size) {
            size_t start = align16(transient.offset);
            size_t needed = start + size;
            transient.requested += std::min<size_t>(
                size, device.maxBufferLength - transient.requested);
            transient.high_water =
                std::max(transient.high_water, transient.requested);
            const size_t required =
                start == 0 ? std::max(needed, transient.high_water) : needed;
            if (transient.buffer && required <= transient.buffer.length) {
                arena = transient.buffer;
                offset = start;
                transient.offset = needed;
            } else if (start == 0) {
                size_t cap = std::max<size_t>(
                    size * 2, std::max<size_t>(transient.high_water, 262144U));
                cap = std::min<size_t>((cap + 4095U) & ~size_t(4095U),
                                       size_t(device.maxBufferLength));
                transient.buffer =
                    allocate(std::max(size, cap), @"Frame geometry");
                ++transient.allocations;
                arena = transient.buffer;
                offset = 0;
                transient.offset = size;
            } else {
                // A spill counts toward next time's capacity without moving
                // the offset of the current buffer.
                arena = allocate(size, @"Frame geometry spill");
                ++transient.allocations;
                offset = 0;
            }
        }
        bindings.reserve(frame.draws().size());
        textures.reserve(frame.draws().size());
        large.reserve(frame.draws().size());
        grain = uploads.fine ? uploads.fine->grain() : nil;
        for (const auto &draw : frame.draws()) {
            auto out = static_cast<uint8_t *>(arena.contents) + offset;
            std::memcpy(out, draw.vertices.data(), draw.vertices.size_bytes());
            if (std::array<Vertex, 4> corners;
                dense && draw.state.screen &&
                draw.vertices.size() == corners.size()) {
                std::ranges::copy(draw.vertices, corners.begin());
                cover_whole_pixels(corners);
                std::memcpy(out, corners.data(), sizeof(corners));
            }
            if (!draw.indices.empty()) {
                std::memcpy(out + draw.vertices.size_bytes(),
                            draw.indices.data(), draw.indices.size_bytes());
            }
            bindings.push_back({arena, offset});
            offset +=
                align16(draw.vertices.size_bytes() + draw.indices.size_bytes());
            auto &images = textures.emplace_back();
            auto &larger = large.emplace_back();
            for (int j = 0; j < 4; ++j) {
                const auto &s = draw.state;
                images[j] = uploads.larger(commands.commandQueue, s, j);
                larger[j] = images[j] != nil;
                if (!larger[j]) {
                    images[j] =
                        uploads.get(device, j ? s.layers[j - 1] : s.texture);
                }
            }
        }
    }

    // Returns false for a draw that it leaves out.
    bool encode(id<MTLRenderCommandEncoder> encoder, const Frame &frame,
                const Pipelines &pipelines, std::span<const Surface> snapshots,
                size_t i, Pass pass, Extent size, unsigned samples = 1)
    {
        const auto &draw = frame.draws()[i];
        const auto &s = draw.state;
        // Nobody has drawn an image that an unknown frame was to keep.
        auto lost = [&](uint32_t image) {
            return image && !snapshots[image - 1];
        };
        if (lost(s.snapshot) || std::ranges::any_of(s.layer_snapshots, lost)) {
            return false;
        }
        auto pipeline =
            pass == Pass::depth ? pipelines.depth_only : pipelines.cut_depth;
        // How many pixels of the image one of the frame has, each way.
        const float scale =
            std::max(float(size.width) / float(frame.width()),
                     float(size.height) / float(frame.height()));
        if (pass == Pass::raster) {
            const auto &raster = pipelines.raster.at(samples);
            // On the game's pictures the function without a discard gives some
            // pixels a slightly different color, for a reason not known yet.
            // So only a dense picture has it, which needs the speed.
            const bool tested = s.alpha_test || scale == 1;
            pipeline =
                raster.blend[tested][int(s.blend_operation)][int(s.blend)];
            if (s.stencil == Stencil::invert || s.stencil == Stencil::mark ||
                s.counter) {
                pipeline = raster.stencil;
            }
        }
        [encoder setRenderPipelineState:pipeline];
        [encoder
            setDepthStencilState:pipelines.depth[s.depth_test][s.depth_write]
                                                [int(s.stencil)]];
        [encoder setStencilReferenceValue:s.stencil_ref];
        // The game lays light on a rock as a mesh of its own, a little outside
        // the rock's. The part past the rock's outline lit the sky, by less
        // than a pixel of the game's. Both meshes have the mark of what takes
        // a shadow and the sky has none.
        if (scale > 1 && s.blend == Blend::add && !s.screen && s.depth_test &&
            !s.depth_write && s.stencil == Stencil::replace &&
            (s.stencil_ref & 3)) {
            [encoder setDepthStencilState:pipelines.on_marked];
            [encoder setStencilReferenceValue:0];
        }
        // On a buffer of floats Metal's step is the last bit of a triangle's
        // greatest depth. That is a step of 24 bits from a depth of one half
        // on, and half as much or less in front of it.
        // The slopes count between pixels of the frame.
        [encoder setDepthBias:s.depth_offset.steps
                   slopeScale:s.depth_offset.slopes * scale
                        clamp:0];
        const auto &c = s.blend_color;
        [encoder setBlendColorRed:c[0] green:c[1] blue:c[2] alpha:c[3]];
        [encoder setFrontFacingWinding:MTLWindingClockwise];
        [encoder setCullMode:s.cull == Cull::none ? MTLCullModeNone
                                                  : MTLCullModeFront];
        RasterUniforms data{};
        data.world = s.world;
        data.view_projection = s.view_projection;
        data.width = float(frame.width());
        data.height = float(frame.height());
        data.screen = !s.screen ? 0 : scale > 1 ? 2 : 1;
        keep_to_part(draw, data.area);
        data.stage_count = s.stage_count;
        data.bump = s.bump;
        data.projected = s.projector.has_value();
        data.projector = s.projector.value_or(identity);
        data.alpha_cutoff =
            s.alpha_test ? (float(s.alpha_ref) + 0.5F) / 255.0F : -1.0F;
        data.receiver = !s.receiver ? 0 : scale > 1 ? dense_depths : 1;
        data.screen_filter =
            s.screen_filter ? 1 + unsigned(s.screen_filter->kind) : 0;
        data.bend = s.bend ? 1U + s.bend->mirror.has_value() : 0;
        data.divided = s.divided;
        // On the frame's own grid most of these take single texels.
        if (scale > 1 && s.blend == Blend::alpha &&
            (s.screen || !s.depth_test) && !s.bend) {
            // The last stage that does not pass alpha on decides about it.
            for (unsigned j = s.stage_count; j-- > 0;) {
                const auto alpha = s.stages[j].alpha;
                const bool drawn = j ? s.layer_snapshots[j - 1] : s.snapshot;
                if (scaled_by_texture(alpha) && !drawn &&
                    s.stage_filter[j].value_or(s.filter) == Filter::linear) {
                    data.cut_out |= 1U << j;
                }
                if (!takes_current(alpha)) {
                    break;
                }
            }
        }
        if (s.screen_filter) {
            std::ranges::copy(s.screen_filter->numbers, data.numbers);
        }
        if (s.bend) {
            std::ranges::copy(s.bend->matrix, data.numbers);
            data.lod_bias[3] = s.stages[3].lod_bias;
            if (const auto &mirror = s.bend->mirror) {
                std::ranges::copy(mirror->seen, data.seen);
                std::ranges::copy(mirror->share, data.share);
            }
        }
        if (s.receiver) {
            const auto &r = *s.receiver;
            std::copy(r.level.begin(), r.level.end(), data.level);
            std::copy(r.shaded.begin(), r.shaded.end(), data.shaded);
            std::copy(r.lit.begin(), r.lit.end(), data.lit);
        }
        if (s.fog) {
            std::copy(s.fog->color.begin(), s.fog->color.end(), data.fog_color);
            constexpr unsigned of_each_vertex = 4;
            data.fog = s.fog->mode ? s.fog->mode : of_each_vertex;
            data.start = s.fog->start;
            data.end = s.fog->end;
            data.density = s.fog->density;
        }
        for (uint32_t stage = 0; stage < s.stage_count; ++stage) {
            data.lod_bias[stage] = s.stages[stage].lod_bias;
            data.operations[2 * stage] = s.stages[stage].rgb;
            data.operations[2 * stage + 1] = s.stages[stage].alpha;
        }
        std::copy(s.factor.begin(), s.factor.end(), data.factor);
        [encoder setFragmentBytes:&data length:sizeof(data) atIndex:0];
        const auto &binding = bindings[i];
        [encoder setVertexBuffer:binding.buffer
                          offset:binding.offset
                         atIndex:0];
        [encoder setVertexBytes:&data length:sizeof(data) atIndex:1];
        if (s.receiver) {
            [encoder setFragmentTexture:snapshots[s.receiver->depth_image - 1]
                                atIndex:4];
        }
        [encoder
            setFragmentSamplerState:pipelines
                                        .compare[s.filter != Filter::nearest]
                            atIndex:4];
        // Resolve snapshots once for both the raster and secondary passes.
        for (int j = 0; j < 4; ++j) {
            auto slot = j ? s.layer_snapshots[j - 1] : s.snapshot;
            if (slot) {
                textures[i][j] = snapshots[slot - 1];
            }
            [encoder setFragmentTexture:textures[i][j] atIndex:j];
        }
        // Pixels that the game counts are those of the original look.
        const bool own = pass == Pass::cut_depth;
        // Light, smoke and what lies on a surface have no grain.
        const bool grained =
            large[i][0] && !own && s.blend == Blend::opaque && s.depth_write;
        [encoder setFragmentTexture:grained ? grain : nil atIndex:5];
        for (int j = 0; j < 4; ++j) {
            auto between = s.stage_filter[j].value_or(s.filter);
            // The game takes single texels from the map of slopes in hot air.
            // Its own pixels hide that, but these would show each as a block.
            if (s.bend && j == 3 && scale > 1) {
                between = Filter::linear;
            }
            unsigned filter = unsigned(between);
            // The place that a map of slopes gives jumps from pixel to pixel,
            // and the chip mixes only the four nearest texels there.
            const bool bent = s.bend && j <= (s.bend->mirror ? 2 : 0);
            if (!own && !s.screen && !bent && between == Filter::linear) {
                filter += std::countr_zero(pipelines.quality.anisotropy);
            }
            auto addr = s.stage_address[j].value_or(s.address);
            // Without a mix of the levels, a line would show where the larger
            // one begins. The game's own ones are mixed too where it asks for
            // the nearest, which shows such lines on every floor.
            auto mips = s.stages[j].mips;
            // Where the game takes only the first level of an image, that is
            // now the second one.
            const bool first = large[i][j] && mips == MipFilter::none;
            if (large[i][j] && (first || !own)) {
                mips = MipFilter::linear;
            }
            [encoder setFragmentSamplerState:pipelines.sampler[filter][int(
                                                 mips)][int(addr)]
                                 lodMinClamp:large[i][j] && own ? 1 : 0
                                 lodMaxClamp:first ? 1 : FLT_MAX
                                     atIndex:j];
        }
        auto primitive = s.primitive == Primitive::strip
                             ? MTLPrimitiveTypeTriangleStrip
                             : MTLPrimitiveTypeTriangle;
        if (draw.indices.empty()) {
            [encoder drawPrimitives:primitive
                        vertexStart:0
                        vertexCount:draw.vertices.size()];
        } else {
            auto indices = binding.offset + draw.vertices.size_bytes();
            [encoder drawIndexedPrimitives:primitive
                                indexCount:draw.indices.size()
                                 indexType:MTLIndexTypeUInt32
                               indexBuffer:binding.buffer
                         indexBufferOffset:indices];
        }
        return true;
    }
};

// Fill the image of a depth pass. It reads nothing, so it can go anywhere
// between two encoders of the frame that owns it.
Surface depth_image(Commands commands, const Frame &frame,
                    const Pipelines &pipelines, Uploads &uploads,
                    TransientArena &transient, Images &images,
                    unsigned density = 1)
{
    const Extent size{frame.width() * density, frame.height() * density};
    auto image = images.take(size, size, depth_format, sampled, @"Depth pass");
    DrawBuffers data(commands, frame, uploads, transient, false);
    auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.depthAttachment.texture = image;
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.clearDepth = frame.start().depth;
    pass.depthAttachment.storeAction = MTLStoreActionStore;
    pass.stencilAttachment.texture = image;
    pass.stencilAttachment.loadAction = MTLLoadActionClear;
    pass.stencilAttachment.clearStencil = frame.start().stencil;
    pass.stencilAttachment.storeAction = MTLStoreActionDontCare;
    auto encoder = [commands renderCommandEncoderWithDescriptor:pass];
    if (!encoder) {
        throw std::runtime_error("cannot create depth encoder");
    }
    encoder.label = @"Depth pass";
    for (size_t i = 0; i < frame.draws().size(); ++i) {
        data.encode(encoder, frame, pipelines, {}, i, Pass::depth, size);
    }
    [encoder endEncoding];
    return image;
}

// What a frame asked the GPU to count. Each draw with a counter has a place of
// its own in the buffer of its pass, because Metal keeps only one answer for a
// place in a pass.
struct Counting {
    struct Pass {
        Buffer samples;
        std::vector<uint32_t> counters;
    };
    std::shared_ptr<Counts> into;
    std::vector<Pass> passes;

    // Prepare a pass for the draws from first up to end, if any of them counts.
    Buffer begin(MTLRenderPassDescriptor *pass, id<MTLDevice> device,
                 std::span<const Draw> draws)
    {
        std::vector<uint32_t> counters;
        for (const auto &draw : draws) {
            if (into && draw.state.counter) {
                counters.push_back(draw.state.counter);
            }
        }
        if (counters.empty()) {
            return nil;
        }
        Buffer samples =
            [device newBufferWithLength:counters.size() * sizeof(uint64_t)
                                options:MTLResourceStorageModeShared];
        if (!samples) {
            throw std::runtime_error("cannot allocate sample counts");
        }
        pass.visibilityResultBuffer = samples;
        passes.push_back({samples, std::move(counters)});
        return samples;
    }

    // The GPU is done with the frame.
    void end() const
    {
        if (!into) {
            return;
        }
        std::vector<uint64_t> total;
        for (const auto &[samples, counters] : passes) {
            const auto *each = static_cast<const uint64_t *>(samples.contents);
            for (auto counter : counters) {
                if (total.size() < counter) {
                    total.resize(counter);
                }
                total[counter - 1] += *each++;
            }
        }
        into->answer(std::move(total));
    }
};

// Who looks at an image that a frame takes or draws on its way. An image that
// only smaller passes look at needs no more pixels than the frame has.
enum class Readers { nobody, smaller, all };

// Whether a later frame can see what this one drew.
bool leaves_images(const Frame &frame)
{
    return !frame.kept().empty() ||
           std::ranges::any_of(frame.boundaries(), [](const Boundary &b) {
               return b.nested && leaves_images(*b.nested);
           });
}

std::vector<Readers> image_readers(const Frame &frame, const Grid &grid)
{
    std::vector<Readers> found(frame.boundaries().size());
    const auto mark = [&](uint32_t image, Readers by) {
        if (image) {
            found[image - 1] = std::max(found[image - 1], by);
        }
    };
    for (const auto &draw : frame.draws()) {
        const auto &s = draw.state;
        mark(s.snapshot, Readers::all);
        for (const auto layer : s.layer_snapshots) {
            mark(layer, Readers::all);
        }
        mark(s.receiver ? s.receiver->depth_image : 0, Readers::all);
    }
    for (const auto &kept : frame.kept()) {
        mark(kept.image, Readers::all);
    }
    // The last ones first, because what nobody looks at looks at nothing.
    for (size_t i = found.size(); i-- > 0;) {
        const auto &nested = frame.boundaries()[i].nested;
        if (!nested) {
            continue;
        }
        if (leaves_images(*nested)) {
            found[i] = Readers::all;
        }
        if (found[i] != Readers::nobody) {
            const auto [width, height] = grid.of(*nested);
            const bool own =
                width == nested->width() && height == nested->height();
            for (const auto &inner : nested->boundaries()) {
                mark(inner.outer, own ? Readers::smaller : Readers::all);
            }
        }
    }
    return found;
}

// Whether a draw looks at what the depth image holds, or leaves something
// there.
bool uses_depth(const State &s)
{
    return s.depth_test || s.depth_write || s.stencil != Stencil::keep;
}

// Whether anything still looks at the depth image after so many draws.
bool depth_read_later(const Frame &frame, size_t draws)
{
    return std::ranges::any_of(
        frame.draws().subspan(draws),
        [](const Draw &draw) { return uses_depth(draw.state); });
}

// The game asks how many of the frame's own pixels pass. A sharp picture cannot
// say that, so draw again on the frame's own grid what can hide them, up to the
// last draw that counts. The answers are then those of the original look.
void count_samples(Commands commands, const Frame &frame, DrawBuffers &data,
                   const Pipelines &pipelines, Images &images,
                   std::span<const Surface> snapshots, Counting &counting)
{
    const auto draws = frame.draws();
    size_t end = draws.size();
    while (end && !draws[end - 1].state.counter) {
        --end;
    }
    if (!end) {
        return;
    }
    const Extent size{frame.width(), frame.height()};
    Surface depth = images.take(size, size, depth_format,
                                MTLTextureUsageRenderTarget, @"Depth to count");
    auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.depthAttachment.texture = depth;
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.clearDepth = frame.start().depth;
    pass.depthAttachment.storeAction = MTLStoreActionDontCare;
    pass.stencilAttachment.texture = depth;
    pass.stencilAttachment.loadAction = MTLLoadActionClear;
    pass.stencilAttachment.clearStencil = frame.start().stencil;
    pass.stencilAttachment.storeAction = MTLStoreActionDontCare;
    counting.begin(pass, commands.device, draws.first(end));
    auto encoder = [commands renderCommandEncoderWithDescriptor:pass];
    if (!encoder) {
        throw std::runtime_error("cannot create counting encoder");
    }
    encoder.label = @"Count pixels";
    NSUInteger place = 0;
    for (size_t i = 0; i < end; ++i) {
        const auto &s = draws[i].state;
        if (s.counter) {
            [encoder setVisibilityResultMode:MTLVisibilityResultModeCounting
                                      offset:place];
            place += sizeof(uint64_t);
        } else if (!s.depth_write && s.stencil == Stencil::keep) {
            continue;
        }
        data.encode(encoder, frame, pipelines, snapshots, i,
                    s.alpha_test ? Pass::cut_depth : Pass::depth, size);
        if (s.counter) {
            [encoder setVisibilityResultMode:MTLVisibilityResultModeDisabled
                                      offset:0];
        }
    }
    [encoder endEncoding];
}

Surface encode(Commands commands, const Frame &frame, Pipelines &pipelines,
               Uploads &uploads, Histories &history, TransientArena &transient,
               Images &images, const Grid &grid, Counting &counting,
               bool nested = false, std::span<const Surface> outer = {})
{
    // Independent reflection and haze passes retain their authored size.
    const Extent whole_frame{frame.width(), frame.height()};
    const Extent size = grid.of(frame);
    const bool sharp = size != whole_frame;
    size_t world = nested ? 0 : frame.draws().size();
    while (world && frame.draws()[world - 1].state.screen) {
        --world;
    }
    unsigned samples = 1;
    if (sharp && world && pipelines.quality.samples > 1) {
        samples = pipelines.quality.samples;
        // What follows has one place in each pixel, and so no part in the
        // depth of these.
        for (size_t i = world; i < frame.draws().size(); ++i) {
            if (uses_depth(frame.draws()[i].state)) {
                world = i + 1;
            }
        }
    } else if (!pipelines.quality.antialias) {
        world = 0;
    }
    Attachments targets(images, frame, size, samples);
    DrawBuffers data(commands, frame, uploads, transient, sharp);
    std::vector<Surface> snapshots;
    snapshots.reserve(frame.boundaries().size());
    size_t index = 0;
    bool whole = true;
    bool depth_known = false;
    const Clear *clear = &frame.start(); // until the first pass has it
    // An image for the draws of this frame.
    auto readable = [&](Surface image) {
        return images.finished(commands, image, pipelines, grid, frame);
    };
    auto draw_until = [&](size_t end, bool last = false) {
        if (end == index && !clear) {
            return;
        }
        const bool used = depth_read_later(frame, end);
        auto pass = targets.pass(clear, depth_known, used, !last);
        depth_known = used;
        const auto tally =
            sharp ? nil
                  : counting.begin(pass, commands.device,
                                   frame.draws().subspan(index, end - index));
        NSUInteger place = 0;
        auto encoder = [commands renderCommandEncoderWithDescriptor:pass];
        if (!encoder) {
            throw std::runtime_error("cannot create game encoder");
        }
        encoder.label = @"Game draws";
        for (; index < end; ++index) {
            const bool counts = frame.draws()[index].state.counter;
            if (counts) {
                if (!tally) {
                    continue;
                }
                [encoder setVisibilityResultMode:MTLVisibilityResultModeCounting
                                          offset:place];
                place += sizeof(uint64_t);
            }
            whole &= data.encode(encoder, frame, pipelines, snapshots, index,
                                 Pass::raster, size, samples);
            if (counts) {
                [encoder setVisibilityResultMode:MTLVisibilityResultModeDisabled
                                          offset:0];
            }
        }
        [encoder endEncoding];
        clear = nullptr;
    };

    auto advance = [&](size_t end, bool final = false) {
        // The filter comes after what is copied behind the world. A pass with
        // several places ends as soon as it can, and leaves none of them.
        if (world &&
            (end > world || final ||
             (samples > 1 && end == world && !depth_read_later(frame, end)))) {
            draw_until(world, true);
            if (samples > 1) {
                samples = 1;
                targets.places = nil;
                targets.depth = images.take(whole_frame, size, depth_format,
                                            MTLTextureUsageRenderTarget,
                                            @"Depth of nothing", 1,
                                            MTLStorageModeMemoryless);
            } else {
                auto image = images.take(whole_frame, size, color_format,
                                         sampled, @"Filtered world");
                resample(commands, targets.color, image, pipelines,
                         Pass::antialias);
                targets.color = image;
            }
            world = 0;
        }
        draw_until(end, final);
    };

    const auto readers = image_readers(frame, grid);
    for (const auto &op : frame.boundaries()) {
        using Action = Boundary::Action;
        const auto reader = readers[snapshots.size()];
        if (reader == Readers::nobody) {
            snapshots.push_back(nil);
            continue;
        }
        if (op.nested && op.nested->depth_only()) {
            snapshots.push_back(depth_image(commands, *op.nested, pipelines,
                                            uploads, transient, images,
                                            sharp ? dense_depths : 1));
            continue;
        }
        Surface image = nil;
        switch (op.action) {
        case Action::outer:
            image = outer[op.outer - 1];
            break;
        case Action::read:
            if (const auto found = history.kept.find(op.retained);
                found != history.kept.end()) {
                image = found->second;
            }
            break;
        case Action::render: {
            // Frames can share an image that is a whole picture, with the edges
            // it has on the display. One that takes images of this frame
            // belongs to it alone.
            const bool shared = !op.nested->reads_outer();
            if (shared) {
                const auto found = history.pictures.find(op.nested);
                if (found != history.pictures.end()) {
                    image = found->second;
                    break;
                }
            }
            Counting nobody;
            image = encode(commands, *op.nested, pipelines, uploads, history,
                           transient, images, grid, nobody, !shared, snapshots);
            if (shared) {
                history.pictures.emplace(op.nested, image);
            }
            break;
        }
        case Action::snapshot: {
            advance(op.draws);
            const Extent drawn = reader == Readers::all ? size : whole_frame;
            image = images.take(whole_frame, drawn, color_format, sampled,
                                @"Frozen picture");
            copy_picture(commands,
                         drawn == size ? targets.color
                                       : images.average(commands, targets.color,
                                                        pipelines),
                         image);
            break;
        }
        }
        snapshots.push_back(readable(image));
    }
    advance(frame.draws().size(), true);
    if (sharp && counting.into) {
        count_samples(commands, frame, data, pipelines, images, snapshots,
                      counting);
    }
    for (const auto &[image, token] : frame.kept()) {
        if (snapshots[image - 1]) {
            history.kept.emplace(token, snapshots[image - 1]);
        }
    }
    // What a copy lacks is lost to whoever reads the copy. A whole picture is
    // one without its trail too.
    return whole || !frame.reads_outer() ? targets.color : nil;
}

} // namespace

namespace
{

using ErrorHandler = void (^)(NSString *);
using PresentedHandler = void (^)(Presentation);

NSString *diagnostic(NSString *stage, uint64_t tick, uint64_t revision,
                     NSString *reason)
{
    return [NSString stringWithFormat:@"%@ at tick %llu, revision %llu: %@",
                                      stage, (unsigned long long)tick,
                                      (unsigned long long)revision,
                                      reason ?: @"Metal command failed"];
}

void report_errors(Commands buffer, ErrorHandler handler, uint64_t tick,
                   uint64_t revision)
{
    if (handler) {
        [buffer addCompletedHandler:^(Commands result) {
          if (result.status == MTLCommandBufferStatusError) {
              handler(diagnostic(result.label, tick, revision,
                                 result.error.localizedDescription));
          }
        }];
    }
}

struct Ticket {
    CAMetalLayer *layer;
    Surface image;
    std::shared_ptr<const void> held; // so that no picture is drawn over it
    bool sharp;
    frame::Aspect aspect;
    frame::Gamma gamma;
    ErrorHandler handler = nil;
    PresentedHandler observer = nil;
    Commands picture = nil;
    Presentation timing{};
};

void display_picture(const Ticket &ticket, Surface output, Commands buffer,
                     const Pipelines &pipelines)
{
    auto area = frame::destination(ticket.aspect, uint32_t(output.width),
                                   uint32_t(output.height));
    if (!area.width || !area.height) {
        return;
    }
    auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
    auto color = pass.colorAttachments[0];
    color.texture = output;
    color.loadAction = MTLLoadActionClear;
    color.clearColor = MTLClearColorMake(0, 0, 0, 1);
    color.storeAction = MTLStoreActionStore;
    auto encoder = [buffer renderCommandEncoderWithDescriptor:pass];
    if (!encoder) {
        throw std::runtime_error("cannot create presentation encoder");
    }
    buffer.label = @"Present picture";
    MTLViewport viewport{double(area.x),
                         double(area.y),
                         double(area.width),
                         double(area.height),
                         0,
                         1};
    [encoder setViewport:viewport];
    [encoder setRenderPipelineState:ticket.sharp ? pipelines.fitted_display
                                                 : pipelines.display];
    const float place[] = {float(area.x), float(area.y), float(area.width),
                           float(area.height)};
    [encoder setFragmentBytes:place length:sizeof(place) atIndex:1];
    [encoder setFragmentTexture:ticket.image atIndex:0];
    [encoder setFragmentBytes:ticket.gamma.data()
                       length:ticket.gamma.size()
                      atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle
                vertexStart:0
                vertexCount:3];
    [encoder endEncoding];
}

// acquiring a drawable may block or return nil. neither affects game work
Commands present(const Ticket &ticket, id<CAMetalDrawable> drawable,
                 id<MTLCommandQueue> queue, const Pipelines &pipelines)
{
    Surface output = drawable.texture;
    if (!output) {
        throw std::runtime_error("display drawable has no texture");
    }
    auto buffer = [queue commandBuffer];
    if (!buffer) {
        throw std::runtime_error("cannot create presentation command buffer");
    }
    display_picture(ticket, output, buffer, pipelines);
    const auto held = ticket.held;
    [buffer addCompletedHandler:^(Commands) {
      (void)held;
    }];
    if (auto report = ticket.observer) {
        // Do not capture the ticket (and thus the layer or image) in its
        // own drawable callback. This copy follows the picture on one queue.
        auto sample = ticket.timing;
        auto picture = ticket.picture;
        [drawable addPresentedHandler:^(id<MTLDrawable> shown) {
          auto result = sample;
          result.gpu_start = picture.GPUStartTime;
          result.gpu_end = picture.GPUEndTime;
          result.presented = shown.presentedTime;
          report(result);
        }];
    }
    // Space display copies across both refreshes on a 120 Hz panel.
    [buffer presentDrawable:drawable afterMinimumDuration:1.0 / 60];
    return buffer;
}

Buffer read_image(Surface image, Commands commands, MTLBlitOption option = {})
{
    NSUInteger pitch = image.width * 4;
    NSUInteger size = pitch * image.height;
    if (size > commands.device.maxBufferLength) {
        throw std::runtime_error("readback exceeds buffer limit");
    }
    Buffer bytes =
        [commands.device newBufferWithLength:size
                                     options:MTLResourceStorageModeShared];
    if (!bytes) {
        throw std::runtime_error("cannot allocate readback");
    }
    auto encoder = [commands blitCommandEncoder];
    if (!encoder) {
        throw std::runtime_error("cannot create readback encoder");
    }
    commands.label = @"Read picture";
    [encoder copyFromTexture:image
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:MTLSizeMake(image.width, image.height, 1)
                        toBuffer:bytes
               destinationOffset:0
          destinationBytesPerRow:pitch
        destinationBytesPerImage:size
                         options:option];
    [encoder endEncoding];
    [commands commit];
    wait(commands);
    return bytes;
}

std::vector<uint8_t> read_pixels(Surface image, Commands commands)
{
    Buffer bytes = read_image(image, commands);
    const size_t size = bytes.length;
    auto *data = static_cast<uint8_t *>(bytes.contents);
    std::vector<uint8_t> pixels(data, data + size);
    for (size_t i = 0; i < size; i += 4) {
        std::swap(pixels[i], pixels[i + 2]);
    }
    return pixels;
}

} // namespace

struct Renderer::Impl {
    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
    std::unique_ptr<Pipelines> pipelines;
    Uploads uploads;
    std::unique_ptr<const FineTextures> fine_textures; // once asked for
    Histories history;
    frame::Aspect shown_aspect{};
    frame::Gamma shown_gamma{};
    static_assert(in_flight == 2); // next ^ 1 selects the other slot
    Commands pending[in_flight];
    Counting counting[in_flight]; // of those commands
    TransientArena transient[in_flight];
    std::unique_ptr<Images> images;
    Pace pace;
    double shares[in_flight]{}; // of the level above, by those commands
    bool lowest = false;
    unsigned next = 0;

    ErrorHandler picture_handler = nil;
    ErrorHandler handler = nil;
    PresentedHandler observer = nil;
    double (^timed)(double) = nil;
    Commands shown_commands = nil;
    uint64_t shown_tick = 0;
    dispatch_queue_t presenter;
    // Owned by the serial presentation worker until the owner drains it.
    std::deque<Commands> displays;
    std::mutex mutex;
    std::exception_ptr failure;
    NSString *display_failure = nil;
    std::optional<Ticket> ticket;
    bool running = false;
    uint64_t generation = 0;

    Impl(NSString *path, ShaderMode mode)
    {
        device = MTLCreateSystemDefaultDevice();
        queue = [device newCommandQueue];
        if (!queue) {
            throw std::runtime_error("Metal command queue unavailable");
        }
        pipelines = std::make_unique<Pipelines>(device, path, mode);
        images = std::make_unique<Images>(device);
        presenter = dispatch_queue_create("ngb.display", DISPATCH_QUEUE_SERIAL);
    }

    void check()
    {
        std::lock_guard lock(mutex);
        if (failure) {
            std::rethrow_exception(failure);
        }
    }

    void fail_display(NSString *reason, ErrorHandler notify)
    {
        {
            std::lock_guard lock(mutex);
            if (display_failure) {
                return;
            }
            display_failure = reason;
            ticket.reset();
        }
        if (notify) {
            notify(reason);
        }
    }

    void display()
    {
        for (;;) {
            @autoreleasepool {
                CAMetalLayer *layer;
                uint64_t epoch;
                ErrorHandler notify = nil;
                Presentation timing{};
                {
                    std::lock_guard lock(mutex);
                    if (!ticket) {
                        running = false;
                        return;
                    }
                    layer = ticket->layer;
                    epoch = generation;
                    notify = ticket->handler;
                    timing = ticket->timing;
                }
                try {
                    while (!displays.empty() &&
                           displays.front().status >=
                               MTLCommandBufferStatusCompleted) {
                        // Include the completion handler before releasing
                        // this worker's last reference to the command.
                        [displays.front() waitUntilCompleted];
                        displays.pop_front();
                    }
                    // Leave the request replaceable during drawable
                    // acquisition. The newest picture for this layer wins.
                    // Cancel, a layer switch, or a missing drawable never
                    // advances game history.
                    auto start = CACurrentMediaTime();
                    auto drawable = [layer nextDrawable];
                    auto elapsed = CACurrentMediaTime() - start;
                    std::optional<Ticket> current;
                    {
                        std::lock_guard lock(mutex);
                        if (!ticket || ticket->layer != layer ||
                            epoch != generation) {
                            continue;
                        }
                        current = std::exchange(ticket, std::nullopt);
                        current->timing.wait = elapsed;
                        notify = current->handler;
                        timing = current->timing;
                    }
                    if (drawable) {
                        auto copy =
                            present(*current, drawable, queue, *pipelines);
                        report_errors(
                            copy,
                            ^(NSString *reason) {
                              fail_display(reason, notify);
                            },
                            timing.tick, timing.revision);
                        std::lock_guard lock(mutex);
                        if (epoch == generation && !failure &&
                            !display_failure) {
                            displays.push_back(copy);
                            [copy commit];
                        }
                    }
                } catch (...) {
                    NSString *reason = @"Cannot present Metal picture";
                    try {
                        throw;
                    } catch (const std::exception &error) {
                        reason = [NSString stringWithUTF8String:error.what()];
                    } catch (...) {
                    }
                    fail_display(diagnostic(@"Present picture", timing.tick,
                                            timing.revision, reason),
                                 notify);
                    std::lock_guard lock(mutex);
                    running = false;
                    return;
                }
            }
        }
    }

    void schedule(CAMetalLayer *layer)
    {
        std::lock_guard lock(mutex);
        if (!layer || failure || display_failure) {
            ++generation;
            ticket.reset();
            return;
        }
        auto replaced = ticket ? ticket->timing.replaced + 1 : 0;
        const auto shown = history.last();
        ticket = Ticket{
            layer,
            shown,
            images->show(shown),
            pipelines->quality.sharp,
            shown_aspect,
            shown_gamma,
            handler,
            observer,
            shown_commands,
            {history.revision, generation, shown_tick, replaced, 0, 0, 0, 0}};
        if (!running) {
            running = true;
            dispatch_async(presenter, ^{
              display();
            });
        }
    }

    void retire(Commands entry)
    {
        try {
            wait(entry);
        } catch (...) {
            // A later committed picture may have consumed the failed one.
            // Quarantine the queue and release all retained image versions.
            history.shown = nil;
            history.pictures.clear();
            history.kept.clear();
            shown_commands = nil;
            std::lock_guard lock(mutex);
            ticket.reset();
            failure = std::current_exception();
        }
    }

    void retire(unsigned slot)
    {
        const auto commands = std::exchange(pending[slot], nil);
        const auto counted = std::exchange(counting[slot], {});
        const double share = std::exchange(shares[slot], 0);
        retire(commands);
        if (commands.status == MTLCommandBufferStatusCompleted) {
            counted.end();
            if (share && pipelines->quality.steady) {
                const double time = commands.GPUEndTime - commands.GPUStartTime;
                pace.next(timed ? timed(time) : time, share, lowest);
            }
        }
    }

    void submit(const frame::Frame &frame, CAMetalLayer *layer, uint64_t tick)
    {
        check();
        if (layer &&
            (layer.device != device || layer.pixelFormat != color_format)) {
            throw std::invalid_argument("incompatible Metal layer");
        }
        if (frame.depth_only()) {
            throw std::invalid_argument("depth pass has no picture");
        }
        if (frame.reads_outer()) {
            throw std::invalid_argument("missing the frame around");
        }
        // an uncommitted picture never occupies a permit. command buffers
        // retain all versions until GPU completion, even on an error
        retire(next);
        check();
        Commands commands = [queue commandBuffer];
        if (!commands) {
            throw std::runtime_error("cannot create Metal command buffer");
        }
        commands.label = @"Game picture";
        uploads.begin(pipelines->quality.fine_textures ? fine_textures.get()
                                                       : nullptr);
        history.discard_unused();
        transient[next].offset = 0;
        transient[next].requested = 0;
        Histories next_history = history;
        images->begin(next_history);
        const Extent own{frame.width(), frame.height()};
        Grid grid{own, own};
        shares[next] = 0;
        if (const auto &quality = pipelines->quality; quality.sharp) {
            const auto fit = [&](unsigned level) {
                const auto size = layer ? layer.drawableSize : CGSize{};
                return sharp_extent(
                    frame.aspect(),
                    layer ? Extent{uint32_t(size.width), uint32_t(size.height)}
                          : quality.display,
                    level);
            };
            grid.drawn = fit(pace.level());
            lowest = fit(pace.level() + 1) == grid.drawn;
            const auto above = fit(pace.level() ? pace.level() - 1 : 0);
            shares[next] = double(grid.drawn.width) * grid.drawn.height /
                           above.width / above.height;
        }
        Counting asked{frame.counts(), {}};
        next_history.shown =
            encode(commands, frame, *pipelines, uploads, next_history,
                   transient[next], *images, grid, asked);
        ++next_history.revision;
        report_errors(commands, picture_handler, tick, next_history.revision);
        [commands commit];
        pending[next] = commands;
        counting[next] = std::move(asked);
        next ^= 1;
        history = std::move(next_history);
        shown_aspect = frame.aspect();
        shown_gamma = frame.gamma();
        // A presentation observer may attach before a later redisplay.
        shown_commands = commands;
        shown_tick = tick;
        schedule(layer);
    }

    void finish()
    {
        dispatch_sync(presenter, ^{
                      });
        // The older one first.
        retire(next);
        retire(next ^ 1);
        for (Commands copy : displays) {
            // A display command only reads game history. Its completion
            // handler reports any failure without invalidating that history.
            [copy waitUntilCompleted];
        }
        displays.clear();
    }

    void drain()
    {
        finish();
        check();
    }
};

Renderer::Renderer(NSString *directory, ShaderMode mode)
    : impl_(std::make_unique<Impl>(directory, mode))
{
}

Renderer::~Renderer()
{
    // keep the presentation worker's owner alive through its final request
    impl_->finish();
}

id<MTLDevice> Renderer::device() const
{
    return impl_->device;
}

void Renderer::quality(RenderQuality value)
{
    if (!std::has_single_bit(value.anisotropy) || value.anisotropy > 16) {
        throw std::invalid_argument("invalid anisotropy");
    }
    if (value.samples != 1 && value.samples != 2 && value.samples != 4) {
        throw std::invalid_argument("invalid samples");
    }
    impl_->pipelines->prepare(value.samples);
    if (value.fine_textures && !impl_->fine_textures) {
        impl_->fine_textures = std::make_unique<FineTextures>(
            impl_->device, impl_->pipelines->shaders.textures());
    }
    impl_->pipelines->quality = value;
    impl_->pace = {};
}

RenderQuality Renderer::quality() const
{
    return impl_->pipelines->quality;
}

void Renderer::submit(const frame::Frame &frame, CAMetalLayer *layer,
                      uint64_t tick)
{
    @autoreleasepool {
        impl_->submit(frame, layer, tick);
    }
}

void Renderer::redisplay(CAMetalLayer *layer)
{
    if (layer.device == impl_->device && layer.pixelFormat == color_format &&
        impl_->history.shown) {
        impl_->schedule(layer);
    }
}

void Renderer::on_picture_error(void (^handler)(NSString *))
{
    impl_->picture_handler = [handler copy];
}

void Renderer::on_presentation_error(void (^handler)(NSString *))
{
    impl_->handler = [handler copy];
}

NSString *Renderer::presentation_error() const
{
    std::lock_guard lock(impl_->mutex);
    return impl_->display_failure;
}

void Renderer::on_presented(void (^handler)(Presentation))
{
    impl_->observer = [handler copy];
}

void Renderer::cancel_presentation()
{
    impl_->schedule(nil);
}

void Renderer::drain()
{
    impl_->drain();
}

PictureCache Renderer::picture_cache() const
{
    PictureCache cache;
    for (const auto &entry : impl_->history.pictures) {
        ++cache.pictures;
        cache.bytes += entry.second.allocatedSize;
    }
    return cache;
}

Target Renderer::shown() const
{
    const auto &history = impl_->history;
    const auto image = history.last();
    return {history.revision, uint32_t(image.width), uint32_t(image.height)};
}

std::vector<uint8_t> Renderer::readback()
{
    drain();
    return read_pixels(impl_->history.last(), [impl_->queue commandBuffer]);
}

std::vector<float> Renderer::depths(const frame::Frame &pass)
{
    if (!pass.depth_only()) {
        throw std::invalid_argument("picture is not a depth pass");
    }
    impl_->drain();
    // Nothing of this outlasts the call, so the renderer's own uploads stay as
    // they are.
    Uploads uploads;
    TransientArena transient;
    Images images(impl_->device);
    auto commands = [impl_->queue commandBuffer];
    auto image = depth_image(commands, pass, *impl_->pipelines, uploads,
                             transient, images);
    Buffer bytes =
        read_image(image, commands, MTLBlitOptionDepthFromDepthStencil);
    auto *data = static_cast<const float *>(bytes.contents);
    return {data, data + bytes.length / sizeof(float)};
}

std::vector<uint8_t> Renderer::display_pixels(uint32_t width, uint32_t height)
{
    drain();
    if (!width || !height || width > 16384 || height > 16384) {
        throw std::invalid_argument("invalid presentation dimensions");
    }
    Surface picture = impl_->history.last();
    auto output = texture(impl_->device, width, height, color_format,
                          MTLTextureUsageRenderTarget, @"Display preview");
    auto commands = [impl_->queue commandBuffer];
    Ticket ticket{nil,
                  picture,
                  nullptr,
                  impl_->pipelines->quality.sharp,
                  impl_->shown_aspect,
                  impl_->shown_gamma};
    display_picture(ticket, output, commands, *impl_->pipelines);
    return read_pixels(output, commands);
}

double Renderer::drawing_time()
{
    drain();
    const auto commands = impl_->shown_commands;
    return commands ? commands.GPUEndTime - commands.GPUStartTime : 0;
}

void Renderer::on_timed(double (^handler)(double))
{
    impl_->timed = [handler copy];
}

size_t Renderer::transient_allocations() const
{
    return impl_->transient[0].allocations + impl_->transient[1].allocations;
}

size_t Renderer::image_allocations() const
{
    return impl_->images->allocations();
}

} // namespace ngb
