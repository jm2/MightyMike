//
// TouchControlsTests.c
// Unit tests for TouchControls.c: direct-touch device filtering, activation &
// hiding rules, Menu vs Gameplay layouts, twin-stick movement/aim octants,
// floating vs fixed move stick, same-frame taps, ghost-finger pruning,
// and layout sanity across aspect ratios and safe areas.
//

#include "touch_controls.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(cond)                                                            \
	do {                                                                       \
		if (!(cond)) {                                                         \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
			exit(1);                                                           \
		}                                                                      \
	} while (0)

#define NEAR(a, b) (fabsf((a) - (b)) < 0.001f)

static const SDL_TouchID kScreen = 1234;
static const char* const kScreenName = "Goodix Capacitive TouchScreen";

static TouchConfig DefaultConfig(void)
{
	TouchConfig cfg =
	{
		.overlayMode = kTouchOverlayMode_Auto,
		.moveStick = kTouchMoveStick_Fixed,
		.opacity = kTouchOpacity_Medium,
		.scale = kTouchScale_Medium,
	};
	return cfg;
}

static const TouchButtonSpec* FindButton(const TouchLayout* layout, TouchControlId ctrl)
{
	for (int i = 0; i < layout->numButtons; i++)
	{
		if (layout->buttons[i].control == ctrl)
			return &layout->buttons[i];
	}
	return NULL;
}

// Logical (centered) -> normalized window coordinates
static float NX(const TouchLayout* layout, float lx) { return lx / layout->logicalWidth + 0.5f; }
static float NY(const TouchLayout* layout, float ly) { return ly / layout->logicalHeight + 0.5f; }

static bool Down(TouchControllerState* st, const TouchConfig* cfg, const TouchLayout* layout,
				 SDL_FingerID finger, float lx, float ly)
{
	return TouchControls_HandleFingerDown(st, cfg, layout, kScreen, SDL_TOUCH_DEVICE_DIRECT, kScreenName,
										  finger, NX(layout, lx), NY(layout, ly));
}

static void Move(TouchControllerState* st, const TouchLayout* layout, SDL_FingerID finger, float lx, float ly)
{
	TouchControls_HandleFingerMotion(st, layout, kScreen, SDL_TOUCH_DEVICE_DIRECT, kScreenName,
									 finger, NX(layout, lx), NY(layout, ly));
}

static void Up(TouchControllerState* st, SDL_FingerID finger)
{
	TouchControls_HandleFingerUp(st, kScreen, finger);
}

static void MakeLayout(TouchContext ctx, const TouchConfig* cfg, float aspect, const TouchSafeInsets* insets, TouchLayout* out)
{
	int h = 1000;
	int w = (int) (h * aspect);
	TouchControls_ComputeLayout(TouchControls_GetLogicalWidth(w, h), TouchControls_GetLogicalHeight(w, h), insets, ctx, cfg, out);
}

// Reveal the overlay with a tap on empty space and lift the finger
static void Reveal(TouchControllerState* st, const TouchConfig* cfg, const TouchLayout* layout)
{
	CHECK(Down(st, cfg, layout, 99, 0.0f, -layout->logicalHeight * 0.25f));
	Up(st, 99);
	TouchControls_Evaluate(st, cfg, layout);
	CHECK(st->visible);
	TouchControls_ConsumeFreshTap(st);
}

/****************************/

static void TestDeviceFiltering(void)
{
	// Authentic direct touchscreens
	CHECK(TouchControls_IsDirectTouchDeviceAllowed(1, SDL_TOUCH_DEVICE_DIRECT, ""));
	CHECK(TouchControls_IsDirectTouchDeviceAllowed(2, SDL_TOUCH_DEVICE_DIRECT, NULL));
	CHECK(TouchControls_IsDirectTouchDeviceAllowed(3, SDL_TOUCH_DEVICE_DIRECT, "ELAN Touchscreen"));
	CHECK(TouchControls_IsDirectTouchDeviceAllowed(4, SDL_TOUCH_DEVICE_DIRECT, "Virtual core touch (seat0)"));
	CHECK(TouchControls_IsDirectTouchDeviceAllowed(5, SDL_TOUCH_DEVICE_DIRECT, "Wacom HID 5266 Finger"));
	CHECK(TouchControls_IsDirectTouchDeviceAllowed(6, SDL_TOUCH_DEVICE_DIRECT, "Wacom Pen and multitouch sensor Finger"));
	CHECK(TouchControls_IsDirectTouchDeviceAllowed(7, SDL_TOUCH_DEVICE_DIRECT, "eGalax Inc. USB TouchController"));

	// Synthetic mouse/pen touches and invalid IDs
	CHECK(!TouchControls_IsDirectTouchDeviceAllowed(0, SDL_TOUCH_DEVICE_DIRECT, ""));
	CHECK(!TouchControls_IsDirectTouchDeviceAllowed(SDL_MOUSE_TOUCHID, SDL_TOUCH_DEVICE_DIRECT, "mouse_input"));
	CHECK(!TouchControls_IsDirectTouchDeviceAllowed(SDL_PEN_TOUCHID, SDL_TOUCH_DEVICE_DIRECT, "pen_input"));

	// Indirect surfaces (trackpads, Siri Remote, controller touchpads)
	CHECK(!TouchControls_IsDirectTouchDeviceAllowed(10, SDL_TOUCH_DEVICE_INDIRECT_ABSOLUTE, ""));
	CHECK(!TouchControls_IsDirectTouchDeviceAllowed(11, SDL_TOUCH_DEVICE_INDIRECT_RELATIVE, ""));
	CHECK(!TouchControls_IsDirectTouchDeviceAllowed(12, SDL_TOUCH_DEVICE_INVALID, ""));

	// Misreported controllers, trackpads and pens
	CHECK(!TouchControls_IsDirectTouchDeviceAllowed(20, SDL_TOUCH_DEVICE_DIRECT, "Valve Steam Controller"));
	CHECK(!TouchControls_IsDirectTouchDeviceAllowed(21, SDL_TOUCH_DEVICE_DIRECT, "Sony Interactive Entertainment DualSense Touchpad"));
	CHECK(!TouchControls_IsDirectTouchDeviceAllowed(22, SDL_TOUCH_DEVICE_DIRECT, "ELAN1200 Chromebook Touchpad"));
	CHECK(!TouchControls_IsDirectTouchDeviceAllowed(23, SDL_TOUCH_DEVICE_DIRECT, "Apple Internal Keyboard / Trackpad"));
	CHECK(!TouchControls_IsDirectTouchDeviceAllowed(24, SDL_TOUCH_DEVICE_DIRECT, "Wacom Intuos Pen"));
	CHECK(!TouchControls_IsDirectTouchDeviceAllowed(25, SDL_TOUCH_DEVICE_DIRECT, "pen"));
	CHECK(!TouchControls_IsDirectTouchDeviceAllowed(26, SDL_TOUCH_DEVICE_DIRECT, "Wacom HID 5266 Pen"));
	CHECK(!TouchControls_IsDirectTouchDeviceAllowed(27, SDL_TOUCH_DEVICE_DIRECT, "Nintendo Switch Pro Controller"));
	CHECK(!TouchControls_IsDirectTouchDeviceAllowed(28, SDL_TOUCH_DEVICE_DIRECT, "Xbox Wireless Controller"));
}

static void TestAppearanceHelpers(void)
{
	CHECK(TouchControls_GetOpacityAlpha(kTouchOpacity_Low, false) < TouchControls_GetOpacityAlpha(kTouchOpacity_Medium, false));
	CHECK(TouchControls_GetOpacityAlpha(kTouchOpacity_Medium, false) < TouchControls_GetOpacityAlpha(kTouchOpacity_High, false));
	for (int i = 0; i < NUM_TOUCH_OPACITY_LEVELS; i++)
	{
		CHECK(TouchControls_GetOpacityAlpha(i, true) > TouchControls_GetOpacityAlpha(i, false));
		CHECK(TouchControls_GetOpacityAlpha(i, true) <= 1.0f);
	}

	CHECK(TouchControls_GetScaleMultiplier(kTouchScale_Small) < TouchControls_GetScaleMultiplier(kTouchScale_Medium));
	CHECK(TouchControls_GetScaleMultiplier(kTouchScale_Medium) < TouchControls_GetScaleMultiplier(kTouchScale_Large));

	// Phones get bigger controls by default; tablets & desktops don't
	CHECK(TouchControls_ResolveDefaultScale(true, false) == kTouchScale_Large);
	CHECK(TouchControls_ResolveDefaultScale(true, true) == kTouchScale_Medium);
	CHECK(TouchControls_ResolveDefaultScale(false, true) == kTouchScale_Medium);
	CHECK(TouchControls_GetDefaultScale() < NUM_TOUCH_SCALE_LEVELS);

	CHECK(NEAR(TouchControls_GetLogicalWidth(1920, 1080), 480.0f * 16.0f / 9.0f));
	CHECK(NEAR(TouchControls_GetLogicalWidth(1024, 768), 640.0f));
	CHECK(TouchControls_GetLogicalWidth(0, 0) > 0.0f);
	CHECK(NEAR(TouchControls_GetLogicalHeight(1920, 1080), TOUCH_OVERLAY_HEIGHT));
	CHECK(TouchControls_GetLogicalHeight(0, 0) > 0.0f);
	// Tall, narrow desktop windows: the width stops shrinking, so the height grows and
	// the logical space keeps the window's aspect ratio (drawing matches hit-testing).
	CHECK(NEAR(TouchControls_GetLogicalWidth(320, 640), TOUCH_OVERLAY_MIN_WIDTH));
	CHECK(NEAR(TouchControls_GetLogicalHeight(320, 640), 720.0f));
	CHECK(NEAR(TouchControls_GetLogicalWidth(320, 640) / TouchControls_GetLogicalHeight(320, 640), 0.5f));
}

static void TestOctants(void)
{
	CHECK(TouchControls_VectorToOctant(0, 0, 0.1f) == TOUCH_AIM_NONE);
	CHECK(TouchControls_VectorToOctant(0.05f, 0, 0.1f) == TOUCH_AIM_NONE);
	CHECK(TouchControls_VectorToOctant(0, -1, 0) == 0);		// up
	CHECK(TouchControls_VectorToOctant(1, -1, 0) == 1);		// up-right
	CHECK(TouchControls_VectorToOctant(1, 0, 0) == 2);		// right
	CHECK(TouchControls_VectorToOctant(1, 1, 0) == 3);		// down-right
	CHECK(TouchControls_VectorToOctant(0, 1, 0) == 4);		// down
	CHECK(TouchControls_VectorToOctant(-1, 1, 0) == 5);		// down-left
	CHECK(TouchControls_VectorToOctant(-1, 0, 0) == 6);		// left
	CHECK(TouchControls_VectorToOctant(-1, -1, 0) == 7);	// up-left
	CHECK(TouchControls_VectorToOctant(-0.2f, -1, 0) == 0);	// within 22.5 degrees of up
	CHECK(TouchControls_VectorToOctant(0.2f, -1, 0) == 0);
}

static void TestActivationAndHiding(void)
{
	TouchConfig cfg = DefaultConfig();
	TouchLayout menu;
	MakeLayout(kTouchContext_Menu, &cfg, 16.0f / 9.0f, NULL, &menu);

	TouchControllerState st;
	TouchControls_Reset(&st);
	CHECK(!st.visible);

	// Motion alone never reveals the overlay
	Move(&st, &menu, 1, 0, 0);
	CHECK(!st.visible);

	// Non-direct devices never reveal it
	CHECK(!TouchControls_HandleFingerDown(&st, &cfg, &menu, 55, SDL_TOUCH_DEVICE_INDIRECT_RELATIVE, "", 1, 0.5f, 0.5f));
	CHECK(!st.visible);

	// The first tap on a hidden button reveals the overlay without pressing it
	const TouchButtonSpec* ok = FindButton(&menu, kTouchControl_MenuConfirm);
	CHECK(ok);
	CHECK(Down(&st, &cfg, &menu, 1, ok->cx, ok->cy));
	CHECK(st.visible);
	TouchControls_Evaluate(&st, &cfg, &menu);
	CHECK(!st.output.uiConfirm);
	CHECK(!TouchControls_ConsumeFreshTap(&st));		// taps on controls aren't "fresh taps"
	Up(&st, 1);

	// Once visible, a tap on OK confirms
	CHECK(Down(&st, &cfg, &menu, 2, ok->cx, ok->cy));
	TouchControls_Evaluate(&st, &cfg, &menu);
	CHECK(st.output.uiConfirm);
	Up(&st, 2);
	TouchControls_Evaluate(&st, &cfg, &menu);
	CHECK(!st.output.uiConfirm);

	// A tap on empty space is a fresh tap (dismisses splash screens), consumed once
	CHECK(Down(&st, &cfg, &menu, 3, 0, -100));
	CHECK(TouchControls_ConsumeFreshTap(&st));
	CHECK(!TouchControls_ConsumeFreshTap(&st));
	Up(&st, 3);

	// Other devices hide the overlay
	TouchControls_HandleOtherDeviceInput(&st);
	CHECK(!st.visible);

	// Small mouse jitter doesn't hide it, real motion does
	Reveal(&st, &cfg, &menu);
	TouchControls_HandleMouseMotion(&st, 2, 1);
	CHECK(st.visible);
	TouchControls_HandleMouseMotion(&st, 6, 4);
	CHECK(!st.visible);
}

static void TestMenuLayout(void)
{
	TouchConfig cfg = DefaultConfig();
	TouchLayout menu;
	MakeLayout(kTouchContext_Menu, &cfg, 16.0f / 9.0f, NULL, &menu);

	CHECK(menu.context == kTouchContext_Menu);
	CHECK(!menu.sticks[kTouchStick_Move].enabled);
	CHECK(!menu.sticks[kTouchStick_Aim].enabled);
	CHECK(FindButton(&menu, kTouchControl_DirUp));
	CHECK(FindButton(&menu, kTouchControl_DirDown));
	CHECK(FindButton(&menu, kTouchControl_DirLeft));
	CHECK(FindButton(&menu, kTouchControl_DirRight));
	CHECK(FindButton(&menu, kTouchControl_MenuConfirm));
	CHECK(FindButton(&menu, kTouchControl_MenuBack));
	CHECK(!FindButton(&menu, kTouchControl_Radar));
	CHECK(!FindButton(&menu, kTouchControl_NextWeapon));

	// D-pad on the left, OK/Back on the right
	CHECK(FindButton(&menu, kTouchControl_DirUp)->cx < 0);
	CHECK(FindButton(&menu, kTouchControl_MenuConfirm)->cx > 0);
	CHECK(FindButton(&menu, kTouchControl_MenuBack)->cx < FindButton(&menu, kTouchControl_MenuConfirm)->cx);

	TouchControllerState st;
	TouchControls_Reset(&st);
	Reveal(&st, &cfg, &menu);

	const TouchControlId dirs[] = { kTouchControl_DirUp, kTouchControl_DirDown, kTouchControl_DirLeft, kTouchControl_DirRight };
	for (int i = 0; i < 4; i++)
	{
		const TouchButtonSpec* b = FindButton(&menu, dirs[i]);
		CHECK(Down(&st, &cfg, &menu, 10, b->cx, b->cy));
		TouchControls_Evaluate(&st, &cfg, &menu);
		CHECK(st.output.uiUp == (i == 0));
		CHECK(st.output.uiDown == (i == 1));
		CHECK(st.output.uiLeft == (i == 2));
		CHECK(st.output.uiRight == (i == 3));
		Up(&st, 10);
	}

	// Back
	const TouchButtonSpec* back = FindButton(&menu, kTouchControl_MenuBack);
	CHECK(Down(&st, &cfg, &menu, 11, back->cx, back->cy));
	TouchControls_Evaluate(&st, &cfg, &menu);
	CHECK(st.output.uiBack);
	CHECK(!st.output.uiConfirm);
	Up(&st, 11);

	// Gameplay outputs are never produced in menus
	CHECK(!st.output.fire);
	CHECK(st.output.aim == TOUCH_AIM_NONE);
}

static void TestGameplayLayoutAcrossAspectRatios(void)
{
	// 1:2 is a tall, narrow desktop window (mobile builds are locked to landscape)
	const float aspects[] = { 0.5f, 4.0f / 3.0f, 16.0f / 10.0f, 16.0f / 9.0f, 19.5f / 9.0f, 21.0f / 9.0f };
	const TouchSafeInsets notch = { .left = 0.05f, .right = 0.05f, .top = 0.0f, .bottom = 0.04f };

	for (int scale = 0; scale < NUM_TOUCH_SCALE_LEVELS; scale++)
	for (int a = 0; a < (int)(sizeof(aspects) / sizeof(aspects[0])); a++)
	for (int withInsets = 0; withInsets < 2; withInsets++)
	{
		TouchConfig cfg = DefaultConfig();
		cfg.scale = (uint8_t) scale;

		TouchLayout L;
		MakeLayout(kTouchContext_Gameplay, &cfg, aspects[a], withInsets ? &notch : NULL, &L);

		const TouchStickSpec* move = &L.sticks[kTouchStick_Move];
		const TouchStickSpec* aim = &L.sticks[kTouchStick_Aim];
		CHECK(move->enabled && aim->enabled);
		CHECK(move->restX < 0 && aim->restX > 0);
		CHECK(move->inputTravel >= move->maxTravel);

		// Everything stays inside the safe area
		const float halfRing = move->ringDiameter * 0.5f;
		CHECK(move->restX - halfRing >= L.safeLeft - 0.5f);
		CHECK(aim->restX + halfRing <= L.safeRight + 0.5f);
		CHECK(move->restY + halfRing <= L.safeBottom + 0.5f);

		// The two sticks' claim areas never overlap
		CHECK(aim->restX - move->restX > move->claimRadius + aim->claimRadius);

		for (int i = 0; i < L.numButtons; i++)
		{
			const TouchButtonSpec* b = &L.buttons[i];
			CHECK(b->cx - b->diameter * 0.5f >= L.safeLeft - 0.5f);
			CHECK(b->cx + b->diameter * 0.5f <= L.safeRight + 0.5f);
			CHECK(b->cy - b->diameter * 0.5f >= L.safeTop - 0.5f);
			CHECK(b->cy + b->diameter * 0.5f <= L.safeBottom + 0.5f);
			CHECK(b->hitRadius >= b->diameter * 0.5f);

			// Buttons don't overlap each other's hitboxes
			for (int j = i + 1; j < L.numButtons; j++)
			{
				const TouchButtonSpec* c = &L.buttons[j];
				float d = hypotf(b->cx - c->cx, b->cy - c->cy);
				CHECK(d >= b->hitRadius + c->hitRadius - 1.0f);
			}

			// Buttons don't sit on top of the sticks' visuals
			float dAim = hypotf(b->cx - aim->restX, b->cy - aim->restY);
			float dMove = hypotf(b->cx - move->restX, b->cy - move->restY);
			CHECK(dAim >= aim->ringDiameter * 0.5f + b->diameter * 0.5f - 1.0f);
			CHECK(dMove >= move->ringDiameter * 0.5f + b->diameter * 0.5f - 1.0f);
		}

		CHECK(FindButton(&L, kTouchControl_PrevWeapon));
		CHECK(FindButton(&L, kTouchControl_NextWeapon));
		CHECK(FindButton(&L, kTouchControl_Radar));
		CHECK(FindButton(&L, kTouchControl_Pause));
		CHECK(!FindButton(&L, kTouchControl_MenuConfirm));
	}
}

static void TestTwinStick(void)
{
	TouchConfig cfg = DefaultConfig();
	TouchLayout L;
	MakeLayout(kTouchContext_Gameplay, &cfg, 16.0f / 9.0f, NULL, &L);
	const TouchStickSpec* move = &L.sticks[kTouchStick_Move];
	const TouchStickSpec* aim = &L.sticks[kTouchStick_Aim];

	TouchControllerState st;
	TouchControls_Reset(&st);
	st.lastContext = kTouchContext_Gameplay;

	// The very first touch, if it lands on a stick, moves immediately
	CHECK(Down(&st, &cfg, &L, 1, move->restX, move->restY));
	TouchControls_Evaluate(&st, &cfg, &L);
	CHECK(st.visible);
	CHECK(st.sticks[kTouchStick_Move].active);
	CHECK(st.output.moveMagnitude == 0.0f);		// inside the dead zone
	CHECK(!st.output.up && !st.output.down && !st.output.left && !st.output.right);

	// Push right: full deflection, digital right only
	Move(&st, &L, 1, move->restX + move->inputTravel * 2.0f, move->restY);
	TouchControls_Evaluate(&st, &cfg, &L);
	CHECK(st.output.right && !st.output.left && !st.output.up && !st.output.down);
	CHECK(NEAR(st.output.moveMagnitude, 1.0f));

	// Half push up-left: diagonal, partial magnitude
	float h = move->inputTravel * 0.5f / sqrtf(2.0f);
	Move(&st, &L, 1, move->restX - h, move->restY - h);
	TouchControls_Evaluate(&st, &cfg, &L);
	CHECK(st.output.up && st.output.left && !st.output.down && !st.output.right);
	CHECK(st.output.moveMagnitude > 0.2f && st.output.moveMagnitude < 0.6f);

	// A thumb resting on the aim stick fires in the facing direction
	CHECK(Down(&st, &cfg, &L, 2, aim->restX, aim->restY));
	TouchControls_Evaluate(&st, &cfg, &L);
	CHECK(st.output.fire);
	CHECK(st.output.aim == TOUCH_AIM_NONE);
	CHECK(st.output.up && st.output.left);		// the move stick is unaffected

	// Deflecting the aim stick picks one of 8 directions
	const float dirs[8][2] = { {0,-1}, {1,-1}, {1,0}, {1,1}, {0,1}, {-1,1}, {-1,0}, {-1,-1} };
	for (int o = 0; o < 8; o++)
	{
		Move(&st, &L, 2, aim->restX + dirs[o][0] * aim->inputTravel, aim->restY + dirs[o][1] * aim->inputTravel);
		TouchControls_Evaluate(&st, &cfg, &L);
		CHECK(st.output.fire);
		CHECK(st.output.aim == o);
	}

	// Sticks are owned by their finger until it lifts, even when dragged far away
	Move(&st, &L, 2, 0, aim->restY);
	TouchControls_Evaluate(&st, &cfg, &L);
	CHECK(st.output.fire);
	CHECK(st.output.aim == 6);		// far left of the aim stick

	Up(&st, 2);
	TouchControls_Evaluate(&st, &cfg, &L);
	CHECK(!st.output.fire);
	CHECK(st.output.aim == TOUCH_AIM_NONE);

	Up(&st, 1);
	TouchControls_Evaluate(&st, &cfg, &L);
	CHECK(st.output.moveMagnitude == 0.0f);
	CHECK(!st.output.up && !st.output.left);

	// Buttons
	const TouchControlId buttons[] = { kTouchControl_PrevWeapon, kTouchControl_NextWeapon, kTouchControl_Radar, kTouchControl_Pause };
	for (int i = 0; i < 4; i++)
	{
		const TouchButtonSpec* b = FindButton(&L, buttons[i]);
		CHECK(Down(&st, &cfg, &L, 3, b->cx, b->cy));
		TouchControls_Evaluate(&st, &cfg, &L);
		CHECK(st.output.prevWeapon == (i == 0));
		CHECK(st.output.nextWeapon == (i == 1));
		CHECK(st.output.radar == (i == 2));
		CHECK(st.output.pause == (i == 3));
		CHECK(!st.output.fire);
		Up(&st, 3);
	}

	// A fixed stick can be grabbed by sliding a thumb onto it
	CHECK(Down(&st, &cfg, &L, 4, aim->restX - aim->claimRadius - 30.0f, aim->restY));
	TouchControls_Evaluate(&st, &cfg, &L);
	CHECK(!st.output.fire);
	Move(&st, &L, 4, aim->restX, aim->restY);
	TouchControls_Evaluate(&st, &cfg, &L);
	CHECK(st.output.fire);
	Up(&st, 4);
}

static void TestFloatingMoveStick(void)
{
	TouchConfig cfg = DefaultConfig();
	cfg.moveStick = kTouchMoveStick_Floating;
	TouchLayout L;
	MakeLayout(kTouchContext_Gameplay, &cfg, 16.0f / 9.0f, NULL, &L);
	const TouchStickSpec* move = &L.sticks[kTouchStick_Move];
	CHECK(move->floating);

	TouchControllerState st;
	TouchControls_Reset(&st);
	st.lastContext = kTouchContext_Gameplay;

	// Anywhere in the left part of the screen spawns the stick under the thumb
	float x = (move->zoneMinX + move->zoneMaxX) * 0.5f;
	float y = (move->zoneMinY + move->zoneMaxY) * 0.5f;
	CHECK(Down(&st, &cfg, &L, 1, x, y));
	TouchControls_Evaluate(&st, &cfg, &L);
	CHECK(st.sticks[kTouchStick_Move].active);
	CHECK(NEAR(st.sticks[kTouchStick_Move].anchorX, x));
	CHECK(NEAR(st.sticks[kTouchStick_Move].anchorY, y));
	CHECK(st.output.moveMagnitude == 0.0f);

	Move(&st, &L, 1, x, y + move->inputTravel);
	TouchControls_Evaluate(&st, &cfg, &L);
	CHECK(st.output.down && !st.output.up && !st.output.left && !st.output.right);
	Up(&st, 1);

	// The right half is not part of the floating zone
	CHECK(Down(&st, &cfg, &L, 2, L.logicalWidth * 0.2f, y));
	TouchControls_Evaluate(&st, &cfg, &L);
	CHECK(!st.sticks[kTouchStick_Move].active);
	Up(&st, 2);
}

static void TestContextSwitchAndOffMode(void)
{
	TouchConfig cfg = DefaultConfig();
	TouchLayout game, menu;
	MakeLayout(kTouchContext_Gameplay, &cfg, 16.0f / 9.0f, NULL, &game);
	MakeLayout(kTouchContext_Menu, &cfg, 16.0f / 9.0f, NULL, &menu);

	TouchControllerState st;
	TouchControls_Reset(&st);
	st.lastContext = kTouchContext_Gameplay;

	// Hold the pause button, then the game opens the pause dialog
	const TouchButtonSpec* pause = FindButton(&game, kTouchControl_Pause);
	CHECK(Down(&st, &cfg, &game, 1, game.sticks[kTouchStick_Aim].restX, game.sticks[kTouchStick_Aim].restY));
	CHECK(Down(&st, &cfg, &game, 2, pause->cx, pause->cy));
	TouchControls_Evaluate(&st, &cfg, &game);
	CHECK(st.output.pause);
	CHECK(st.output.fire);

	// Switching context drops held fingers so nothing leaks into the dialog
	TouchControls_Evaluate(&st, &cfg, &menu);
	CHECK(st.visible);
	CHECK(!st.output.uiConfirm && !st.output.uiBack && !st.output.fire);
	for (int i = 0; i < TOUCH_MAX_FINGERS; i++)
		CHECK(!st.fingers[i].active);

	// Off mode: gameplay touches are ignored entirely...
	TouchConfig off = cfg;
	off.overlayMode = kTouchOverlayMode_Off;
	TouchControls_Reset(&st);
	st.lastContext = kTouchContext_Gameplay;
	CHECK(!Down(&st, &off, &game, 1, game.sticks[kTouchStick_Move].restX, game.sticks[kTouchStick_Move].restY));
	TouchControls_Evaluate(&st, &off, &game);
	CHECK(!st.visible);
	CHECK(st.output.moveMagnitude == 0.0f);

	// ...but menus stay usable on touch-only devices
	const TouchButtonSpec* ok = FindButton(&menu, kTouchControl_MenuConfirm);
	TouchControls_Evaluate(&st, &off, &menu);
	CHECK(Down(&st, &off, &menu, 2, 0, -100));
	CHECK(st.visible);
	Up(&st, 2);
	CHECK(Down(&st, &off, &menu, 3, ok->cx, ok->cy));
	TouchControls_Evaluate(&st, &off, &menu);
	CHECK(st.output.uiConfirm);
	Up(&st, 3);

	// Back to gameplay in Off mode: hidden again
	TouchControls_Evaluate(&st, &off, &game);
	CHECK(!st.visible);

	// The layout switches to gameplay before the frame's events are read. A finger held
	// over from the menu is dropped, but a press made in the new context must survive.
	TouchControls_Reset(&st);
	st.lastContext = kTouchContext_Menu;
	CHECK(Down(&st, &cfg, &menu, 1, 0, -100));
	TouchControls_Evaluate(&st, &cfg, &menu);
	CHECK(st.visible);
	CHECK(Down(&st, &cfg, &game, 2, game.sticks[kTouchStick_Move].restX + 30.0f, game.sticks[kTouchStick_Move].restY));
	TouchControls_Evaluate(&st, &cfg, &game);
	CHECK(st.output.moveMagnitude > 0.0f);
	CHECK(!st.fingers[0].active || st.fingers[0].id == 2);
	int held = 0;
	for (int i = 0; i < TOUCH_MAX_FINGERS; i++)
		held += st.fingers[i].active;
	CHECK(held == 1);

	// The other direction: Pause is held while the pause menu opens, and the player taps
	// Confirm in the menu's first frame. The held Pause finger goes; the tap must not.
	TouchControls_Reset(&st);
	st.lastContext = kTouchContext_Gameplay;
	CHECK(Down(&st, &cfg, &game, 1, game.sticks[kTouchStick_Aim].restX, game.sticks[kTouchStick_Aim].restY));
	CHECK(Down(&st, &cfg, &game, 2, pause->cx, pause->cy));
	TouchControls_Evaluate(&st, &cfg, &game);
	CHECK(st.output.pause);
	CHECK(Down(&st, &cfg, &menu, 3, ok->cx, ok->cy));
	TouchControls_Evaluate(&st, &cfg, &menu);
	CHECK(st.output.uiConfirm);
	CHECK(!st.output.pause && !st.output.fire);
	held = 0;
	for (int i = 0; i < TOUCH_MAX_FINGERS; i++)
		if (st.fingers[i].active)
			held += st.fingers[i].id == 3 ? 1 : 100;
	CHECK(held == 1);
}

static void TestSameFrameTapAndPruning(void)
{
	TouchConfig cfg = DefaultConfig();
	TouchLayout L;
	MakeLayout(kTouchContext_Gameplay, &cfg, 16.0f / 9.0f, NULL, &L);

	TouchControllerState st;
	TouchControls_Reset(&st);
	st.lastContext = kTouchContext_Gameplay;
	Reveal(&st, &cfg, &L);

	// FINGER_DOWN and FINGER_UP between two evaluations still register once
	const TouchButtonSpec* next = FindButton(&L, kTouchControl_NextWeapon);
	CHECK(Down(&st, &cfg, &L, 1, next->cx, next->cy));
	Up(&st, 1);
	TouchControls_Evaluate(&st, &cfg, &L);
	CHECK(st.output.nextWeapon);
	TouchControls_Evaluate(&st, &cfg, &L);
	CHECK(!st.output.nextWeapon);

	// A finger the OS forgot about (missed FINGER_UP) is released after a grace period
	const TouchStickSpec* aim = &L.sticks[kTouchStick_Aim];
	CHECK(Down(&st, &cfg, &L, 2, aim->restX, aim->restY));
	TouchControls_Evaluate(&st, &cfg, &L);
	CHECK(st.output.fire);

	TouchLiveFinger live = { .touchId = kScreen, .fingerId = 2 };
	for (int i = 0; i < 20; i++)
		TouchControls_PruneMissingFingers(&st, &live, 1, 3);
	TouchControls_Evaluate(&st, &cfg, &L);
	CHECK(st.output.fire);		// still alive

	for (int i = 0; i < 3; i++)
		TouchControls_PruneMissingFingers(&st, NULL, 0, 3);
	TouchControls_Evaluate(&st, &cfg, &L);
	CHECK(st.output.fire);		// within grace period

	TouchControls_PruneMissingFingers(&st, NULL, 0, 3);
	TouchControls_Evaluate(&st, &cfg, &L);
	CHECK(!st.output.fire);		// ghost released
	CHECK(!st.sticks[kTouchStick_Aim].active);

	// Clearing fingers releases everything but keeps the overlay visible
	CHECK(Down(&st, &cfg, &L, 3, aim->restX, aim->restY));
	TouchControls_ClearFingers(&st);
	TouchControls_Evaluate(&st, &cfg, &L);
	CHECK(st.visible);
	CHECK(!st.output.fire);
}

int main(void)
{
	TestDeviceFiltering();
	TestAppearanceHelpers();
	TestOctants();
	TestActivationAndHiding();
	TestMenuLayout();
	TestGameplayLayoutAcrossAspectRatios();
	TestTwinStick();
	TestFloatingMoveStick();
	TestContextSwitchAndOffMode();
	TestSameFrameTapAndPruning();
	printf("PASS: TouchControlsTests\n");
	return 0;
}
