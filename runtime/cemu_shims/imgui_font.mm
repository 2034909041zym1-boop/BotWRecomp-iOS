#include <imgui.h>
#include "imgui/imgui_extension.h"
#include <unistd.h>

#if defined(__APPLE__)
#import <Foundation/Foundation.h>
#import <CoreText/CoreText.h>
#include <TargetConditionals.h>
#endif

void log_write(const char* fmt, ...);

void ImGui_LoadChineseFont(ImFontAtlas* atlas) {
    // Bake PingFangSC at 36px (native Retina scale on iPhone) so glyphs stay sharp instead of
    // upscaling a 15px bitmap, and explicitly include every Chinese/punctuation character used by
    // the in-game overlay UI so nothing ever falls back to '?'.
    atlas->TexDesiredWidth = 2048;

    static ImVector<ImWchar> s_ranges;
    if (s_ranges.empty()) {
        ImFontGlyphRangesBuilder builder;
        builder.AddRanges(atlas->GetGlyphRangesDefault());
        builder.AddText(
            "·×—•…←→、。「」【】一七万三上下不与且世丛严个中为主久义之乌乱二于互五亚交人仅代以仪件任伊伙伞传伤伴伸位低体余作例侠侧保修"
            "倍停充先光克入全关兵其具兼兽内再写冰冲冷冻准凌减出击刃分切划刘则利制刷刺前剑剪力加动勇包匕化区升半华单卜卡卢卫即却压原去及双反发"
            "取受叠古召可台右各吉同后向含启呼命和品唤器回固图在地均坏坠埃域堂堆塔塞填境增壁处备复外夜大天头奔套女如始娜子存守完宏定宝实害宽密"
            "射将小少尔局屏山岩左巨已巴巾布师希带帧常帽幕平库应庙度开异式弓弹强当影御德心必快态性怪恢息意感戈戏成或战手扎打托扣技抗护拉拟择持"
            "指按损换捷掉接控推提插摇摩操攀支改攻放效敌敏散数整文斗料斯方旅旋族无日时旷明昏星昼显景晰晴暂暴替最月服朗木未机杀杆材杖条杰板极林"
            "果枪柄染柔标样核格档梅植榴模横次款正步武每比气水沙法波洛流海消添清温渲游湿滑满滤漠潜火灵炸点烤热燃爬片牌物特狼率王玩环理生用由电"
            "画畅界留略登白的盔盘目直盾省瞄瞬矢知短石矿硬确碎示神移空立笛符简管箭米类精糊素紧线细终结绝续缓缩罩置翔者耐耗背能自至航色节英苹草荐莲菜"
            "萝落著藏虚蛮螺血行衡被裁装裤视角解触认设证词详说请调负质贴起超跃跑跳身转轻载辉辑输辨边达过近返进远连退适选透通逝速逻邻部配采重野量"
            "金钮钻铠锁锐键锯镖镜长闭间防阴陀降限除隆隐雨雪雾需震露霾非面靴鞋鞍音页项顾预频题风飞食馈首马驱验骑高鬼魔鲁鳞鹫黄黑默齿对尼！（），：；"
            "？");
        builder.BuildRanges(&s_ranges);
    }

#if defined(__APPLE__)
    @autoreleasepool {
        NSArray<NSString*>* fontNames = @[
            @"PingFangSC-Regular",
            @".PingFangSC-Regular",
            @".PingFang-SC-Regular",
            @"STHeitiSC-Light"
        ];
        for (NSString* fontName in fontNames) {
            CTFontRef ctFont = CTFontCreateWithName((__bridge CFStringRef)fontName, 36.0, NULL);
            if (!ctFont) continue;
            CTFontDescriptorRef desc = CTFontCopyFontDescriptor(ctFont);
            if (desc) {
                CFURLRef url = (CFURLRef)CTFontDescriptorCopyAttribute(desc, kCTFontURLAttribute);
                if (url) {
                    NSString* path = [(__bridge NSURL*)url path];
                    if (path && access([path UTF8String], R_OK) == 0) {
                        int fontNo = 0;
                        CFArrayRef allDescs = CTFontManagerCreateFontDescriptorsFromURL(url);
                        if (allDescs) {
                            CFIndex cnt = CFArrayGetCount(allDescs);
                            int fallbackNo = -1;
                            for (CFIndex i = 0; i < cnt; i++) {
                                CTFontDescriptorRef d = (CTFontDescriptorRef)CFArrayGetValueAtIndex(allDescs, i);
                                CFStringRef psName = (CFStringRef)CTFontDescriptorCopyAttribute(d, kCTFontNameAttribute);
                                if (psName) {
                                    NSString* nameStr = (__bridge NSString*)psName;
                                    if ([nameStr isEqualToString:fontName]) {
                                        fontNo = (int)i;
                                        CFRelease(psName);
                                        break;
                                    }
                                    if (fallbackNo < 0 && [nameStr containsString:@"PingFangSC"] && [nameStr containsString:@"Regular"]) {
                                        fallbackNo = (int)i;
                                    }
                                    CFRelease(psName);
                                }
                            }
                            if (fontNo == 0 && fallbackNo >= 0) fontNo = fallbackNo;
                            CFRelease(allDescs);
                        }
                        ImFontConfig cfg;
                        cfg.FontNo = fontNo;
                        cfg.MergeMode = false;
                        cfg.OversampleH = 1;
                        cfg.OversampleV = 1;
                        cfg.PixelSnapH = true;
                        ImFont* loaded = atlas->AddFontFromFileTTF([path UTF8String], 36.0f, &cfg, s_ranges.Data);
                        if (loaded) log_write("imgui: loaded font %s -> %s (FontNo=%d)", [fontName UTF8String], [path UTF8String], fontNo);
                        CFRelease(url);
                        CFRelease(desc);
                        CFRelease(ctFont);
                        if (loaded) return;
                    } else {
                        CFRelease(url);
                    }
                }
                CFRelease(desc);
            }
            CFRelease(ctFont);
        }
    }
#endif
    atlas->AddFontDefault();
}
