#import <Cocoa/Cocoa.h>
#import <Syphon/SyphonMetalClient.h>
#import <Syphon/SyphonServerDirectory.h>
#include <vector>

int main (int argc, char** argv)
{
    if (argc != 4) return 1;
    @autoreleasepool
    {
        auto* name = [NSString stringWithUTF8String:argv[1]];
        const size_t h = atoi (argv[2]), w = h * 16 / 9;
        bool still = strcmp (argv[3], "still") == 0;
        auto device = MTLCreateSystemDefaultDevice();
        auto* directory = [SyphonServerDirectory sharedDirectory];
        SyphonMetalClient* client = nil;
        auto* end = [NSDate dateWithTimeIntervalSinceNow:8];
        std::vector<uint32_t> pixels (w * h);
        uint64_t first = 0;
        int frames = 0;
        bool changed = false;
        while ([end timeIntervalSinceNow] > 0 && frames < 15)
        {
            @autoreleasepool
            {
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.005]];
                if (! client)
                {
                    auto* description = [directory serversMatchingName:name appName:nil].firstObject;
                    if (description) client = [[SyphonMetalClient alloc] initWithServerDescription:description
                        device:device options:nil newFrameHandler:nil];
                }
                if (! client.hasNewFrame) continue;
                auto texture = [client newFrameImage];
                if (! texture) continue;
                if (texture.width != w || texture.height != h || texture.pixelFormat != MTLPixelFormatBGRA8Unorm) return 2;
                [texture getBytes:pixels.data() bytesPerRow:w * 4 fromRegion:MTLRegionMake2D (0, 0, w, h) mipmapLevel:0];
                uint64_t sum = 0;
                for (size_t i = 0; i < pixels.size(); i += 17) sum += pixels[i] & 0x00ffffff;
                if (! sum) return 3;
                if (still && ((pixels[w * h / 4] & 0xffffff) != 0xff0000
                             || (pixels[3 * w * h / 4] & 0xffffff) != 0x0000ff)) return 4;
                if (! frames++) first = sum;
                changed |= first != sum;
            }
        }
        printf ("%s %zux%zu, client %d, frames %d, changed %d\n", argv[3], w, h, client != nil, frames, changed);
        [client stop];
        return frames == 15 && changed != still ? 0 : 5;
    }
}
