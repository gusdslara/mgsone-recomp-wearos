#ifndef MGS_WEAR_INPUT_H
#define MGS_WEAR_INPUT_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// PS1 Controller Pad State
typedef struct {
    uint16_t buttons;      // Active-low PS1 button bitmask
    uint8_t  left_stick_x; // 0..255, 128 = centered
    uint8_t  left_stick_y; // 0..255, 128 = centered
    uint8_t  right_stick_x;
    uint8_t  right_stick_y;
} MGSWearPadState;

void MGSWear_InitInput(void);
void MGSWear_PollInput(MGSWearPadState *pad);
bool MGSWear_IsFirstPersonMode(void);
bool MGSWear_IsInCodec(void);
// False while the game is being prepared (bring your own ROM): the touch
// overlay stays hidden and ignores touches until the translation is loaded.
void MGSWear_SetGameReady(bool ready);
bool MGSWear_IsGameReady(void);
int  MGSWear_GetScreenMode(void);
void MGSWear_CycleScreenMode(void);

// Screen shape reported by Java (Configuration.isScreenRound()).
// Round watches crop the panel corners, so the presenter pulls the PS1 HUD inward.
bool MGSWear_IsScreenRound(void);

// The guest's 2 MB of main RAM, so the overlay can show what the buttons do
// now (a punch becomes a shot once a gun is equipped). Read only.
void MGSWear_SetRam(const uint8_t *ram);

// Game state bits for the overlay's icons (nativeGetGameState).
enum { MGSWEAR_STATE_ARMED = 1, MGSWEAR_STATE_FIRST_PERSON = 2 };

// Screen modes:
//   0 = Auto (default): the whole 4:3 frame, undistorted (inscribed in the circle on
//       round panels, so the four HUD corners stay visible).
//   1 = Full 4:3: the same as Auto now; kept so a saved choice still loads (read as Auto).
//   2 = Fill/zoom (crops the frame edges; HUD corners are lost on round panels).
enum { MGSWEAR_SCREEN_AUTO = 0, MGSWEAR_SCREEN_FULL = 1, MGSWEAR_SCREEN_FILL = 2 };

#ifdef __cplusplus
}
#endif

#endif // MGS_WEAR_INPUT_H
