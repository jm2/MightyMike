//
// TouchControls.c
// Pure layout, direct-touch filtering, and state machine for Mighty Mike's
// context-aware toy-store touch overlay. See touch_controls.h.
//

#include "touch_controls.h"
#include <ctype.h>
#include <math.h>
#include <string.h>

/****************************/
/*    TUNING                */
/****************************/

#define kMoveStickDeadZone		0.18f		// fraction of full deflection
#define kAimStickDeadZone		0.32f
#define kFloatingClaimSlack		30.0f		// overlay units above the floating zone that still claim the stick
#define kPi						3.14159265358979323846f

/****************************/
/*    UTILITIES             */
/****************************/

static float ClampFloat(float v, float lo, float hi)
{
	if (v < lo)
		return lo;
	if (v > hi)
		return hi;
	return v;
}

static bool ContainsCaseInsensitive(const char* haystack, const char* needle)
{
	if (!haystack || !needle || !needle[0])
		return false;

	for (const char* h = haystack; *h; h++)
	{
		const char* p = h;
		const char* q = needle;
		while (*p && *q && tolower((unsigned char)*p) == tolower((unsigned char)*q))
		{
			p++;
			q++;
		}
		if (*q == '\0')
			return true;
	}
	return false;
}

static bool EqualsCaseInsensitive(const char* a, const char* b)
{
	if (!a || !b)
		return false;

	while (*a && *b)
	{
		if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
			return false;
		a++;
		b++;
	}
	return *a == '\0' && *b == '\0';
}

static bool ContainsWordCaseInsensitive(const char* haystack, const char* word)
{
	if (!haystack || !word || !word[0])
		return false;

	size_t wlen = strlen(word);
	for (const char* h = haystack; *h; h++)
	{
		bool startBoundary = (h == haystack) || !isalnum((unsigned char)h[-1]);
		if (!startBoundary)
			continue;

		size_t i = 0;
		while (i < wlen && h[i] && tolower((unsigned char)h[i]) == tolower((unsigned char)word[i]))
			i++;

		if (i == wlen && (!h[i] || !isalnum((unsigned char)h[i])))
			return true;
	}
	return false;
}

static void ReleaseStick(TouchStickState* stick)
{
	stick->active = false;
	stick->touchId = 0;
	stick->fingerId = 0;
	stick->x = 0.0f;
	stick->y = 0.0f;
}

static bool FingerOwnsStick(const TouchStickState* stick, SDL_TouchID touchID, SDL_FingerID fingerID)
{
	return stick->active && stick->touchId == touchID && stick->fingerId == fingerID;
}

static int FindStickOwnedBy(const TouchControllerState* state, SDL_TouchID touchID, SDL_FingerID fingerID)
{
	for (int s = 0; s < NUM_TOUCH_STICKS; s++)
	{
		if (FingerOwnsStick(&state->sticks[s], touchID, fingerID))
			return s;
	}
	return -1;
}

/****************************/
/*    STATE                 */
/****************************/

void TouchControls_Reset(TouchControllerState* state)
{
	if (!state)
		return;
	memset(state, 0, sizeof(*state));
}

void TouchControls_ClearFingers(TouchControllerState* state)
{
	if (!state)
		return;

	for (int s = 0; s < NUM_TOUCH_STICKS; s++)
		ReleaseStick(&state->sticks[s]);

	memset(state->fingers, 0, sizeof(state->fingers));
	memset(state->controlPressed, 0, sizeof(state->controlPressed));
	memset(state->latchedControlPressed, 0, sizeof(state->latchedControlPressed));
	memset(&state->output, 0, sizeof(state->output));
	state->output.aim = TOUCH_AIM_NONE;
}

void TouchControls_Hide(TouchControllerState* state)
{
	if (!state)
		return;

	state->visible = false;
	state->freshTapPending = false;
	state->mouseMotionAccum = 0.0f;
	TouchControls_ClearFingers(state);
}

/****************************/
/*    DEVICE FILTERING      */
/****************************/

bool TouchControls_IsDirectTouchDeviceAllowed(SDL_TouchID touchID,
											  SDL_TouchDeviceType deviceType,
											  const char* deviceName)
{
	if (touchID == 0 || touchID == SDL_MOUSE_TOUCHID || touchID == SDL_PEN_TOUCHID)
		return false;

	// Reject trackpads (laptops, Chromebooks, iPad keyboard covers) and
	// indirect controller surfaces (Steam Controller, DualSense touchpads).
	if (deviceType != SDL_TOUCH_DEVICE_DIRECT)
		return false;

	// Belt-and-suspenders guard against external controllers / trackpads / pens
	// whose driver misreports them as direct touch. Do NOT block "virtual"
	// (Wayland names wl_touch "Virtual core touch") or "wacom" (2-in-1 laptops
	// use Wacom finger digitizers such as "Wacom HID ... Finger").
	if (deviceName && deviceName[0] != '\0')
	{
		if (EqualsCaseInsensitive(deviceName, "pen") || EqualsCaseInsensitive(deviceName, "pen_input"))
			return false;

		static const char* const kBlockedSubstrings[] =
		{
			"touchpad", "trackpad", "clickpad",
			"steam", "valve", "dualsense",
			"dualshock", "playstation", "wireless controller",
			"game controller", "pro controller", "xbox",
			"gamepad", "joystick", "stylus",
			"eraser", "mouse", "intuos",
			"bamboo",
		};

		for (size_t i = 0; i < sizeof(kBlockedSubstrings) / sizeof(kBlockedSubstrings[0]); i++)
		{
			if (ContainsCaseInsensitive(deviceName, kBlockedSubstrings[i]))
				return false;
		}

		// Reject standalone pen nodes ("Wacom HID 5266 Pen") while allowing combo
		// touchscreens whose finger node is named "... Pen and multitouch sensor Finger".
		if (ContainsWordCaseInsensitive(deviceName, "pen") && !ContainsWordCaseInsensitive(deviceName, "finger"))
			return false;
	}

	return true;
}

/****************************/
/*    APPEARANCE            */
/****************************/

float TouchControls_GetOpacityAlpha(uint8_t opacityLevel, bool pressed)
{
	switch (opacityLevel)
	{
		case kTouchOpacity_Low:
			return pressed ? 0.80f : 0.35f;
		case kTouchOpacity_High:
			return pressed ? 1.00f : 0.85f;
		case kTouchOpacity_Medium:
		default:
			return pressed ? 0.92f : 0.58f;
	}
}

float TouchControls_GetScaleMultiplier(uint8_t scaleLevel)
{
	switch (scaleLevel)
	{
		case kTouchScale_Small:
			return 0.85f;
		case kTouchScale_Large:
			return 1.18f;
		case kTouchScale_Medium:
		default:
			return 1.00f;
	}
}

uint8_t TouchControls_ResolveDefaultScale(bool isMobilePlatform, bool isTabletOrDesktopFormFactor)
{
	if (isMobilePlatform && !isTabletOrDesktopFormFactor)
		return kTouchScale_Large;
	return kTouchScale_Medium;
}

uint8_t TouchControls_GetDefaultScale(void)
{
#if defined(__ANDROID__)
	bool largeScreen = SDL_IsTablet() || SDL_IsChromebook() || SDL_IsDeXMode();
	return TouchControls_ResolveDefaultScale(true, largeScreen);
#elif defined(__IOS__)
	return TouchControls_ResolveDefaultScale(true, SDL_IsTablet());
#else
	return TouchControls_ResolveDefaultScale(false, true);
#endif
}

float TouchControls_GetLogicalWidth(int windowWidth, int windowHeight)
{
	if (windowWidth <= 0 || windowHeight <= 0)
		return 640.0f;

	float lw = TOUCH_OVERLAY_HEIGHT * (float)windowWidth / (float)windowHeight;

	// Extremely tall/narrow windows: keep the layout usable.
	if (lw < TOUCH_OVERLAY_MIN_WIDTH)
		lw = TOUCH_OVERLAY_MIN_WIDTH;
	return lw;
}

float TouchControls_GetLogicalHeight(int windowWidth, int windowHeight)
{
	if (windowWidth <= 0 || windowHeight <= 0)
		return TOUCH_OVERLAY_HEIGHT;

	// Where the width hits its minimum, grow the height instead, so that the logical
	// space keeps the window's aspect ratio: drawing (one uniform scale) and touch
	// hit-testing (normalized window coordinates) then always agree.
	float lh = TOUCH_OVERLAY_MIN_WIDTH * (float)windowHeight / (float)windowWidth;
	return lh > TOUCH_OVERLAY_HEIGHT ? lh : TOUCH_OVERLAY_HEIGHT;
}

/****************************/
/*    LAYOUT                */
/****************************/

static void AddButton(TouchLayout* layout, TouchControlId control, TouchIconId icon,
					  float cx, float cy, float diameter, float hitScale)
{
	if (layout->numButtons >= TOUCH_MAX_LAYOUT_BUTTONS)
		return;

	TouchButtonSpec* b = &layout->buttons[layout->numButtons++];
	b->control = control;
	b->icon = icon;
	b->cx = cx;
	b->cy = cy;
	b->diameter = diameter;
	b->hitRadius = diameter * 0.5f * hitScale;
}

void TouchControls_ComputeLayout(float logicalWidth, float logicalHeight,
								 const TouchSafeInsets* insets,
								 TouchContext context,
								 const TouchConfig* config,
								 TouchLayout* outLayout)
{
	if (!outLayout)
		return;

	memset(outLayout, 0, sizeof(*outLayout));

	float lw = logicalWidth > 1.0f ? logicalWidth : 640.0f;
	float lh = logicalHeight > 1.0f ? logicalHeight : TOUCH_OVERLAY_HEIGHT;

	float inLeft	= insets ? ClampFloat(insets->left,		0.0f, 0.40f) : 0.0f;
	float inRight	= insets ? ClampFloat(insets->right,	0.0f, 0.40f) : 0.0f;
	float inTop		= insets ? ClampFloat(insets->top,		0.0f, 0.40f) : 0.0f;
	float inBottom	= insets ? ClampFloat(insets->bottom,	0.0f, 0.40f) : 0.0f;

	// Safe rectangle in centered coordinates ([-lw/2, +lw/2], [-lh/2, +lh/2], Y down).
	const float padX = 10.0f;
	const float padTop = 10.0f;
	const float padBottom = 12.0f;
	float safeLeft		= -lw * 0.5f + lw * inLeft + padX;
	float safeRight		=  lw * 0.5f - lw * inRight - padX;
	float safeTop		= -lh * 0.5f + lh * inTop + padTop;
	float safeBottom	=  lh * 0.5f - lh * inBottom - padBottom;

	if (safeRight <= safeLeft + 100.0f)
	{
		safeLeft = -lw * 0.5f + padX;
		safeRight = lw * 0.5f - padX;
	}
	if (safeBottom <= safeTop + 100.0f)
	{
		safeTop = -lh * 0.5f + padTop;
		safeBottom = lh * 0.5f - padBottom;
	}

	float s = TouchControls_GetScaleMultiplier(config ? config->scale : kTouchScale_Medium);

	// Keep the two sticks and the weapon buttons from colliding on narrow 4:3 screens.
	float maxScaleForWidth = (safeRight - safeLeft) / 520.0f;
	if (maxScaleForWidth < s)
		s = ClampFloat(maxScaleForWidth, 0.65f, s);

	outLayout->context		= context;
	outLayout->logicalWidth	= lw;
	outLayout->logicalHeight= lh;
	outLayout->safeLeft		= safeLeft;
	outLayout->safeRight	= safeRight;
	outLayout->safeTop		= safeTop;
	outLayout->safeBottom	= safeBottom;

	if (context == kTouchContext_Menu)
	{
		// Toy-block D-pad hugging the bottom-left corner,
		// OK & Back buttons hugging the bottom-right corner.
		float dpadCx = safeLeft + 84.0f * s;
		float dpadCy = safeBottom - 84.0f * s;
		float dpadOffset = 54.0f * s;
		float dpadSize = 56.0f * s;

		AddButton(outLayout, kTouchControl_DirUp,		kTouchIcon_DirUp,		dpadCx, dpadCy - dpadOffset, dpadSize, 1.15f);
		AddButton(outLayout, kTouchControl_DirDown,		kTouchIcon_DirDown,		dpadCx, dpadCy + dpadOffset, dpadSize, 1.15f);
		AddButton(outLayout, kTouchControl_DirLeft,		kTouchIcon_DirLeft,		dpadCx - dpadOffset, dpadCy, dpadSize, 1.15f);
		AddButton(outLayout, kTouchControl_DirRight,	kTouchIcon_DirRight,	dpadCx + dpadOffset, dpadCy, dpadSize, 1.15f);

		float actionSize = 74.0f * s;
		float actionY = safeBottom - 52.0f * s;
		AddButton(outLayout, kTouchControl_MenuConfirm,	kTouchIcon_Confirm,	safeRight - 40.0f * s,	actionY, actionSize, 1.12f);
		AddButton(outLayout, kTouchControl_MenuBack,	kTouchIcon_Back,	safeRight - 128.0f * s,	actionY, actionSize, 1.12f);
		return;
	}

	// ---------------------------------------------------------------------
	// Gameplay: twin-stick. Left thumb walks, right thumb aims & fires.

	const float ringDiameter = 132.0f * s;
	const float nubDiameter = 64.0f * s;
	const float stickInset = ringDiameter * 0.5f + 10.0f * s;
	const float stickY = safeBottom - ringDiameter * 0.5f - 14.0f * s;

	TouchStickSpec* move = &outLayout->sticks[kTouchStick_Move];
	move->enabled		= true;
	move->floating		= config && config->moveStick == kTouchMoveStick_Floating;
	move->baseIcon		= kTouchIcon_MoveBase;
	move->nubIcon		= kTouchIcon_MoveNub;
	move->ringDiameter	= ringDiameter;
	move->nubDiameter	= nubDiameter;
	move->maxTravel		= 40.0f * s;
	move->inputTravel	= 56.0f * s;
	move->restX			= safeLeft + stickInset;
	move->restY			= stickY;
	move->claimRadius	= 96.0f * s;
	move->zoneMinX		= safeLeft + ringDiameter * 0.5f;
	move->zoneMaxX		= -lw * 0.06f;
	if (move->zoneMaxX < move->zoneMinX + 40.0f)
		move->zoneMaxX = move->zoneMinX + 40.0f;
	move->zoneMinY		= safeTop + 120.0f * s;
	move->zoneMaxY		= safeBottom - ringDiameter * 0.5f;
	if (move->zoneMaxY < move->zoneMinY + 20.0f)
		move->zoneMinY = move->zoneMaxY - 20.0f;

	TouchStickSpec* aim = &outLayout->sticks[kTouchStick_Aim];
	aim->enabled		= true;
	aim->floating		= false;
	aim->baseIcon		= kTouchIcon_AimBase;
	aim->nubIcon		= kTouchIcon_AimNub;
	aim->ringDiameter	= ringDiameter;
	aim->nubDiameter	= nubDiameter;
	aim->maxTravel		= 40.0f * s;
	aim->inputTravel	= 50.0f * s;
	aim->restX			= safeRight - stickInset;
	aim->restY			= stickY;
	aim->claimRadius	= 88.0f * s;

	// Weapon cycling arcs around the aim stick: "next" above it (used most), "prev" to its left.
	AddButton(outLayout, kTouchControl_NextWeapon, kTouchIcon_NextWeapon,
			  aim->restX, aim->restY - 122.0f * s, 58.0f * s, 1.12f);
	AddButton(outLayout, kTouchControl_PrevWeapon, kTouchIcon_PrevWeapon,
			  aim->restX - 124.0f * s, safeBottom - 30.0f * s, 52.0f * s, 1.12f);

	// Utility buttons tucked into the top-right corner.
	float utilY = safeTop + 28.0f * s;
	AddButton(outLayout, kTouchControl_Pause,	kTouchIcon_Pause,	safeRight - 28.0f * s,	utilY, 54.0f * s, 1.16f);
	AddButton(outLayout, kTouchControl_Radar,	kTouchIcon_Radar,	safeRight - 100.0f * s,	utilY, 54.0f * s, 1.14f);
}

/****************************/
/*    HIT TESTING           */
/****************************/

static void NormToLogical(const TouchLayout* layout, float normX, float normY, float* outLx, float* outLy)
{
	*outLx = (normX - 0.5f) * layout->logicalWidth;
	*outLy = (normY - 0.5f) * layout->logicalHeight;
}

static TouchControlId HitTestButton(const TouchLayout* layout, float lx, float ly)
{
	int bestBtn = -1;
	float bestDistSq = 1e30f;

	for (int b = 0; b < layout->numButtons; b++)
	{
		const TouchButtonSpec* btn = &layout->buttons[b];
		float dx = lx - btn->cx;
		float dy = ly - btn->cy;
		float distSq = dx * dx + dy * dy;
		if (distSq <= btn->hitRadius * btn->hitRadius && distSq < bestDistSq)
		{
			bestDistSq = distSq;
			bestBtn = b;
		}
	}

	if (bestBtn >= 0)
	{
		TouchControlId ctrl = layout->buttons[bestBtn].control;
		if (ctrl > kTouchControl_None && ctrl < NUM_TOUCH_CONTROLS)
			return ctrl;
	}

	return kTouchControl_None;
}

static bool StickAcceptsPoint(const TouchStickSpec* st, float lx, float ly)
{
	if (!st->enabled)
		return false;

	if (st->floating)
		return lx <= st->zoneMaxX && ly >= st->zoneMinY - kFloatingClaimSlack;

	float dx = lx - st->restX;
	float dy = ly - st->restY;
	return dx * dx + dy * dy <= st->claimRadius * st->claimRadius;
}

static bool TryClaimStick(TouchControllerState* state, const TouchLayout* layout,
						  SDL_TouchID touchID, SDL_FingerID fingerID, float lx, float ly)
{
	if (!layout)
		return false;

	for (int s = 0; s < NUM_TOUCH_STICKS; s++)
	{
		const TouchStickSpec* st = &layout->sticks[s];
		TouchStickState* stick = &state->sticks[s];

		if (stick->active || !StickAcceptsPoint(st, lx, ly))
			continue;

		stick->active = true;
		stick->touchId = touchID;
		stick->fingerId = fingerID;
		if (st->floating)
		{
			stick->anchorX = ClampFloat(lx, st->zoneMinX, st->zoneMaxX);
			stick->anchorY = ClampFloat(ly, st->zoneMinY, st->zoneMaxY);
		}
		else
		{
			stick->anchorX = st->restX;
			stick->anchorY = st->restY;
		}
		return true;
	}

	return false;
}

int TouchControls_VectorToOctant(float x, float y, float deadZone)
{
	float len = sqrtf(x * x + y * y);
	if (len <= deadZone || len <= 0.0f)
		return TOUCH_AIM_NONE;

	// 0 = up, clockwise. atan2(x, -y) is 0 when pointing up and grows clockwise (Y down).
	float angle = atan2f(x, -y);
	if (angle < 0.0f)
		angle += 2.0f * kPi;

	int octant = (int)floorf(angle / (kPi / 4.0f) + 0.5f);
	return octant & 7;
}

/****************************/
/*    EVENTS                */
/****************************/

static TouchFingerSlot* FindFinger(TouchControllerState* state, SDL_TouchID touchID, SDL_FingerID fingerID)
{
	for (int i = 0; i < TOUCH_MAX_FINGERS; i++)
	{
		TouchFingerSlot* f = &state->fingers[i];
		if (f->active && f->touchId == touchID && f->id == fingerID)
			return f;
	}
	return NULL;
}

bool TouchControls_HandleFingerDown(TouchControllerState* state,
									const TouchConfig* config,
									const TouchLayout* layout,
									SDL_TouchID touchID,
									SDL_TouchDeviceType deviceType,
									const char* deviceName,
									SDL_FingerID fingerID,
									float normX, float normY)
{
	if (!state)
		return false;

	// In Off mode, suppress the gameplay overlay while keeping menu-context
	// touches enabled so touch-only devices can always get back to Settings.
	if (config && config->overlayMode == kTouchOverlayMode_Off
		&& (!layout || layout->context != kTouchContext_Menu))
	{
		return false;
	}

	if (!TouchControls_IsDirectTouchDeviceAllowed(touchID, deviceType, deviceName))
		return false;

	// The layout can switch between menus and gameplay before this frame's events are
	// read: drop the old context's fingers now, so that Evaluate keeps this new press.
	if (layout && state->lastContext != layout->context)
	{
		if (state->visible)
			TouchControls_ClearFingers(state);
		state->lastContext = layout->context;
	}

	bool wasVisible = state->visible;
	state->visible = true;
	state->mouseMotionAccum = 0.0f;

	TouchFingerSlot* slot = FindFinger(state, touchID, fingerID);
	if (!slot)
	{
		for (int i = 0; i < TOUCH_MAX_FINGERS; i++)
		{
			if (!state->fingers[i].active)
			{
				slot = &state->fingers[i];
				break;
			}
		}
	}

	bool hitControl = false;

	if (slot)
	{
		slot->touchId = touchID;
		slot->id = fingerID;
		slot->normX = normX;
		slot->normY = normY;
		slot->active = true;
		slot->showOnly = !wasVisible;
		slot->ghostFrames = 0;

		if (layout)
		{
			float lx = 0.0f;
			float ly = 0.0f;
			NormToLogical(layout, normX, normY, &lx, &ly);

			// Buttons win over the generous stick claim areas around them.
			TouchControlId ctrl = HitTestButton(layout, lx, ly);
			bool ownsStick = FindStickOwnedBy(state, touchID, fingerID) >= 0;

			if (ctrl != kTouchControl_None && !ownsStick)
			{
				hitControl = true;
				// Latch so same-frame FINGER_DOWN + FINGER_UP taps register. Skip when
				// this touch merely revealed a hidden overlay, so that invisible buttons
				// underneath are not pressed by accident.
				if (!slot->showOnly)
					state->latchedControlPressed[ctrl] = true;
			}
			else if (ownsStick || TryClaimStick(state, layout, touchID, fingerID, lx, ly))
			{
				// Moving/aiming immediately on the revealing touch is desirable.
				hitControl = true;
				slot->showOnly = false;
			}
		}
	}

	// A tap on empty screen space dismisses splash screens and cutscenes.
	// Taps on controls don't, so the D-pad can't accidentally confirm a choice.
	if (!hitControl)
		state->freshTapPending = true;

	return true;
}

void TouchControls_HandleFingerMotion(TouchControllerState* state,
									  const TouchLayout* layout,
									  SDL_TouchID touchID,
									  SDL_TouchDeviceType deviceType,
									  const char* deviceName,
									  SDL_FingerID fingerID,
									  float normX, float normY)
{
	// Motion NEVER reveals a hidden overlay.
	if (!state || !state->visible)
		return;

	if (!TouchControls_IsDirectTouchDeviceAllowed(touchID, deviceType, deviceName))
		return;

	TouchFingerSlot* f = FindFinger(state, touchID, fingerID);
	if (!f)
		return;

	f->normX = normX;
	f->normY = normY;
	f->ghostFrames = 0;

	// Let a thumb slide onto a fixed stick it didn't initially land on.
	if (!f->showOnly && layout && FindStickOwnedBy(state, touchID, fingerID) < 0)
	{
		float lx = 0.0f;
		float ly = 0.0f;
		NormToLogical(layout, normX, normY, &lx, &ly);
		if (HitTestButton(layout, lx, ly) == kTouchControl_None)
		{
			for (int s = 0; s < NUM_TOUCH_STICKS; s++)
			{
				const TouchStickSpec* st = &layout->sticks[s];
				if (st->enabled && !st->floating && !state->sticks[s].active && StickAcceptsPoint(st, lx, ly))
				{
					TryClaimStick(state, layout, touchID, fingerID, lx, ly);
					break;
				}
			}
		}
	}
}

static void ReleaseFinger(TouchControllerState* state, TouchFingerSlot* f)
{
	int s = FindStickOwnedBy(state, f->touchId, f->id);
	if (s >= 0)
		ReleaseStick(&state->sticks[s]);

	f->active = false;
	f->showOnly = false;
	f->touchId = 0;
	f->id = 0;
	f->ghostFrames = 0;
}

void TouchControls_HandleFingerUp(TouchControllerState* state, SDL_TouchID touchID, SDL_FingerID fingerID)
{
	if (!state)
		return;

	TouchFingerSlot* f = FindFinger(state, touchID, fingerID);
	if (f)
	{
		ReleaseFinger(state, f);
	}
	else
	{
		int s = FindStickOwnedBy(state, touchID, fingerID);
		if (s >= 0)
			ReleaseStick(&state->sticks[s]);
	}
}

void TouchControls_HandleOtherDeviceInput(TouchControllerState* state)
{
	TouchControls_Hide(state);
}

void TouchControls_HandleMouseMotion(TouchControllerState* state, float dx, float dy)
{
	if (!state || !state->visible)
		return;

	state->mouseMotionAccum += fabsf(dx) + fabsf(dy);
	if (state->mouseMotionAccum >= 10.0f)
		TouchControls_Hide(state);
}

void TouchControls_PruneMissingFingers(TouchControllerState* state,
									   const TouchLiveFinger* liveFingers,
									   int numLiveFingers,
									   int maxGhostFrames)
{
	if (!state)
		return;

	for (int i = 0; i < TOUCH_MAX_FINGERS; i++)
	{
		TouchFingerSlot* f = &state->fingers[i];
		if (!f->active)
			continue;

		bool found = false;
		for (int j = 0; j < numLiveFingers && liveFingers; j++)
		{
			if (liveFingers[j].touchId == f->touchId && liveFingers[j].fingerId == f->id)
			{
				found = true;
				break;
			}
		}

		if (found)
		{
			f->ghostFrames = 0;
		}
		else if (++f->ghostFrames > maxGhostFrames)
		{
			ReleaseFinger(state, f);
		}
	}
}

/****************************/
/*    EVALUATION            */
/****************************/

static void ApplyRadialDeadZone(float x, float y, float deadZone, float* outX, float* outY, float* outMag)
{
	float len = sqrtf(x * x + y * y);
	if (len <= deadZone || len <= 0.0f)
	{
		*outX = 0.0f;
		*outY = 0.0f;
		*outMag = 0.0f;
		return;
	}

	float scaled = (len - deadZone) / (1.0f - deadZone);
	if (scaled > 1.0f)
		scaled = 1.0f;

	*outX = x / len * scaled;
	*outY = y / len * scaled;
	*outMag = scaled;
}

void TouchControls_Evaluate(TouchControllerState* state, const TouchConfig* config, const TouchLayout* layout)
{
	if (!state || !layout)
		return;

	if (config && config->overlayMode == kTouchOverlayMode_Off && layout->context != kTouchContext_Menu)
	{
		TouchControls_Hide(state);
		state->lastContext = layout->context;
		return;
	}

	// Switching between menus and gameplay while visible clears held fingers, so that
	// a gameplay press cannot accidentally confirm/cancel a freshly opened dialog.
	if (state->lastContext != layout->context)
	{
		if (state->visible)
			TouchControls_ClearFingers(state);
		state->lastContext = layout->context;
	}

	memset(state->controlPressed, 0, sizeof(state->controlPressed));
	memset(&state->output, 0, sizeof(state->output));
	state->output.aim = TOUCH_AIM_NONE;

	if (!state->visible)
	{
		memset(state->latchedControlPressed, 0, sizeof(state->latchedControlPressed));
		for (int s = 0; s < NUM_TOUCH_STICKS; s++)
			ReleaseStick(&state->sticks[s]);
		return;
	}

	// Drop sticks whose finger vanished or that the current layout doesn't have.
	for (int s = 0; s < NUM_TOUCH_STICKS; s++)
	{
		TouchStickState* stick = &state->sticks[s];
		if (stick->active && (!layout->sticks[s].enabled || !FindFinger(state, stick->touchId, stick->fingerId)))
			ReleaseStick(stick);
	}

	for (int i = 0; i < TOUCH_MAX_FINGERS; i++)
	{
		const TouchFingerSlot* f = &state->fingers[i];
		if (!f->active || f->showOnly)
			continue;

		float lx = 0.0f;
		float ly = 0.0f;
		NormToLogical(layout, f->normX, f->normY, &lx, &ly);

		int s = FindStickOwnedBy(state, f->touchId, f->id);
		if (s >= 0)
		{
			const TouchStickSpec* st = &layout->sticks[s];
			TouchStickState* stick = &state->sticks[s];

			float travel = st->inputTravel > 1.0f ? st->inputTravel : (st->maxTravel > 1.0f ? st->maxTravel : 40.0f);

			if (st->floating)
			{
				stick->anchorX = ClampFloat(stick->anchorX, st->zoneMinX, st->zoneMaxX);
				stick->anchorY = ClampFloat(stick->anchorY, st->zoneMinY, st->zoneMaxY);
			}
			else
			{
				stick->anchorX = st->restX;
				stick->anchorY = st->restY;
			}

			float dx = (lx - stick->anchorX) / travel;
			float dy = (ly - stick->anchorY) / travel;
			float len = sqrtf(dx * dx + dy * dy);
			if (len > 1.0f)
			{
				dx /= len;
				dy /= len;
			}
			stick->x = dx;
			stick->y = dy;
			continue;
		}

		// Closest button for this finger; a thumb may slide across the D-pad freely.
		TouchControlId ctrl = HitTestButton(layout, lx, ly);
		if (ctrl != kTouchControl_None)
			state->controlPressed[ctrl] = true;
	}

	// Consume same-frame FINGER_DOWN + FINGER_UP taps latched since the last tick.
	for (int c = 0; c < NUM_TOUCH_CONTROLS; c++)
	{
		if (state->latchedControlPressed[c])
		{
			state->controlPressed[c] = true;
			state->latchedControlPressed[c] = false;
		}
	}

	TouchOutputState* out = &state->output;

	if (layout->context == kTouchContext_Menu)
	{
		out->uiUp		= state->controlPressed[kTouchControl_DirUp];
		out->uiDown		= state->controlPressed[kTouchControl_DirDown];
		out->uiLeft		= state->controlPressed[kTouchControl_DirLeft];
		out->uiRight	= state->controlPressed[kTouchControl_DirRight];
		out->uiConfirm	= state->controlPressed[kTouchControl_MenuConfirm];
		out->uiBack		= state->controlPressed[kTouchControl_MenuBack];
		return;
	}

	// Movement
	const TouchStickState* move = &state->sticks[kTouchStick_Move];
	if (move->active)
	{
		ApplyRadialDeadZone(move->x, move->y, kMoveStickDeadZone, &out->moveX, &out->moveY, &out->moveMagnitude);

		switch (TouchControls_VectorToOctant(out->moveX, out->moveY, 0.0f))
		{
			case 0:	out->up = true;							break;
			case 1:	out->up = true;		out->right = true;	break;
			case 2:							out->right = true;	break;
			case 3:	out->down = true;	out->right = true;	break;
			case 4:	out->down = true;						break;
			case 5:	out->down = true;	out->left = true;	break;
			case 6:							out->left = true;	break;
			case 7:	out->up = true;		out->left = true;	break;
			default:												break;
		}
	}

	// Aim & fire: any thumb on the aim stick fires; deflection picks the direction,
	// a thumb resting in the center fires wherever Mike is facing.
	const TouchStickState* aim = &state->sticks[kTouchStick_Aim];
	if (aim->active)
	{
		out->fire = true;
		out->aim = TouchControls_VectorToOctant(aim->x, aim->y, kAimStickDeadZone);
	}

	out->prevWeapon	= state->controlPressed[kTouchControl_PrevWeapon];
	out->nextWeapon	= state->controlPressed[kTouchControl_NextWeapon];
	out->radar		= state->controlPressed[kTouchControl_Radar];
	out->pause		= state->controlPressed[kTouchControl_Pause];
}

bool TouchControls_ConsumeFreshTap(TouchControllerState* state)
{
	if (!state || !state->freshTapPending)
		return false;

	state->freshTapPending = false;
	return true;
}
