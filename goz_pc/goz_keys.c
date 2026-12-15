/*
 * OURS. The keyboard as the Lynx pad, for both hosts (goz_pc.c and
 * host_web.c), so their controls cannot drift apart.
 */
#include <SDL.h>

#include "goz_types.h"

/*
 * Suzy JOYSTICK ($FCB0) - game-side form used by poll_input:
 *   UP=$80 DOWN=$40 LEFT=$20 RIGHT=$10 A=$01 B=$02
 *   OPT2=$04  OPT1=$08 (Option -> password)
 * SWITCHES ($FCB1) PAUSE=$01 is never set: the guest's pause wait would
 * block a tick (goz.c poll_input).
 */
#define JOY_UP    0x80
#define JOY_DOWN  0x40
#define JOY_LEFT  0x20
#define JOY_RIGHT 0x10
#define JOY_A     0x01
#define JOY_B     0x02
#define JOY_OPT2  0x04
#define JOY_OPT1  0x08

/*
 * OURS. $FCB0 from the keys held now. Arrows only; Up/Down and
 * Left/Right are swapped against $FCB0's names: guest +Y is screen-down
 * and guest Left is +X. Z/X are A/B, A/S Option 1/2.
 */
u8 goz_keys_pad(void)
{
	const Uint8 *ks = SDL_GetKeyboardState(NULL);
	u8 joy = 0;

	if(ks[SDL_SCANCODE_UP])
		joy |= JOY_DOWN;
	if(ks[SDL_SCANCODE_DOWN])
		joy |= JOY_UP;
	if(ks[SDL_SCANCODE_LEFT])
		joy |= JOY_RIGHT;
	if(ks[SDL_SCANCODE_RIGHT])
		joy |= JOY_LEFT;
	if(ks[SDL_SCANCODE_Z])
		joy |= JOY_A;
	if(ks[SDL_SCANCODE_X])
		joy |= JOY_B;
	if(ks[SDL_SCANCODE_A])
		joy |= JOY_OPT1;
	if(ks[SDL_SCANCODE_S])
		joy |= JOY_OPT2;
	return joy;
}
