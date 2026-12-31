/*
 * murmulator-os (RP2040) platform layer for tinyphysicsengine demos.
 *
 * This is the only translation unit that includes m-os-api.h.  Keeping the
 * API header here avoids its preprocessing workarounds (for example the
 * "switch" macro) leaking into tinyphysicsengine.h and small3dlib.h.
 */
#ifndef TPE_MOS_PLATFORM_PICO2
#define TPE_MOS_PLATFORM_PICO2 0
#endif

#include "m-os-api.h"
#if !TPE_MOS_PLATFORM_PICO2
#include "m-os-api-math.h"
#include "m-os-api-sdtfn.h"
#endif
#include "m-os-api-timer.h"

#include "mos_platform.h"

#define MOS_OUTPUT_WIDTH  320u
#define MOS_OUTPUT_HEIGHT 240u
#define MOS_FPS           30u
#define MOS_FRAME_US      (1000000u / MOS_FPS)
#define MOS_KEY_HOLD_US   180000u

/* Video modes provided by the M-OS loadable drivers. */
#define MODE_VGA_8BPP  7  /* vga.drv: 320x240, 8 bpp, RGB222 */
#define MODE_VGA_4BPP  6  /* vga.drv: 320x240, 4 bpp, 16 colors */
#define MODE_HDMI_4BPP 2  /* hdmi.drv: 320x240, 4 bpp, 16 fixed colors */
#define MODE_RGB_8BPP  1  /* rgb.drv: 320x240, 8 bpp, palette indices */

/* Minimum free heap needed before asking the loadable driver to allocate
   its screen buffer.  A failed set_screen() can leave the video driver
   without a buffer, so never try a mode that cannot fit.  The VGA line
   buffer (3200 bytes) is allocated before the screen buffer; leave some
   margin for allocator headers. */
#define MOS_HEAP_MIN_8BPP 82000u
#define MOS_HEAP_MIN_4BPP 44000u

#define KEY_UP   17
#define KEY_DOWN 18
#define KEY_ESC  27

#ifndef TPE_MOS_DEBUG_LOG
#define TPE_MOS_DEBUG_LOG 0
#endif

_Static_assert(MOS_SCREEN_WIDTH > 0 && MOS_SCREEN_WIDTH <= MOS_OUTPUT_WIDTH,
    "internal screen width is out of range");
_Static_assert(MOS_SCREEN_HEIGHT > 0 && MOS_SCREEN_HEIGHT <= MOS_OUTPUT_HEIGHT,
    "internal screen height is out of range");

static uint8_t screen[MOS_SCREEN_WIDTH * MOS_SCREEN_HEIGHT];
static uint8_t palette[256];
static uint32_t expandedRow[MOS_OUTPUT_WIDTH / 4];
static uint16_t xLut[MOS_OUTPUT_WIDTH];
static uint16_t yLut[MOS_OUTPUT_HEIGHT];

typedef enum {
    VIDEO_KIND_VGA_RGB222 = 0, /* raw RGB222 bytes */
    VIDEO_KIND_VGA_4BIT,       /* packed nibbles, VGA mode 6 palette */
    VIDEO_KIND_HDMI_4BIT,      /* packed nibbles, HDMI mode 2 palette */
    VIDEO_KIND_RGB_PALETTE     /* 8-bit indices into TV grayscale+CGA palette */
} VideoKind;

static uint8_t *videoBuffer;
static int previousMode;
static int selectedMode;
static uint8_t videoBpp;
static VideoKind videoKind;
static bool videoActive;
static uint32_t nextFrameUs;
static uint32_t frameCount;

#if TPE_MOS_DEBUG_LOG
static void debugLog(const char *text)
{
    FIL file;
    UINT written;

    if (f_open(&file, "/tpe_debug.txt", FA_WRITE | FA_OPEN_APPEND) == FR_OK) {
        f_write(&file, text, strlen(text), &written);
        f_close(&file);
    }
}

static void debugResetLog(void)
{
    FIL file;

    if (f_open(&file, "/tpe_debug.txt", FA_WRITE | FA_CREATE_ALWAYS) == FR_OK)
        f_close(&file);
}
#else
#define debugLog(text) ((void)0)
#define debugResetLog() ((void)0)
#endif

static uint32_t keyUntilUs[MOS_BUTTON_COUNT];
static uint8_t previousButtons;
static uint8_t currentButtons;
static uint8_t justButtons;
static bool exitRequested;

static uint8_t rgb332ToMos(uint8_t c)
{
    /* RGB332: RRR GGG BB -> RGB222 in the lower six bits: RR GG BB. */
    return (uint8_t)(((c >> 2) & 0x30u) |
                     ((c >> 1) & 0x0Cu) |
                     (c & 0x03u));
}

static void build8BitPalette(void)
{
    uint32_t i;

    for (i = 0; i < 256u; ++i)
        palette[i] = rgb332ToMos((uint8_t)i);
}

/* Colors of indices 200..215 of the HDMI/TV drivers (video_text_colors). */
static const uint8_t textColors[16][3] = {
    { 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0xC4 },
    { 0x00, 0xC4, 0x00 }, { 0x00, 0xC4, 0xC4 },
    { 0xC4, 0x00, 0x00 }, { 0xC4, 0x00, 0xC4 },
    { 0xC4, 0x7E, 0x00 }, { 0xC4, 0xC4, 0xC4 },
    { 0x4E, 0x4E, 0x4E }, { 0x4E, 0x4E, 0xDC },
    { 0x4E, 0xDC, 0x4E }, { 0x4E, 0xF3, 0xF3 },
    { 0xDC, 0x4E, 0x4E }, { 0xF3, 0x4E, 0xF3 },
    { 0xF3, 0xF3, 0x4E }, { 0xFF, 0xFF, 0xFF }
};

/* Fixed 16-color palette of vga.drv graphics mode 6 (RGB222 levels 0/2/3). */
static const uint8_t vgaColors[16][3] = {
    { 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0xAA },
    { 0x00, 0xAA, 0x00 }, { 0x00, 0xAA, 0xAA },
    { 0xAA, 0x00, 0x00 }, { 0xAA, 0x00, 0xAA },
    { 0xAA, 0xAA, 0x00 }, { 0xAA, 0xAA, 0xAA },
    { 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0xFF },
    { 0x00, 0xFF, 0x00 }, { 0x00, 0xFF, 0xFF },
    { 0xFF, 0x00, 0x00 }, { 0xFF, 0x00, 0xFF },
    { 0xFF, 0xFF, 0x00 }, { 0xFF, 0xFF, 0xFF }
};

static uint32_t colorDistance(int32_t r, int32_t g, int32_t b,
    int32_t cr, int32_t cg, int32_t cb)
{
    const int32_t dr = r - cr;
    const int32_t dg = g - cg;
    const int32_t db = b - cb;
    return (uint32_t)(2 * dr * dr + 4 * dg * dg + db * db);
}

static void build4BitPalette(const uint8_t colors[16][3])
{
    uint32_t i;
    uint32_t j;

    for (i = 0; i < 256u; ++i) {
        const int32_t r = (int32_t)(((i >> 5) & 7u) * 255u / 7u);
        const int32_t g = (int32_t)(((i >> 2) & 7u) * 255u / 7u);
        const int32_t b = (int32_t)((i & 3u) * 85u);
        uint32_t bestDistance = 0xFFFFFFFFu;
        uint8_t bestIndex = 0u;

        for (j = 0; j < 16u; ++j) {
            const uint32_t distance = colorDistance(r, g, b,
                colors[j][0], colors[j][1], colors[j][2]);

            if (distance < bestDistance) {
                bestDistance = distance;
                bestIndex = (uint8_t)j;
            }
        }

        palette[i] = bestIndex;
    }
}

static void buildRgbPalette(void)
{
    /* rgb.drv mode 1 uses an 8-bit palette: 0..199 and 216..239 are
       grayscale, 200..215 are the same 16 fixed text colors. */
    uint32_t i;
    uint32_t j;

    for (i = 0; i < 256u; ++i) {
        const int32_t r = (int32_t)(((i >> 5) & 7u) * 255u / 7u);
        const int32_t g = (int32_t)(((i >> 2) & 7u) * 255u / 7u);
        const int32_t b = (int32_t)((i & 3u) * 85u);
        uint32_t bestDistance = 0xFFFFFFFFu;
        uint8_t bestIndex = 0u;

        for (j = 0; j < 240u; ++j) {
            int32_t cr;
            int32_t cg;
            int32_t cb;
            uint32_t distance;

            if (j >= 200u && j < 216u) {
                cr = textColors[j - 200u][0];
                cg = textColors[j - 200u][1];
                cb = textColors[j - 200u][2];
            } else {
                cr = (int32_t)j;
                cg = (int32_t)j;
                cb = (int32_t)j;
            }

            distance = colorDistance(r, g, b, cr, cg, cb);

            if (distance < bestDistance) {
                bestDistance = distance;
                bestIndex = (uint8_t)j;
            }
        }

        palette[i] = bestIndex;
    }
}

static bool tryVideoMode(int mode, uint8_t bpp, VideoKind kind)
{
    const uint32_t expectedSize =
        (MOS_OUTPUT_WIDTH * MOS_OUTPUT_HEIGHT * (uint32_t)bpp) >> 3;

    if (!graphics_set_mode(mode))
        return false;

    if (get_screen_width() == MOS_OUTPUT_WIDTH &&
        get_screen_height() == MOS_OUTPUT_HEIGHT &&
        get_screen_bitness() == bpp &&
        get_buffer_size() >= expectedSize) {
        uint8_t *buffer = get_buffer();

        if (buffer) {
            videoBuffer = buffer;
            videoBpp = bpp;
            videoKind = kind;
            selectedMode = mode;
            return true;
        }
    }

    graphics_set_mode(previousMode);
    return false;
}

bool mosInit(const char *appName)
{
    const char *name = appName ? appName : "tpe";
    const size_t freeHeap = xPortGetFreeHeapSize();
    bool modeOk = false;
    uint32_t i;
#if TPE_MOS_DEBUG_LOG
    char line[160];
#endif

    previousMode = graphics_get_mode();
    debugResetLog();
#if TPE_MOS_DEBUG_LOG
    snprintf(line, sizeof(line),
        "init %s: prev_mode=%d heap=%u mode_fn=%08lx\n",
        name, previousMode, (unsigned)freeHeap,
        (unsigned long)(uintptr_t)&mosInit);
    debugLog(line);
#endif

    videoBuffer = 0;
    videoBpp = 0;
    selectedMode = -1;

    if (freeHeap >= MOS_HEAP_MIN_8BPP)
        modeOk = tryVideoMode(MODE_VGA_8BPP, 8u, VIDEO_KIND_VGA_RGB222);

    if (!modeOk && freeHeap >= MOS_HEAP_MIN_4BPP)
        modeOk = tryVideoMode(MODE_VGA_4BPP, 4u, VIDEO_KIND_VGA_4BIT);

    if (!modeOk && freeHeap >= MOS_HEAP_MIN_4BPP)
        modeOk = tryVideoMode(MODE_HDMI_4BPP, 4u, VIDEO_KIND_HDMI_4BIT);

    if (!modeOk && freeHeap >= MOS_HEAP_MIN_8BPP)
        modeOk = tryVideoMode(MODE_RGB_8BPP, 8u, VIDEO_KIND_RGB_PALETTE);

    if (!modeOk) {
        printf("%s: no supported graphics mode (free heap %u bytes). "
               "Expected VGA mode 7/6, HDMI mode 2 or RGB mode 1; "
               "load the matching /MOS/*.drv from the M-OS release.\n",
               name, (unsigned)freeHeap);
        return false;
    }

#if TPE_MOS_DEBUG_LOG
    snprintf(line, sizeof(line),
        "video: mode=%d kind=%u bpp=%u buffer=%08lx size=%u heap_after=%u\n",
        selectedMode, (unsigned)videoKind, (unsigned)videoBpp,
        (unsigned long)(uintptr_t)videoBuffer, (unsigned)get_buffer_size(),
        (unsigned)xPortGetFreeHeapSize());
    debugLog(line);
#endif

    graphics_set_con_pos(-1, -1);

    if (videoKind == VIDEO_KIND_HDMI_4BIT)
        build4BitPalette(textColors);
    else if (videoKind == VIDEO_KIND_VGA_4BIT)
        build4BitPalette(vgaColors);
    else if (videoKind == VIDEO_KIND_RGB_PALETTE)
        buildRgbPalette();
    else
        build8BitPalette();

    for (i = 0; i < MOS_OUTPUT_WIDTH; ++i)
        xLut[i] = (uint16_t)((i * MOS_SCREEN_WIDTH) / MOS_OUTPUT_WIDTH);

    for (i = 0; i < MOS_OUTPUT_HEIGHT; ++i)
        yLut[i] = (uint16_t)((i * MOS_SCREEN_HEIGHT) / MOS_OUTPUT_HEIGHT);

    for (i = 0; i < MOS_BUTTON_COUNT; ++i)
        keyUntilUs[i] = 0u;

    previousButtons = 0u;
    currentButtons = 0u;
    justButtons = 0u;
    exitRequested = false;
    marked_to_exit = false;
    frameCount = 0u;
    nextFrameUs = time_us_32();
    videoActive = true;

    return true;
}

void mosShutdown(void)
{
#if TPE_MOS_DEBUG_LOG
    char line[128];
#endif

    if (!videoActive)
        return;

#if TPE_MOS_DEBUG_LOG
    snprintf(line, sizeof(line), "shutdown frames=%u heap=%u\n",
        (unsigned)frameCount, (unsigned)xPortGetFreeHeapSize());
    debugLog(line);
#endif

    videoActive = false;
    graphics_set_mode(previousMode);
    graphics_set_con_pos(0, 0);
}

void mosClear(uint8_t color)
{
    memset(screen, color, sizeof(screen));
}

void mosDrawPixel(int x, int y, uint8_t color)
{
    if ((unsigned)x >= MOS_SCREEN_WIDTH || (unsigned)y >= MOS_SCREEN_HEIGHT)
        return;

    screen[(uint32_t)y * MOS_SCREEN_WIDTH + (uint32_t)x] = color;
}

void mosPresent(void)
{
    uint8_t *row = (uint8_t *)expandedRow;
    int lastSourceY = -1;
    uint32_t x, y, i;

    if (!videoActive || !videoBuffer)
        return;

    for (y = 0; y < MOS_OUTPUT_HEIGHT; ++y) {
        const uint32_t sourceY = yLut[y];

        if ((int)sourceY != lastSourceY) {
            const uint8_t *source = screen + sourceY * MOS_SCREEN_WIDTH;

            for (x = 0; x < MOS_OUTPUT_WIDTH; ++x)
                row[x] = palette[source[xLut[x]]];

            lastSourceY = (int)sourceY;
        }

        if (videoBpp == 8u) {
            uint32_t *dst32 = (uint32_t *)(videoBuffer + y * MOS_OUTPUT_WIDTH);

            for (i = 0; i < MOS_OUTPUT_WIDTH / 4u; ++i)
                dst32[i] = expandedRow[i];
        } else {
            /* hdmi.drv mode 2: 4 bits per pixel, low nibble is the left pixel. */
            uint8_t *dst = videoBuffer + y * (MOS_OUTPUT_WIDTH / 2u);

            for (x = 0; x < MOS_OUTPUT_WIDTH / 2u; ++x) {
                dst[x] = (uint8_t)((row[x * 2u] & 0x0Fu) |
                                   (row[x * 2u + 1u] << 4));
            }
        }
    }

    ++frameCount;
#if TPE_MOS_DEBUG_LOG
    if (frameCount <= 5u || (frameCount % 30u) == 0u) {
        char line[96];

        snprintf(line, sizeof(line), "frame=%u heap=%u\n",
            (unsigned)frameCount, (unsigned)xPortGetFreeHeapSize());
        debugLog(line);
    }
#endif
}

static void holdKey(MosButton button, uint32_t now)
{
    if ((unsigned)button < MOS_BUTTON_COUNT)
        keyUntilUs[button] = now + MOS_KEY_HOLD_US;
}

bool mosUpdateInput(void)
{
    uint8_t pad1 = 0u;
    uint8_t pad2 = 0u;
    uint8_t padMask = 0u;
    uint8_t keyMask = 0u;
    uint32_t now;
    uint32_t i;
    char key;

    if (marked_to_exit || exitRequested) {
        debugLog("input: exit requested before poll\n");
        return false;
    }

    nespad_stat(&pad1, &pad2);
    (void)pad2;

    if (pad1 & DPAD_LEFT)   padMask |= MOS_BUTTON_MASK(MOS_BUTTON_LEFT);
    if (pad1 & DPAD_RIGHT)  padMask |= MOS_BUTTON_MASK(MOS_BUTTON_RIGHT);
    if (pad1 & DPAD_UP)     padMask |= MOS_BUTTON_MASK(MOS_BUTTON_UP);
    if (pad1 & DPAD_DOWN)   padMask |= MOS_BUTTON_MASK(MOS_BUTTON_DOWN);
    if (pad1 & DPAD_A)      padMask |= MOS_BUTTON_MASK(MOS_BUTTON_A);
    if (pad1 & DPAD_B)      padMask |= MOS_BUTTON_MASK(MOS_BUTTON_B);
    if (pad1 & DPAD_SELECT) padMask |= MOS_BUTTON_MASK(MOS_BUTTON_C);
    if (pad1 & DPAD_START) {
        exitRequested = true;
        debugLog("input: pad START\n");
    }

    /* Keyboard fallback: WASD/arrows + Z/X/C, R resets, Esc/Q quits.
       M-OS reports key presses as events, so latch each key for a short time. */
    now = time_us_32();

    while ((key = getch_now()) != 0) {
        if (key == KEY_ESC || key == 'q' || key == 'Q') {
            exitRequested = true;
            debugLog("input: keyboard exit\n");
        }
        else if (key == 'a' || key == 'A')
            holdKey(MOS_BUTTON_LEFT, now);
        else if (key == 'd' || key == 'D')
            holdKey(MOS_BUTTON_RIGHT, now);
        else if (key == 'w' || key == 'W' || key == KEY_UP)
            holdKey(MOS_BUTTON_UP, now);
        else if (key == 's' || key == 'S' || key == KEY_DOWN)
            holdKey(MOS_BUTTON_DOWN, now);
        else if (key == 'z' || key == 'Z' || key == ' ')
            holdKey(MOS_BUTTON_A, now);
        else if (key == 'x' || key == 'X' || key == 'r' || key == 'R')
            holdKey(MOS_BUTTON_B, now);
        else if (key == 'c' || key == 'C')
            holdKey(MOS_BUTTON_C, now);
    }

    for (i = 0; i < MOS_BUTTON_COUNT; ++i) {
        if (keyUntilUs[i] != 0u && (int32_t)(keyUntilUs[i] - now) > 0)
            keyMask |= (uint8_t)(1u << i);
        else
            keyUntilUs[i] = 0u;
    }

    currentButtons = (uint8_t)(padMask | keyMask);
    justButtons = (uint8_t)(currentButtons & (uint8_t)~previousButtons);
    previousButtons = currentButtons;

    return !exitRequested && !marked_to_exit;
}

bool mosButtonPressed(MosButton button)
{
    return (currentButtons & MOS_BUTTON_MASK(button)) != 0u;
}

bool mosButtonJustPressed(MosButton button)
{
    return (justButtons & MOS_BUTTON_MASK(button)) != 0u;
}

void mosFrameDelay(void)
{
    uint32_t now;
    int32_t remaining;

    nextFrameUs += MOS_FRAME_US;
    now = time_us_32();
    remaining = (int32_t)(nextFrameUs - now);

    if (remaining > 1000) {
        const uint32_t ms = ((uint32_t)remaining + 999u) / 1000u;
        vTaskDelay((TickType_t)ms);
    }

    while ((int32_t)(time_us_32() - nextFrameUs) < 0) {
        /* Wait for the final fraction of the frame. */
    }

    if ((int32_t)(time_us_32() - nextFrameUs) > (int32_t)(MOS_FRAME_US * 3u))
        nextFrameUs = time_us_32();
}
