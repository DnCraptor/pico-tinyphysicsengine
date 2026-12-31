/*
 * murmulator-os (RP2040) platform layer for tinyphysicsengine demos.
 *
 * This is the only translation unit that includes m-os-api.h.  Keeping the
 * API header here avoids its preprocessing workarounds (for example the
 * "switch" macro) leaking into tinyphysicsengine.h and small3dlib.h.
 */
#include "m-os-api.h"
#include "m-os-api-math.h"
#include "m-os-api-sdtfn.h"
#include "m-os-api-timer.h"

#include "mos_platform.h"

#define MOS_OUTPUT_WIDTH  320u
#define MOS_OUTPUT_HEIGHT 240u
#define MOS_FPS           30u
#define MOS_FRAME_US      (1000000u / MOS_FPS)
#define MOS_KEY_HOLD_US   180000u

/* Video modes provided by the M-OS loadable drivers. */
#define MODE_VGA_8BPP  7  /* vga.drv: 320x240, 8 bpp, RGB222 */
#define MODE_HDMI_4BPP 2  /* hdmi.drv: 320x240, 4 bpp, 16 fixed colors */
#define MODE_RGB_8BPP  1  /* rgb.drv: 320x240, 8 bpp, RGB222 */

#define KEY_UP   17
#define KEY_DOWN 18
#define KEY_ESC  27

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
    VIDEO_KIND_HDMI_4BIT,      /* packed nibbles, 16-color palette */
    VIDEO_KIND_RGB_PALETTE     /* 8-bit indices into TV grayscale+CGA palette */
} VideoKind;

static uint8_t *videoBuffer;
static int previousMode;
static uint8_t videoBpp;
static VideoKind videoKind;
static bool videoActive;
static uint32_t nextFrameUs;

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

static uint32_t colorDistance(int32_t r, int32_t g, int32_t b,
    int32_t cr, int32_t cg, int32_t cb)
{
    const int32_t dr = r - cr;
    const int32_t dg = g - cg;
    const int32_t db = b - cb;
    return (uint32_t)(2 * dr * dr + 4 * dg * dg + db * db);
}

static void build4BitPalette(void)
{
    /* Fixed 16-color palette of hdmi.drv graphics mode 2. */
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
                textColors[j][0], textColors[j][1], textColors[j][2]);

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
    if (!graphics_set_mode(mode))
        return false;

    if (get_screen_width() == MOS_OUTPUT_WIDTH &&
        get_screen_height() == MOS_OUTPUT_HEIGHT &&
        get_screen_bitness() == bpp) {
        uint8_t *buffer = get_buffer();

        if (buffer) {
            videoBuffer = buffer;
            videoBpp = bpp;
            videoKind = kind;
            return true;
        }
    }

    graphics_set_mode(previousMode);
    return false;
}

bool mosInit(const char *appName)
{
    const char *name = appName ? appName : "tpe";
    uint32_t i;

    previousMode = graphics_get_mode();
    videoBuffer = 0;
    videoBpp = 0;

    if (!tryVideoMode(MODE_VGA_8BPP, 8u, VIDEO_KIND_VGA_RGB222) &&
        !tryVideoMode(MODE_HDMI_4BPP, 4u, VIDEO_KIND_HDMI_4BIT) &&
        !tryVideoMode(MODE_RGB_8BPP, 8u, VIDEO_KIND_RGB_PALETTE)) {
        printf("%s: no supported graphics mode. Expected VGA mode 7, "
               "HDMI mode 2 (320x240x4) or RGB mode 1 (320x240x8); "
               "load the matching /MOS/*.drv from the M-OS release.\n", name);
        return false;
    }

    graphics_set_con_pos(-1, -1);

    if (videoKind == VIDEO_KIND_HDMI_4BIT)
        build4BitPalette();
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
    nextFrameUs = time_us_32();
    videoActive = true;

    return true;
}

void mosShutdown(void)
{
    if (!videoActive)
        return;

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

    if (marked_to_exit || exitRequested)
        return false;

    nespad_stat(&pad1, &pad2);
    (void)pad2;

    if (pad1 & DPAD_LEFT)   padMask |= MOS_BUTTON_MASK(MOS_BUTTON_LEFT);
    if (pad1 & DPAD_RIGHT)  padMask |= MOS_BUTTON_MASK(MOS_BUTTON_RIGHT);
    if (pad1 & DPAD_UP)     padMask |= MOS_BUTTON_MASK(MOS_BUTTON_UP);
    if (pad1 & DPAD_DOWN)   padMask |= MOS_BUTTON_MASK(MOS_BUTTON_DOWN);
    if (pad1 & DPAD_A)      padMask |= MOS_BUTTON_MASK(MOS_BUTTON_A);
    if (pad1 & DPAD_B)      padMask |= MOS_BUTTON_MASK(MOS_BUTTON_B);
    if (pad1 & DPAD_SELECT) padMask |= MOS_BUTTON_MASK(MOS_BUTTON_C);
    if (pad1 & DPAD_START)  exitRequested = true;

    /* Keyboard fallback: WASD/arrows + Z/X/C, R resets, Esc/Q quits.
       M-OS reports key presses as events, so latch each key for a short time. */
    now = time_us_32();

    while ((key = getch_now()) != 0) {
        if (key == KEY_ESC || key == 'q' || key == 'Q')
            exitRequested = true;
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
