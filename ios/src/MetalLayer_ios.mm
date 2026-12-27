// iOS replacement for runtime/cemu/Cafe/HW/Latte/Renderer/Metal/MetalLayer.mm + MetalView.mm (AppKit).
// `handle` is the UIView of SDL's window (see runtime/src/host/window.mm); the renderer gets a
// CAMetalLayer-backed child view filling it at the screen's native scale. The child ignores touches
// so they still reach SDL's view.
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <QuartzCore/CADisplayLink.h>
#import <UIKit/UIKit.h>

#include <algorithm>
#include <atomic>
#include <mutex>

#include "log.h"

@interface BotWMetalView : UIView
@end
@implementation BotWMetalView
+ (Class)layerClass {
    return [CAMetalLayer class];
}
@end

// Lightweight ProMotion refresh-rate negotiator (tells iOS 15+ LTPO display to lock cleanly at 60/80/120Hz).
@interface BotWDisplayPacer : NSObject
@property (nonatomic, strong) CADisplayLink* link;
@property (nonatomic, assign) int currentHz;
- (void)setPreferredHz:(int)hz;
@end

@implementation BotWDisplayPacer
- (void)onTick:(CADisplayLink*)link {
    (void)link;
}
- (void)setPreferredHz:(int)hz {
    if (hz < 30) hz = 30;
    if (hz > 120) hz = 120;
    if (self.link && self.currentHz == hz) return;
    self.currentHz = hz;
    if (!self.link) {
        self.link = [CADisplayLink displayLinkWithTarget:self selector:@selector(onTick:)];
        [self.link addToRunLoop:[NSRunLoop mainRunLoop] forMode:NSRunLoopCommonModes];
    }
    if (@available(iOS 15.0, *)) {
        float minHz = (hz >= 80) ? (float)hz : (hz >= 60 ? 60.0f : (float)hz);
        self.link.preferredFrameRateRange = CAFrameRateRangeMake(minHz, 120.0f, (float)hz);
    } else {
        self.link.preferredFramesPerSecond = hz;
    }
}
@end

namespace {
BotWDisplayPacer* g_pacer = nil;
std::atomic<int> g_requested_hz{60};

std::mutex g_fg_time_mu;
double g_fg_last_present_t = 0.0;
int g_fg_last_was_interp = -1;
double g_fg_sum_interp_ms = 0.0;  // real -> interp interval
double g_fg_sum_real_ms = 0.0;    // interp -> real interval
int g_fg_cnt_interp = 0;
int g_fg_cnt_real = 0;
}  // namespace

extern "C" void botw_ios_set_display_hz(int preferred_hz) {
    if (preferred_hz == g_requested_hz.exchange(preferred_hz, std::memory_order_relaxed)) {
        if (g_pacer) return;
    }
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!g_pacer) g_pacer = [[BotWDisplayPacer alloc] init];
        [g_pacer setPreferredHz:preferred_hz];
    });
}

extern "C" void botw_ios_track_presented(void* mtlDrawable, int isInterp) {
    if (!mtlDrawable) return;
    id<MTLDrawable> drawable = (__bridge id<MTLDrawable>)mtlDrawable;
    [drawable addPresentedHandler:^(id<MTLDrawable> d) {
        const double t = d.presentedTime;
        if (t <= 0.0) return;
        std::lock_guard<std::mutex> lock(g_fg_time_mu);
        if (g_fg_last_present_t > 0.0) {
            const double dt_ms = (t - g_fg_last_present_t) * 1000.0;
            if (dt_ms > 0.1 && dt_ms < 200.0) {
                if (isInterp && g_fg_last_was_interp == 0) {
                    g_fg_sum_interp_ms += dt_ms;
                    g_fg_cnt_interp++;
                } else if (!isInterp && g_fg_last_was_interp == 1) {
                    g_fg_sum_real_ms += dt_ms;
                    g_fg_cnt_real++;
                }
            }
        }
        g_fg_last_present_t = t;
        g_fg_last_was_interp = isInterp;
    }];
}

extern "C" void botw_ios_consume_fg_timing(double* avg_interp_ms, double* avg_real_ms, int* samples) {
    std::lock_guard<std::mutex> lock(g_fg_time_mu);
    const int n = std::min(g_fg_cnt_interp, g_fg_cnt_real);
    if (avg_interp_ms) *avg_interp_ms = g_fg_cnt_interp > 0 ? (g_fg_sum_interp_ms / g_fg_cnt_interp) : 0.0;
    if (avg_real_ms) *avg_real_ms = g_fg_cnt_real > 0 ? (g_fg_sum_real_ms / g_fg_cnt_real) : 0.0;
    if (samples) *samples = n;
    g_fg_sum_interp_ms = 0.0;
    g_fg_sum_real_ms = 0.0;
    g_fg_cnt_interp = 0;
    g_fg_cnt_real = 0;
}

void* CreateMetalLayer(void* handle, float& scaleX, float& scaleY) {
    UIView* parent = (__bridge UIView*)handle;
    parent.backgroundColor = [UIColor blackColor];
    if (parent.window) parent.window.backgroundColor = [UIColor blackColor];
    BotWMetalView* view = [[BotWMetalView alloc] initWithFrame:parent.bounds];
    view.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    view.userInteractionEnabled = NO;
    view.backgroundColor = [UIColor blackColor];
    view.opaque = YES;
    view.layer.backgroundColor = UIColor.blackColor.CGColor;
    CAMetalLayer* metalLayer = (CAMetalLayer*)view.layer;
    metalLayer.opaque = YES;
    metalLayer.maximumDrawableCount = 3;
    UIScreen* screen = parent.window.windowScene.screen ?: UIScreen.mainScreen;
    CGFloat scale = screen.nativeScale;
    view.contentScaleFactor = scale;
    view.layer.contentsScale = scale;
    [parent addSubview:view];
    scaleX = scaleY = (float)scale;
    botw_ios_set_display_hz(g_requested_hz.load(std::memory_order_relaxed));
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
    LOG("ios: GPU %s, Apple9 %d, BC textures %d, unified memory %d, recommended working set %llu MB, "
        "view %.0fx%.0f pt @%.1fx, maxHz %ld",
        dev.name.UTF8String, [dev supportsFamily:MTLGPUFamilyApple9], dev.supportsBCTextureCompression,
        dev.hasUnifiedMemory, (unsigned long long)(dev.recommendedMaxWorkingSetSize >> 20),
        parent.bounds.size.width, parent.bounds.size.height, scale, (long)screen.maximumFramesPerSecond);
    // +1 like the AppKit version's layer handle expects (MetalLayerHandle releases it)
    return (__bridge_retained void*)view.layer;
}
