#include "SyphonPort.h"

#if FILTERLABOR_SYPHON
#import <Cocoa/Cocoa.h>
#import <IOSurface/IOSurface.h>
#import <Syphon/SyphonSubclassing.h>
#include <cstring>

// Syphon's subclassing API accepts the same opaque BGRA layout used by
// Filterlabor's renderer. Publish only after unlocking a complete surface.
@interface FLVideoServer : SyphonServerBase
@end
@implementation FLVideoServer
@end

namespace
{
class Surface final : public SyphonPort
{
public:
    FLVideoServer* server = nil;
    IOSurfaceRef surface = nullptr;
    size_t width, height;

    Surface (int w, int h, const char* name) : width (w), height (h)
    {
        server = [[FLVideoServer alloc] initWithName:[NSString stringWithUTF8String:name] options:nil];
        surface = [server newSurfaceForWidth:width height:height options:nil];
    }
    ~Surface() override
    {
        [server stop];
        if (surface) CFRelease (surface);
    }
    bool hasClients() const override { @autoreleasepool { return [server hasClients]; } }
    bool publish (const uint8_t* bgra) override
    {
        @autoreleasepool
        {
            if (IOSurfaceLock (surface, 0, nullptr) != kIOReturnSuccess) return false;
            auto* dst = static_cast<uint8_t*> (IOSurfaceGetBaseAddress (surface));
            const auto pitch = IOSurfaceGetBytesPerRow (surface);
            if (dst && pitch >= width * 4)
                for (size_t y = 0; y < height; ++y)
                    std::memcpy (dst + y * pitch, bgra + y * width * 4, width * 4);
            if (IOSurfaceUnlock (surface, 0, nullptr) != kIOReturnSuccess || ! dst || pitch < width * 4) return false;
            [server publish];
            return true;
        }
    }
};
}
bool SyphonPort::supported() { return true; }
std::unique_ptr<SyphonPort> SyphonPort::create (int w, int h, const char* name)
{
    auto port = std::make_unique<Surface> (w, h, name);
    if (! port->surface) return {};
    return port;
}
#else
bool SyphonPort::supported() { return false; }
std::unique_ptr<SyphonPort> SyphonPort::create (int, int, const char*) { return {}; }
#endif
