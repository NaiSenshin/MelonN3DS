/*
    Copyright 2026 Melon3DS Team

    This file is part of Melon3DS.
*/

#include <3ds.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>
#include <memory>
#include <array>

#include "../../NDS.h"
#include "../../GPU.h"
#include "../../GPU3D_Soft.h"
#include "../../SPU.h"
#include "../../Platform.h"
#include "../../Args.h"
// Helper function to load binary file to std::array or buffer
bool LoadFile(const char* path, u8* buffer, size_t size)
{
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    size_t read = fread(buffer, 1, size, f);
    fclose(f);
    return read == size;
}

bool LoadBoolSetting(const char* path, bool defaultValue)
{
    FILE* f = fopen(path, "rb");
    if (!f) return defaultValue;

    int c = fgetc(f);
    fclose(f);

    if (c == '0' || c == 'n' || c == 'N' || c == 'f' || c == 'F')
        return false;
    if (c == '1' || c == 'y' || c == 'Y' || c == 't' || c == 'T')
        return true;

    return defaultValue;
}

void SaveBoolSetting(const char* path, bool value)
{
    FILE* f = fopen(path, "wb");
    if (!f) return;

    fputs(value ? "1\n" : "0\n", f);
    fclose(f);
}

inline u16 ConvertToRGB565(u32 color)
{
    // melonDS software framebuffers are 0xAARRGGBB in host-endian u32s.
    return static_cast<u16>(((color >> 19) & 0x1F) << 11 |
                            ((color >> 10) & 0x3F) << 5 |
                            ((color >> 3) & 0x1F));
}

const u8 Font8x8[][8] = {
    {0x3C, 0x66, 0x6E, 0x7E, 0x76, 0x66, 0x3C, 0x00}, // '0'
    {0x18, 0x18, 0x38, 0x18, 0x18, 0x18, 0x7E, 0x00}, // '1'
    {0x3C, 0x66, 0x0C, 0x18, 0x30, 0x60, 0x7E, 0x00}, // '2'
    {0x3C, 0x66, 0x06, 0x1C, 0x06, 0x66, 0x3C, 0x00}, // '3'
    {0x06, 0x0E, 0x1E, 0x36, 0x7E, 0x06, 0x06, 0x00}, // '4'
    {0x7E, 0x60, 0x7C, 0x06, 0x06, 0x66, 0x3C, 0x00}, // '5'
    {0x3C, 0x66, 0x60, 0x7C, 0x66, 0x66, 0x3C, 0x00}, // '6'
    {0x7E, 0x66, 0x0C, 0x18, 0x30, 0x30, 0x30, 0x00}, // '7'
    {0x3C, 0x66, 0x66, 0x3C, 0x66, 0x66, 0x3C, 0x00}, // '8'
    {0x3C, 0x66, 0x66, 0x3E, 0x06, 0x66, 0x3C, 0x00}, // '9'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x00}, // '.'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // ' '
    {0x7E, 0x60, 0x7C, 0x60, 0x60, 0x60, 0x60, 0x00}, // 'F'
    {0x7C, 0x66, 0x66, 0x7C, 0x60, 0x60, 0x60, 0x00}, // 'P'
    {0x3C, 0x66, 0x30, 0x1C, 0x06, 0x66, 0x3C, 0x00}  // 'S'
};

inline int GetCharIndex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c == '.') return 10;
    if (c == ' ') return 11;
    if (c == 'F' || c == 'f') return 12;
    if (c == 'P' || c == 'p') return 13;
    if (c == 'S' || c == 's') return 14;
    return 11;
}

inline void DrawChar(u16* fb, u16 stride, int startX, int startY, char c, u16 color)
{
    int idx = GetCharIndex(c);
    for (int y = 0; y < 8; y++)
    {
        u8 row = Font8x8[idx][y];
        for (int x = 0; x < 8; x++)
        {
            if (row & (1 << (7 - x)))
            {
                int px = startX + x;
                int py = startY + y;
                if (px >= 0 && px < 400 && py >= 0 && py < 240)
                {
                    fb[px * stride + (stride - 1 - py)] = color;
                }
            }
        }
    }
}

inline void DrawString(u16* fb, u16 stride, int startX, int startY, const char* str, u16 color)
{
    int x = startX;
    while (*str)
    {
        DrawChar(fb, stride, x, startY, *str, color);
        x += 8;
        str++;
    }
}

inline void BlitScaled125x(const u32* src, u16* dst, u16 dstStride, int dstXOffset,
                           const std::array<u16, 320>& srcX,
                           const std::array<u16, 240>& srcY)
{
    for (int dy = 0; dy < 240; dy++)
    {
        const u32* srcRow = &src[srcY[dy] * 256];
        u16* dstColumn = &dst[dstXOffset * dstStride + (dstStride - 1 - dy)];

        for (int dx = 0; dx < 320; dx++)
        {
            dstColumn[dx * dstStride] = ConvertToRGB565(srcRow[srcX[dx]]);
        }
    }
}

inline void BlitNative1x(const u32* src, u16* dst, u16 dstStride, int dstXOffset, int dstYOffset)
{
    for (int sy = 0; sy < 192; sy++)
    {
        const u32* srcRow = &src[sy * 256];
        u16* dstColumn = &dst[dstXOffset * dstStride + (dstStride - 1 - (dstYOffset + sy))];

        for (int sx = 0; sx < 256; sx++)
        {
            dstColumn[sx * dstStride] = ConvertToRGB565(srcRow[sx]);
        }
    }
}

struct FrameProfile
{
    u64 Input = 0;
    u64 Emulation = 0;
    u64 Blit = 0;
    u64 Present = 0;
    u64 VBlank = 0;
    u64 Total = 0;

    void Reset()
    {
        Input = 0;
        Emulation = 0;
        Blit = 0;
        Present = 0;
        VBlank = 0;
        Total = 0;
    }
};

#ifdef MELON3DS_PROFILE
struct CoreProfileSummary
{
    std::array<u64, static_cast<size_t>(melonDS::NDSProfileBucket::Count)> Buckets {};
    u64 Total = 0;

    void Add(const melonDS::NDSFrameProfile& frame)
    {
        for (size_t i = 0; i < Buckets.size(); i++)
            Buckets[i] += frame.Buckets[i];
        Total += frame.Total;
    }

    void Reset()
    {
        Buckets.fill(0);
        Total = 0;
    }
};

const char* CoreProfileBucketName(melonDS::NDSProfileBucket bucket)
{
    switch (bucket)
    {
    case melonDS::NDSProfileBucket::ARM9: return "ARM9";
    case melonDS::NDSProfileBucket::ARM7: return "ARM7";
    case melonDS::NDSProfileBucket::GPU2D: return "GPU2D";
    case melonDS::NDSProfileBucket::GPU3D: return "GPU3D";
    case melonDS::NDSProfileBucket::SPU: return "SPU";
    case melonDS::NDSProfileBucket::DMA: return "DMA";
    case melonDS::NDSProfileBucket::Timers: return "timers";
    case melonDS::NDSProfileBucket::Scheduler: return "scheduler";
    case melonDS::NDSProfileBucket::Cartridge: return "cart";
    case melonDS::NDSProfileBucket::SaveIO: return "saveio";
    default: return "unknown";
    }
}
#endif

int main(int argc, char* argv[])
{
    // RGB565 halves 3DS framebuffer bandwidth versus RGBA8. The DS source
    // framebuffer stays 32-bit; conversion happens during the final blit.
    gfxInit(GSP_RGB565_OES, GSP_RGB565_OES, false);
    
    // 1. Create directory structure
    mkdir("sdmc:/Melon3DS", 0777);

    // Redirect stdout and stderr to the log file on the SD card
    freopen("sdmc:/Melon3DS/melon3ds.log", "w", stdout);
    setvbuf(stdout, NULL, _IOLBF, 0);
    freopen("sdmc:/Melon3DS/melon3ds.log", "a", stderr);
    setvbuf(stderr, NULL, _IOLBF, 0);

    printf("=== Melon3DS Log Started ===\n");
    printf("*** Melon3DS v1.1 Bootstrap (Compiled: %s %s) ***\n\n", __DATE__, __TIME__);
    
    u16 topW = 0, topH = 0;
    u16 botW = 0, botH = 0;
    gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &topW, &topH);
    gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &botW, &botH);
    printf("Top FB dimensions: %dx%d\n", topW, topH);
    printf("Bottom FB dimensions: %dx%d\n\n", botW, botH);
    
    // Enable 804 MHz mode and L2 cache on New 3DS
    bool isNew3DS = false;
    APT_CheckNew3DS(&isNew3DS);
    if (isNew3DS)
    {
        osSetSpeedupEnable(true);
        printf("New 3DS detected. 804MHz and L2 enabled.\n");
    }
    else
    {
        printf("Warning: Running on Old 3DS (unsupported).\n");
    }

    printf("Creating directories on SD...\n");
    mkdir("sdmc:/Melon3DS/roms", 0777);
    mkdir("sdmc:/Melon3DS/save", 0777);
    mkdir("sdmc:/Melon3DS/states", 0777);
    mkdir("sdmc:/Melon3DS/config", 0777);

    const char* threadedRendererCfg = "sdmc:/Melon3DS/config/threaded_renderer.cfg";
    bool threadedRenderer = isNew3DS && LoadBoolSetting(threadedRendererCfg, true);
    SaveBoolSetting(threadedRendererCfg, threadedRenderer);
    printf("Threaded software renderer: %s (%s)\n",
           threadedRenderer ? "enabled" : "disabled",
           threadedRendererCfg);

    // 2. Check and load BIOS files
    printf("Loading BIOS files...\n");
    auto arm9bios = std::make_unique<melonDS::ARM9BIOSImage>();
    auto arm7bios = std::make_unique<melonDS::ARM7BIOSImage>();
    
    bool hasBIOS9 = LoadFile("sdmc:/Melon3DS/bios9.bin", arm9bios->data(), arm9bios->size());
    bool hasBIOS7 = LoadFile("sdmc:/Melon3DS/bios7.bin", arm7bios->data(), arm7bios->size());
    
    if (hasBIOS9) printf(" - bios9.bin: OK\n");
    else printf(" - bios9.bin: MISSING (falling back to FreeBIOS)\n");
    
    if (hasBIOS7) printf(" - bios7.bin: OK\n");
    else printf(" - bios7.bin: MISSING (falling back to FreeBIOS)\n");

    melonDS::Firmware firmware(0);
    FILE* ff = fopen("sdmc:/Melon3DS/firmware.bin", "rb");
    if (ff)
    {
        fseek(ff, 0, SEEK_END);
        size_t sz = ftell(ff);
        fseek(ff, 0, SEEK_SET);
        if (sz == 256*1024 || sz == 512*1024)
        {
            std::vector<u8> fw_data(sz);
            fread(fw_data.data(), 1, sz, ff);
            firmware = melonDS::Firmware(fw_data.data(), fw_data.size());
            printf(" - firmware.bin: OK (%dKB)\n", static_cast<int>(sz / 1024));
        }
        fclose(ff);
    }
    else
    {
        printf(" - firmware.bin: MISSING (falling back to FreeFirmware)\n");
    }

    // 3. Load ROM
    const char* romPath = "sdmc:/Melon3DS/roms/test.nds";
    printf("\nLoading ROM: %s...\n", romPath);
    
    FILE* romFile = fopen(romPath, "rb");
    if (!romFile)
    {
        printf("\nError: test.nds not found!\n");
        printf("Place your ROM at: %s\n", romPath);
        printf("Press START+SELECT to exit.\n");
        
        while (aptMainLoop())
        {
            hidScanInput();
            u32 kDown = hidKeysDown();
            if ((kDown & KEY_START) && (kDown & KEY_SELECT))
                break;
            gfxFlushBuffers();
            gfxSwapBuffers();
            gspWaitForVBlank();
        }
        gfxExit();
        return 0;
    }
    
    fseek(romFile, 0, SEEK_END);
    size_t romLen = ftell(romFile);
    fseek(romFile, 0, SEEK_SET);
    
    auto romData = std::make_unique<u8[]>(romLen);
    fread(romData.get(), 1, romLen, romFile);
    fclose(romFile);
    printf("ROM size: %d bytes. Parsing...\n", static_cast<int>(romLen));

    // Load save data if exists
    std::unique_ptr<u8[]> saveBuffer = nullptr;
    u32 saveLen = 0;
    FILE* saveFile = fopen("sdmc:/Melon3DS/save/test.sav", "rb");
    if (saveFile)
    {
        fseek(saveFile, 0, SEEK_END);
        saveLen = ftell(saveFile);
        fseek(saveFile, 0, SEEK_SET);
        saveBuffer = std::make_unique<u8[]>(saveLen);
        fread(saveBuffer.get(), 1, saveLen, saveFile);
        fclose(saveFile);
        printf("Save data loaded: %d bytes\n", static_cast<int>(saveLen));
    }

    // Parse NDSCart
    melonDS::NDSCart::NDSCartArgs cartargs {
        .SDCard = std::nullopt,
        .SRAM = std::move(saveBuffer),
        .SRAMLength = saveLen
    };
    
    auto cart = melonDS::NDSCart::ParseROM(std::move(romData), romLen, nullptr, std::move(cartargs));
    if (!cart)
    {
        printf("Error: Failed to parse DS ROM!\n");
        printf("Press START+SELECT to exit.\n");
        while (aptMainLoop())
        {
            hidScanInput();
            u32 kDown = hidKeysDown();
            if ((kDown & KEY_START) && (kDown & KEY_SELECT))
                break;
            gfxFlushBuffers();
            gfxSwapBuffers();
            gspWaitForVBlank();
        }
        gfxExit();
        return 0;
    }
    printf("Cartridge parsed successfully.\n");

    // 4. Initialize emulator instance
    melonDS::NDSArgs ndsargs;
    ndsargs.JIT = std::nullopt; // Disable JIT for bootstrap mode
    ndsargs.ARM9BIOS = std::move(arm9bios);
    ndsargs.ARM7BIOS = std::move(arm7bios);
    ndsargs.Firmware = std::move(firmware);
    
    printf("Initializing melonDS core...\n");
    auto nds = std::make_unique<melonDS::NDS>(std::move(ndsargs), nullptr);
    if (auto* softRenderer = dynamic_cast<melonDS::SoftRenderer*>(&nds->GetRenderer3D()))
    {
        softRenderer->SetThreaded(threadedRenderer, nds->GPU);
    }
    nds->SetNDSCart(std::move(cart));
    nds->Reset();
    nds->SetupDirectBoot(romPath);
    nds->Start();
    
    printf("Starting emulation. Entering frame loop.\n");
    printf("Press ZL/ZR to toggle 1:1 and 1.25x modes.\n");
    printf("Press START+SELECT to exit.\n");
    
    // Main loop parameters
    bool use125xScale = true; // Default to 1.25x scaling
    float currentFPS = 0.0f;
    std::array<u16, 320> scale125xSrcX {};
    std::array<u16, 240> scale125xSrcY {};

    for (int x = 0; x < 320; x++)
        scale125xSrcX[x] = static_cast<u16>((x * 4) / 5);
    for (int y = 0; y < 240; y++)
        scale125xSrcY[y] = static_cast<u16>((y * 4) / 5);
    
    u64 lastTime = osGetTime();
    u64 lastTime10 = osGetTime();
    int frameCount = 0;
    FrameProfile profile;
#ifdef MELON3DS_PROFILE
    CoreProfileSummary coreProfile;
#endif

    // Loop
    while (aptMainLoop())
    {
        u64 frameStart = osGetTime();

        // Scan keys
        hidScanInput();
        u32 kDown = hidKeysDown();
        u32 kHeld = hidKeysHeld();
        u32 kInput = kDown | kHeld;

        // Check exit
        if ((kDown & KEY_START) && (kDown & KEY_SELECT))
            break;

        // Toggle scaling mode
        if (kDown & (KEY_ZL | KEY_ZR))
        {
            use125xScale = !use125xScale;
        }

        // 5. Map inputs (active low, 1 = released, 0 = pressed)
        u32 dsMask = 0xFFF;
        if (kInput & KEY_A)      dsMask &= ~(1 << 0); // A
        if (kInput & KEY_B)      dsMask &= ~(1 << 1); // B
        if (kInput & KEY_SELECT) dsMask &= ~(1 << 2); // Select
        if (kInput & KEY_START)  dsMask &= ~(1 << 3); // Start
        if (kInput & (KEY_DRIGHT | KEY_CPAD_RIGHT)) dsMask &= ~(1 << 4); // Right
        if (kInput & (KEY_DLEFT  | KEY_CPAD_LEFT))  dsMask &= ~(1 << 5); // Left
        if (kInput & (KEY_DUP    | KEY_CPAD_UP))    dsMask &= ~(1 << 6); // Up
        if (kInput & (KEY_DDOWN  | KEY_CPAD_DOWN))  dsMask &= ~(1 << 7); // Down
        if (kInput & KEY_R)      dsMask &= ~(1 << 8); // R
        if (kInput & KEY_L)      dsMask &= ~(1 << 9); // L
        if (kInput & KEY_X)      dsMask &= ~(1 << 10); // X
        if (kInput & KEY_Y)      dsMask &= ~(1 << 11); // Y

        nds->SetKeyMask(dsMask);

        // Map touch screen input
        if (kHeld & KEY_TOUCH)
        {
            touchPosition touch;
            hidTouchRead(&touch);
            
            u16 ds_x = 0;
            u16 ds_y = 0;
            if (use125xScale)
            {
                // Fullscreen 1.25x scaling mode (320x240 pixels)
                // Map (0-319, 0-239) to (0-255, 0-191)
                ds_x = (touch.px * 4) / 5;
                ds_y = (touch.py * 4) / 5;
            }
            else
            {
                // Native 1:1 centered mode (256x192 pixels)
                // Center offset: x = 32, y = 24
                if (touch.px >= 32 && touch.px < 32 + 256 &&
                    touch.py >= 24 && touch.py < 24 + 192)
                {
                    ds_x = touch.px - 32;
                    ds_y = touch.py - 24;
                }
            }
            
            // Send touch coordinates to emulator core
            nds->TouchScreen(ds_x, ds_y);
        }
        else
        {
            nds->ReleaseScreen();
        }

        u64 afterInput = osGetTime();

        // 6. Run emulator frame
        nds->RunFrame();
#ifdef MELON3DS_PROFILE
        coreProfile.Add(nds->GetLastFrameProfile());
#endif

        u64 afterEmulation = osGetTime();

        // 7. Render/Compositing to 3DS framebuffers
        int fbIndex = nds->GPU.FrontBuffer;
        const u32* srcTop = nds->GPU.Framebuffer[fbIndex][0].get();
        const u32* srcBottom = nds->GPU.Framebuffer[fbIndex][1].get();

        u16 topStride = 240, topHeight = 400;
        u16 botStride = 240, botHeight = 320;
        u16* destTop = (u16*)gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &topStride, &topHeight);
        u16* destBottom = (u16*)gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &botStride, &botHeight);
 
        // Clear backgrounds to black (so no garbage pixels remain)
        if (use125xScale)
        {
            // Clear only the left border (40 pixels wide) and right border (40 pixels wide) of top screen
            // Since bottom screen is completely overwritten by 320x240 copy, we do not clear it at all!
            memset(destTop, 0, 40 * topStride * sizeof(u16));
            memset(&destTop[360 * topStride], 0, 40 * topStride * sizeof(u16));
        }
        else
        {
            memset(destTop, 0, 400 * topStride * sizeof(u16));
            memset(destBottom, 0, 320 * botStride * sizeof(u16));
        }
 
        if (use125xScale)
        {
            // Fullscreen 1.25x scaling mode (320x240 pixels)
            // Top Screen (320x240 centered horizontally on 400x240)
            BlitScaled125x(srcTop, destTop, topStride, 40, scale125xSrcX, scale125xSrcY);
 
            // Bottom Screen (320x240 fills screen)
            BlitScaled125x(srcBottom, destBottom, botStride, 0, scale125xSrcX, scale125xSrcY);
        }
        else
        {
            // Native 1:1 centered mode (256x192 pixels)
            // Top Screen (256x192 centered on 400x240)
            BlitNative1x(srcTop, destTop, topStride, 72, 24);
 
            // Bottom Screen (256x192 centered on 320x240)
            BlitNative1x(srcBottom, destBottom, botStride, 32, 24);
        }
 
        // Draw FPS counter on the far top-left of the top screen (in the black border)
        if (currentFPS > 0.0f)
        {
            char fpsStr[16];
            snprintf(fpsStr, sizeof(fpsStr), "%0.2f FPS", currentFPS);
            DrawString(destTop, topStride, 8, 8, fpsStr, ConvertToRGB565(0xFF00FF00));
        }

        u64 afterBlit = osGetTime();
 
        // Flush and swap
        gfxFlushBuffers();
        gfxSwapBuffers();
        u64 afterPresent = osGetTime();
        u64 afterVBlank = afterPresent;
        if ((afterPresent - frameStart) < 17)
        {
            gspWaitForVBlank();
            afterVBlank = osGetTime();
        }

        profile.Input += afterInput - frameStart;
        profile.Emulation += afterEmulation - afterInput;
        profile.Blit += afterBlit - afterEmulation;
        profile.Present += afterPresent - afterBlit;
        profile.VBlank += afterVBlank - afterPresent;
        profile.Total += afterVBlank - frameStart;
 
        frameCount++;
        if (frameCount % 10 == 0)
        {
            u64 currentTime = osGetTime();
            u64 diff = currentTime - lastTime10;
            if (diff == 0) diff = 1;
            currentFPS = 10000.0f / (float)diff;
            lastTime10 = currentTime;
        }
 
        if (frameCount % 60 == 0)
        {
            u64 currentTime = osGetTime();
            u64 diff = currentTime - lastTime;
            if (diff == 0) diff = 1; // Prevent division by zero
            printf("Frame %d. Last 60 frames took %llu ms (Avg: %llu ms/frame, FPS: %.2f)\n",
                   frameCount, diff, diff / 60, 60000.0 / (double)diff);
            printf("  NDS status: Running=%d, CPUStop=0x%X\n",
                   nds->IsRunning() ? 1 : 0, nds->CPUStop);
            printf("  ARM9 PC=0x%08X (Halted=%d, Cycles=%d)\n",
                   nds->ARM9.R[15], nds->ARM9.Halted, nds->ARM9.Cycles);
            printf("  ARM7 PC=0x%08X (Halted=%d, Cycles=%d)\n",
                   nds->ARM7.R[15], nds->ARM7.Halted, nds->ARM7.Cycles);

            auto pct = [](u64 value, u64 total) -> unsigned
            {
                if (total == 0) return 0;
                return static_cast<unsigned>((value * 100 + total / 2) / total);
            };

            printf("  Profile: input=%llums (%u%%), emu=%llums (%u%%), blit=%llums (%u%%), present=%llums (%u%%), vblank=%llums (%u%%), total=%llums\n",
                   profile.Input, pct(profile.Input, profile.Total),
                   profile.Emulation, pct(profile.Emulation, profile.Total),
                   profile.Blit, pct(profile.Blit, profile.Total),
                   profile.Present, pct(profile.Present, profile.Total),
                   profile.VBlank, pct(profile.VBlank, profile.Total),
                   profile.Total);
#ifdef MELON3DS_PROFILE
            auto pctUS = [](u64 value, u64 total) -> unsigned
            {
                if (total == 0) return 0;
                return static_cast<unsigned>((value * 100 + total / 2) / total);
            };
            auto msUS = [](u64 value) -> double
            {
                return (double)value / 1000.0;
            };

            printf("  Core Profile: total=%.2fms (avg %.2fms/frame)\n",
                   msUS(coreProfile.Total), msUS(coreProfile.Total) / 60.0);
            for (u32 i = 0; i < static_cast<u32>(melonDS::NDSProfileBucket::Count); i++)
            {
                auto bucket = static_cast<melonDS::NDSProfileBucket>(i);
                u64 value = coreProfile.Buckets[i];
                printf("    %s=%.2fms (%u%%)\n",
                       CoreProfileBucketName(bucket), msUS(value), pctUS(value, coreProfile.Total));
            }
#endif
            profile.Reset();
#ifdef MELON3DS_PROFILE
            coreProfile.Reset();
#endif
            lastTime = currentTime;
        }
    }

    // De-initialize core
    nds.reset();

    // Exit graphics
    gfxExit();
    return 0;
}
