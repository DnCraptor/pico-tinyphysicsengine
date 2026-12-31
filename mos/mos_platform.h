#ifndef TPE_MOS_PLATFORM_H
#define TPE_MOS_PLATFORM_H

#include <stdbool.h>
#include <stdint.h>

/* Internal software framebuffer, upscaled to 320x240.
   Can be overridden at build time with -DTPE_MOS_WIDTH / -DTPE_MOS_HEIGHT. */
#ifndef MOS_SCREEN_WIDTH
#define MOS_SCREEN_WIDTH  160
#endif

#ifndef MOS_SCREEN_HEIGHT
#define MOS_SCREEN_HEIGHT 120
#endif

typedef enum {
    MOS_BUTTON_LEFT = 0,
    MOS_BUTTON_RIGHT,
    MOS_BUTTON_UP,
    MOS_BUTTON_DOWN,
    MOS_BUTTON_A,
    MOS_BUTTON_B,
    MOS_BUTTON_C,
    MOS_BUTTON_COUNT
} MosButton;

#define MOS_BUTTON_MASK(b) ((uint8_t)(1u << (unsigned)(b)))

/* Switches M-OS to VGA mode 7 (320x240, 8 bpp), hides the cursor and resets
   input/frame timing. Returns false if the mode is not available. */
bool mosInit(const char *appName);

/* Restores the video mode and cursor that were active before mosInit(). */
void mosShutdown(void);

/* Framebuffer operations. Colors are SAF/RGB332 bytes and are converted to
   the RGB222 format expected by the M-OS 8-bit VGA framebuffer. */
void mosClear(uint8_t color);
void mosDrawPixel(int x, int y, uint8_t color);
void mosPresent(void);

/* Polls the NES/SNES gamepad and keyboards events. Returns false when the
   user asked to exit or M-OS delivered a termination signal. */
bool mosUpdateInput(void);

bool mosButtonPressed(MosButton button);
bool mosButtonJustPressed(MosButton button);

/* Waits for the next 30 Hz simulation frame. */
void mosFrameDelay(void);

#endif
