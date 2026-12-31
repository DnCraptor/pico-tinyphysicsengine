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
#define MOS_OUTPUT_MODE   7     /* vga.drv: 320x240, 8-bit RGB222 */
#define MOS_FPS           30u
#define MOS_FRAME_US      (1000000u / MOS_FPS)
#define MOS_KEY_HOLD_US   180000u

#define KEY_UP   17
#define KEY_DOWN 18
#define KEY_ESC  27

_Static_assert(MOS_SCREEN_WIDTH * 5 == MOS_OUTPUT_WIDTH,
    "the presenter expects a 64x64 internal screen");
_Static_assert(MOS_SCREEN_HEIGHT == MOS_SCREEN_WIDTH,
    "the presenter expects a square internal screen");

static uint8_t screen[MOS_SCREEN_WIDTH * MOS_SCREEN_HEIGHT];
static uint8_t palette[256];
static uint32_t expandedRow[MOS_OUTPUT_WIDTH / 4];
static uint8_t yLut[MOS_OUTPUT_HEIGHT];

static uint8_t *videoBuffer;
static int previousMode;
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

bool mosInit(const char *appName)
{
    const char *name = appName ? appName : "tpe";
    uint32_t i;

    previousMode = graphics_get_mode();

    if (!graphics_set_mode(MOS_OUTPUT_MODE)) {
        printf("%s: cannot set VGA mode %u (320x240x8). "
               "Use VGA output with /MOS/vga.drv from the M-OS release.\n",
               name, (unsigned)MOS_OUTPUT_MODE);
        return false;
    }

    if (get_screen_width() != MOS_OUTPUT_WIDTH ||
        get_screen_height() != MOS_OUTPUT_HEIGHT ||
        get_screen_bitness() != 8u) {
        const unsigned w = (unsigned)get_screen_width();
        const unsigned h = (unsigned)get_screen_height();
        const unsigned b = (unsigned)get_screen_bitness();
        graphics_set_mode(previousMode);
        printf("%s: expected 320x240x8, got %ux%ux%u\n", name, w, h, b);
        return false;
    }

    videoBuffer = get_buffer();
    if (!videoBuffer) {
        graphics_set_mode(previousMode);
        printf("%s: graphics buffer is not available\n", name);
        return false;
    }

    graphics_set_con_pos(-1, -1);

    for (i = 0; i < 256u; ++i)
        palette[i] = rgb332ToMos((uint8_t)i);

    for (i = 0; i < MOS_OUTPUT_HEIGHT; ++i)
        yLut[i] = (uint8_t)((i * MOS_SCREEN_HEIGHT) / MOS_OUTPUT_HEIGHT);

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

            for (x = 0; x < MOS_SCREEN_WIDTH; ++x) {
                const uint8_t color = palette[source[x]];
                uint8_t *dst = row + x * 5u;

                dst[0] = color;
                dst[1] = color;
                dst[2] = color;
                dst[3] = color;
                dst[4] = color;
            }

            lastSourceY = (int)sourceY;
        }

        {
            uint32_t *dst32 = (uint32_t *)(videoBuffer + y * MOS_OUTPUT_WIDTH);

            for (i = 0; i < MOS_OUTPUT_WIDTH / 4u; ++i)
                dst32[i] = expandedRow[i];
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
