/****************************/
/*   	  INPUT.C	   	    */
/* By Brian Greenstone      */
/* (c)1997-99 Pangea Software  */
/* (c)2022 Iliyas Jorio     */
/****************************/


/***************/
/* EXTERNALS   */
/***************/

#include <Pomme.h>
#include <SDL3/SDL.h>
#include <math.h>

#include "myglobals.h"
#include "misc.h"
#include "input.h"
#include "window.h"
#include "structures.h"
#include "externs.h"
#include "main.h"
#include "io.h"
#include "touch_controls.h"

/**********************/
/*     PROTOTYPES     */
/**********************/

SDL_Gamepad*		gSDLGamepad = NULL;
SDL_Haptic*			gSDLHaptic = NULL;

Byte				gRawKeyboardState[SDL_SCANCODE_COUNT];
char				gTextInput[64];

Byte				gNeedStates[NUM_CONTROL_NEEDS];

static void ParseAltEnter(void);
static void OnJoystickRemoved(SDL_JoystickID which);
static void RefreshTouchLayout(void);

/****************************/
/*    CONSTANTS             */
/****************************/

enum
{
	KEYSTATE_ACTIVE_BIT		= 0b001,
	KEYSTATE_CHANGE_BIT		= 0b010,
	KEYSTATE_IGNORE_BIT		= 0b100,

	KEYSTATE_OFF			= 0b000,
	KEYSTATE_DOWN			= KEYSTATE_ACTIVE_BIT | KEYSTATE_CHANGE_BIT,
	KEYSTATE_HELD			= KEYSTATE_ACTIVE_BIT,
	KEYSTATE_UP				= KEYSTATE_OFF | KEYSTATE_CHANGE_BIT,
	KEYSTATE_IGNOREHELD		= KEYSTATE_OFF | KEYSTATE_IGNORE_BIT,
};

const int16_t kJoystickDeadZone		= (33 * 32767 / 100);
const int16_t kJoystickDeadZone_UI	= (66 * 32767 / 100);

// While a thumb rests on the touch aim stick, the attack need is released for one
// sim frame out of every kTouchAutoFirePeriod so that semi-automatic weapons keep
// firing. The released frame is always odd, so full-auto weapons (which only fire
// on even frames) lose nothing.
#define kTouchAutoFirePeriod	6

// Ghost-finger grace period (input updates) for OS gestures or transient drops.
#define kTouchMaxGhostFrames	6


/**********************/
/*     VARIABLES      */
/**********************/

// Context-aware touch overlay (direct touchscreens only; hidden on boot on all
// platforms and dismissed as soon as another input device is used).
static TouchControllerState	gTouchState;
static TouchLayout			gTouchLayout;
static bool					gTouchLayoutValid = false;
static float				gTouchLayoutLastW = 0.0f;
static float				gTouchLayoutLastH = 0.0f;
static TouchSafeInsets		gTouchLayoutLastInsets = {0};
static TouchContext			gTouchLayoutLastContext = kTouchContext_Menu;
static TouchConfig			gTouchLayoutLastConfig = {0};
static bool					gTouchNeeds[NUM_CONTROL_NEEDS];
static bool					gBackgroundPausePending = false;
static bool					gTouchUnavailable = false;


/**********************/
/* STATIC FUNCTIONS   */
/**********************/

static inline void UpdateKeyState(Byte* state, bool downNow)
{
	switch (*state)	// look at prev state
	{
		case KEYSTATE_HELD:
		case KEYSTATE_DOWN:
			*state = downNow ? KEYSTATE_HELD : KEYSTATE_UP;
			break;

		case KEYSTATE_OFF:
		case KEYSTATE_UP:
		default:
			*state = downNow ? KEYSTATE_DOWN : KEYSTATE_OFF;
			break;

		case KEYSTATE_IGNOREHELD:
			*state = downNow ? KEYSTATE_IGNOREHELD : KEYSTATE_OFF;
			break;
	}
}

#pragma mark - Touch overlay

static TouchConfig GetCurrentTouchConfig(void)
{
	TouchConfig cfg =
	{
		.overlayMode	= gGamePrefs.touchOverlayMode,
		.moveStick		= gGamePrefs.touchMoveStick,
		.opacity		= gGamePrefs.touchOpacity,
		.scale			= gGamePrefs.touchScale,
	};
	return cfg;
}

static TouchContext GetCurrentTouchContext(void)
{
	if (gIsInGame && !gIsGamePaused && gDemoMode == DEMO_MODE_OFF)
		return kTouchContext_Gameplay;
	return kTouchContext_Menu;
}

static TouchSafeInsets GetTouchSafeInsets(void)
{
	TouchSafeInsets insets = {0};
	if (!gSDLWindow)
		return insets;

	int winW = 0;
	int winH = 0;
	SDL_Rect safe = {0};
	if (SDL_GetWindowSize(gSDLWindow, &winW, &winH) && winW > 0 && winH > 0
		&& SDL_GetWindowSafeArea(gSDLWindow, &safe) && safe.w > 0 && safe.h > 0)
	{
		float fw = (float) winW;
		float fh = (float) winH;
		insets.left		= (float) safe.x / fw;
		insets.top		= (float) safe.y / fh;
		insets.right	= (float) (winW - (safe.x + safe.w)) / fw;
		insets.bottom	= (float) (winH - (safe.y + safe.h)) / fh;
	}
	return insets;
}

static void RefreshTouchLayout(void)
{
	int winW = 640;
	int winH = 480;
	if (gSDLWindow)
		SDL_GetWindowSize(gSDLWindow, &winW, &winH);

	float lw = TouchControls_GetLogicalWidth(winW, winH);
	float lh = TouchControls_GetLogicalHeight(winW, winH);
	TouchSafeInsets insets = GetTouchSafeInsets();
	TouchContext context = GetCurrentTouchContext();
	TouchConfig cfg = GetCurrentTouchConfig();

	if (gTouchLayoutValid
		&& lw == gTouchLayoutLastW
		&& lh == gTouchLayoutLastH
		&& 0 == SDL_memcmp(&insets, &gTouchLayoutLastInsets, sizeof(insets))
		&& context == gTouchLayoutLastContext
		&& 0 == SDL_memcmp(&cfg, &gTouchLayoutLastConfig, sizeof(cfg)))
	{
		return;
	}

	TouchControls_ComputeLayout(lw, lh, &insets, context, &cfg, &gTouchLayout);
	gTouchLayoutLastW = lw;
	gTouchLayoutLastH = lh;
	gTouchLayoutLastInsets = insets;
	gTouchLayoutLastContext = context;
	gTouchLayoutLastConfig = cfg;
	gTouchLayoutValid = true;
}

bool IsTouchControlsVisible(void)
{
#if defined(__TVOS__)
	return false;		// the Siri Remote is an indirect touch surface; it acts as a gamepad
#else
	if (gGamePrefs.touchOverlayMode == kTouchOverlayMode_Off
		&& GetCurrentTouchContext() != kTouchContext_Menu)
	{
		return false;
	}
	return gTouchState.visible;
#endif
}

const TouchLayout* GetTouchOverlayLayout(void)
{
	if (!gTouchLayoutValid)
		RefreshTouchLayout();
	return &gTouchLayout;
}

const TouchControllerState* GetTouchOverlayState(void)
{
	return &gTouchState;
}

void HideTouchControls(void)
{
	TouchControls_Hide(&gTouchState);
	SDL_memset(gTouchNeeds, 0, sizeof(gTouchNeeds));
}

void RevealTouchControlsForTest(void)
{
	if (!gTouchUnavailable)
		gTouchState.visible = true;
}

void DisableTouchControls(void)
{
	// Invisible controls would be worse than none: stop listening to the touchscreen
	if (!gTouchUnavailable)
		SDL_Log("Touch controls disabled: the overlay can't be drawn");
	gTouchUnavailable = true;
	TouchControls_ClearFingers(&gTouchState);
	HideTouchControls();
}

bool ConsumePendingBackgroundPause(void)
{
	if (!gBackgroundPausePending)
		return false;
	gBackgroundPausePending = false;
	return true;
}

static bool SDLCALL HandleAppLifecycleEvent(void* userdata, SDL_Event* event)
{
	(void) userdata;

	switch (event->type)
	{
		case SDL_EVENT_WILL_ENTER_BACKGROUND:
			// Mobile OSes may kill a backgrounded process without further notice.
			SavePrefs();
			TouchControls_ClearFingers(&gTouchState);
			if (GetCurrentTouchContext() == kTouchContext_Gameplay)
			{
				// Auto-pause so that players don't resume in the middle of a fight,
				// and so that touch-only devices with the overlay turned off can
				// still reach the quit dialog.
				gBackgroundPausePending = true;
			}
			break;

		case SDL_EVENT_DID_ENTER_BACKGROUND:
			TouchControls_ClearFingers(&gTouchState);
			break;

		default:
			break;
	}

	return true;
}

static void PruneGhostTouchFingers(void)
{
#if !defined(__TVOS__)
	if (!gTouchState.visible)
		return;

	bool anyActive = false;
	for (int i = 0; i < TOUCH_MAX_FINGERS; i++)
		anyActive |= gTouchState.fingers[i].active;
	if (!anyActive)
		return;

	TouchLiveFinger liveFingers[TOUCH_MAX_FINGERS * 2];
	int numLiveFingers = 0;

	int numDevices = 0;
	SDL_TouchID* devices = SDL_GetTouchDevices(&numDevices);
	if (devices)
	{
		for (int d = 0; d < numDevices; d++)
		{
			SDL_TouchID tid = devices[d];
			if (!TouchControls_IsDirectTouchDeviceAllowed(tid, SDL_GetTouchDeviceType(tid), SDL_GetTouchDeviceName(tid)))
				continue;

			int numFingers = 0;
			SDL_Finger** fingers = SDL_GetTouchFingers(tid, &numFingers);
			if (!fingers)
				continue;

			for (int f = 0; f < numFingers && numLiveFingers < (int)SDL_arraysize(liveFingers); f++)
			{
				liveFingers[numLiveFingers].touchId = tid;
				liveFingers[numLiveFingers].fingerId = fingers[f]->id;
				numLiveFingers++;
			}
			SDL_free(fingers);
		}
		SDL_free(devices);
	}

	TouchControls_PruneMissingFingers(&gTouchState, liveFingers, numLiveFingers, kTouchMaxGhostFrames);
#endif
}

static void UpdateTouchNeeds(void)
{
	SDL_memset(gTouchNeeds, 0, sizeof(gTouchNeeds));

	if (!IsTouchControlsVisible())
		return;

	const TouchOutputState* out = &gTouchState.output;

	if (gTouchLayout.context == kTouchContext_Gameplay)
	{
		gTouchNeeds[kNeed_Up]			= out->up;
		gTouchNeeds[kNeed_Down]			= out->down;
		gTouchNeeds[kNeed_Left]			= out->left;
		gTouchNeeds[kNeed_Right]		= out->right;
		gTouchNeeds[kNeed_PrevWeapon]	= out->prevWeapon;
		gTouchNeeds[kNeed_NextWeapon]	= out->nextWeapon;
		gTouchNeeds[kNeed_Radar]		= out->radar;
		gTouchNeeds[kNeed_UIPause]		= out->pause;
		gTouchNeeds[kNeed_Attack]		= out->fire && (gFrames % kTouchAutoFirePeriod) != (kTouchAutoFirePeriod - 1);
	}
	else
	{
		gTouchNeeds[kNeed_UIUp]			= out->uiUp;
		gTouchNeeds[kNeed_UIDown]		= out->uiDown;
		gTouchNeeds[kNeed_UILeft]		= out->uiLeft;
		gTouchNeeds[kNeed_UIRight]		= out->uiRight;
		gTouchNeeds[kNeed_UIConfirm]	= out->uiConfirm;
		gTouchNeeds[kNeed_UIBack]		= out->uiBack;
	}
}

static void DeactivateTouchControls(void)
{
	if (gTouchState.visible)
		HideTouchControls();
}

/************************* INIT INPUT *********************************/

void InitInput(void)
{
	TouchControls_Reset(&gTouchState);
	gTouchLayoutValid = false;
	gBackgroundPausePending = false;
	SDL_memset(gTouchNeeds, 0, sizeof(gTouchNeeds));

	// Remove-then-add is idempotent and self-heals across SDL_Quit()/SDL_Init()
	// when Android reuses the process.
	SDL_RemoveEventWatch(HandleAppLifecycleEvent, NULL);
	if (!SDL_AddEventWatch(HandleAppLifecycleEvent, NULL))
		SDL_Log("Couldn't install app lifecycle event watch: %s", SDL_GetError());
}


void UpdateInput(void)
{

	gTextInput[0] = '\0';


	/**********************/
	/* DO SDL MAINTENANCE */
	/**********************/

	int mouseWheelDelta = 0;

	gTouchState.freshTapPending = false;		// a fresh tap only counts during the frame it happened
	RefreshTouchLayout();						// keep layout fresh for this frame's hit-testing

	SDL_PumpEvents();
	SDL_Event event;
	while (SDL_PollEvent(&event))
	{
		switch (event.type)
		{
		case SDL_EVENT_QUIT:
			CleanQuit();
			return;

		case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
			CleanQuit();
			return;

		case SDL_EVENT_WINDOW_RESIZED:
		case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
		case SDL_EVENT_WINDOW_SAFE_AREA_CHANGED:
			OnChangeIntegerScaling();
			gTouchLayoutValid = false;
			break;

		case SDL_EVENT_WINDOW_FOCUS_LOST:
		case SDL_EVENT_WINDOW_MINIMIZED:
			TouchControls_ClearFingers(&gTouchState);		// prevent stuck controls across focus loss
			break;

		case SDL_EVENT_TEXT_INPUT:
			SDL_snprintf(gTextInput, sizeof(gTextInput), "%s", event.text.text);
			break;

		case SDL_EVENT_GAMEPAD_ADDED:
			TryOpenGamepad(false);
			break;

		case SDL_EVENT_GAMEPAD_REMOVED:
			OnJoystickRemoved(event.gdevice.which);
			break;

		case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
		case SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN:
			DeactivateTouchControls();
			break;

		case SDL_EVENT_GAMEPAD_AXIS_MOTION:
			if (SDL_abs(event.gaxis.value) > kJoystickDeadZone)
				DeactivateTouchControls();
			break;

		case SDL_EVENT_KEY_DOWN:
			// Ignore key repeat, and the Android back key (it belongs to the touchscreen's navigation bar).
			// Typing on the on-screen keyboard (high score name entry) doesn't count either.
			if (!event.key.repeat
				&& event.key.scancode != SDL_SCANCODE_AC_BACK
				&& !(SDL_HasScreenKeyboardSupport() && SDL_ScreenKeyboardShown(gSDLWindow)))
			{
				DeactivateTouchControls();
			}
			break;

		case SDL_EVENT_MOUSE_BUTTON_DOWN:
			if (event.button.which != SDL_TOUCH_MOUSEID)
				DeactivateTouchControls();
			break;

		case SDL_EVENT_MOUSE_MOTION:
			if (event.motion.which != SDL_TOUCH_MOUSEID)
				TouchControls_HandleMouseMotion(&gTouchState, event.motion.xrel, event.motion.yrel);
			break;

		case SDL_EVENT_MOUSE_WHEEL:
			mouseWheelDelta += event.wheel.y;
			mouseWheelDelta += event.wheel.x;
			if (event.wheel.which != SDL_TOUCH_MOUSEID)
				DeactivateTouchControls();
			break;

#if !defined(__TVOS__)
		// Direct touchscreen input (never activated by motion, trackpads,
		// mouse/pen-emulated touch, or gamepad touchpads).
		case SDL_EVENT_FINGER_DOWN:
		{
			if (gTouchUnavailable)
				break;
			SDL_TouchID tid = event.tfinger.touchID;
			SDL_TouchDeviceType dtype = SDL_GetTouchDeviceType(tid);
			const char* dname = SDL_GetTouchDeviceName(tid);
			TouchConfig cfg = GetCurrentTouchConfig();
			bool wasVisible = gTouchState.visible;
			RefreshTouchLayout();		// a resize earlier in this batch may have invalidated it
			if (TouchControls_HandleFingerDown(&gTouchState, &cfg, &gTouchLayout,
					tid, dtype, dname, event.tfinger.fingerID, event.tfinger.x, event.tfinger.y))
			{
				if (!wasVisible)
					SDL_Log("Touch overlay activated: touchID=%llu type=%d name='%s'",
							(unsigned long long) tid, (int) dtype, dname ? dname : "");
			}
			break;
		}

		case SDL_EVENT_FINGER_MOTION:
		{
			SDL_TouchID tid = event.tfinger.touchID;
			RefreshTouchLayout();
			TouchControls_HandleFingerMotion(&gTouchState, &gTouchLayout,
					tid, SDL_GetTouchDeviceType(tid), SDL_GetTouchDeviceName(tid),
					event.tfinger.fingerID, event.tfinger.x, event.tfinger.y);
			break;
		}

		case SDL_EVENT_FINGER_UP:
		case SDL_EVENT_FINGER_CANCELED:
			TouchControls_HandleFingerUp(&gTouchState, event.tfinger.touchID, event.tfinger.fingerID);
			break;
#endif
		}
	}

	// --------------------------------------------
	// Evaluate touch controls for this frame

	RefreshTouchLayout();
	PruneGhostTouchFingers();
	{
		TouchConfig cfg = GetCurrentTouchConfig();
		TouchControls_Evaluate(&gTouchState, &cfg, &gTouchLayout);
	}
	UpdateTouchNeeds();

	// --------------------------------------------
	// Update raw keyboard state

	int numkeys = 0;
	const bool* keystate = SDL_GetKeyboardState(&numkeys);
	uint32_t mouseButtons = SDL_GetMouseState(NULL, NULL);

	{
		int minNumKeys = numkeys < SDL_SCANCODE_COUNT ? numkeys : SDL_SCANCODE_COUNT;

		for (int i = 0; i < minNumKeys; i++)
		{
			UpdateKeyState(&gRawKeyboardState[i], keystate[i]);
		}

		// fill out the rest
		for (int i = minNumKeys; i < SDL_SCANCODE_COUNT; i++)
		{
			UpdateKeyState(&gRawKeyboardState[i], false);
		}
	}

	// --------------------------------------------
	// Parse system key chords

	ParseAltEnter();

	if ((!gIsInGame || gIsGamePaused) && IsCmdQPressed())
	{
		CleanQuit();
	}

	// --------------------------------------------
	// Update needs

	for (int i = 0; i < NUM_CONTROL_NEEDS; i++)
	{
		const KeyBinding* kb = &gGamePrefs.keys[i];

		bool downNow = false;

		for (int j = 0; j < KEYBINDING_MAX_KEYS; j++)
			if (kb->key[j] && kb->key[j] < numkeys)
				downNow |= KEYSTATE_ACTIVE_BIT & gRawKeyboardState[kb->key[j]];

		switch (kb->mouse.type)
		{
			case kButton:
				downNow |= KEYSTATE_ACTIVE_BIT & (mouseButtons & SDL_BUTTON_MASK(kb->mouse.id));
				break;

			case kAxisPlus:
				downNow |= mouseWheelDelta > 0;
				break;

			case kAxisMinus:
				downNow |= mouseWheelDelta < 0;
				break;

			default:
				break;
		}

		if (gSDLGamepad)
		{
			int16_t deadZone = i >= NUM_REMAPPABLE_NEEDS
								? kJoystickDeadZone_UI
								: kJoystickDeadZone;

			for (int j = 0; j < KEYBINDING_MAX_GAMEPAD_BUTTONS; j++)
			{
				switch (kb->gamepad[j].type)
				{
					case kButton:
						downNow |= KEYSTATE_ACTIVE_BIT & SDL_GetGamepadButton(gSDLGamepad, kb->gamepad[j].id);
						break;

					case kAxisPlus:
						downNow |= SDL_GetGamepadAxis(gSDLGamepad, kb->gamepad[j].id) > deadZone;
						break;

					case kAxisMinus:
						downNow |= SDL_GetGamepadAxis(gSDLGamepad, kb->gamepad[j].id) < -deadZone;
						break;

					default:
						break;
				}
			}
		}

		// Android system back key acts like Escape
		if (i == kNeed_UIBack || i == kNeed_UIPause)
			downNow |= KEYSTATE_ACTIVE_BIT & gRawKeyboardState[SDL_SCANCODE_AC_BACK];

		downNow |= gTouchNeeds[i];

		UpdateKeyState(&gNeedStates[i], downNow);
	}
}

void ClearInput(void)
{
	SDL_memset(gRawKeyboardState, KEYSTATE_HELD, sizeof(gRawKeyboardState));
	SDL_memset(gNeedStates, KEYSTATE_HELD, sizeof(gNeedStates));
//	ClearMouseState();
//	EatMouseEvents();
}

static void ParseAltEnter(void)
{
#if MM_MOBILE
	return;		// always fullscreen
#endif

	if ((GetSDLKeyState(SDL_SCANCODE_LALT) || GetSDLKeyState(SDL_SCANCODE_RALT))
		&& GetNewSDLKeyState(SDL_SCANCODE_RETURN))
	{
		gRawKeyboardState[SDL_SCANCODE_LALT] = KEYSTATE_IGNOREHELD;
		gRawKeyboardState[SDL_SCANCODE_RALT] = KEYSTATE_IGNOREHELD;
		gRawKeyboardState[SDL_SCANCODE_RETURN] = KEYSTATE_IGNOREHELD;

#if 0
		gGamePrefs.displayMode++;
		gGamePrefs.displayMode %= kDisplayMode_COUNT;
#else
		static int previousFullscreenSetting = kDisplayMode_FullscreenStretched;

		if (gGamePrefs.displayMode == kDisplayMode_Windowed)
		{
			gGamePrefs.displayMode = previousFullscreenSetting;
		}
		else
		{
			previousFullscreenSetting = gGamePrefs.displayMode;
			gGamePrefs.displayMode = kDisplayMode_Windowed;
		}
#endif

		SetFullscreenMode(false);
	}
}

/************************ GET SKIP KEY STATE ***************************/

bool UserWantsOut(void)
{
	if (GetNewNeedState(kNeed_UIConfirm) || GetNewNeedState(kNeed_UIBack))
		return true;

	// A direct touchscreen tap on empty space dismisses splash screens, cutscenes, the radar...
	if (GetCurrentTouchContext() == kTouchContext_Menu && TouchControls_ConsumeFreshTap(&gTouchState))
		return true;

	return false;
}

bool GetNewTouchConfirm(void)
{
	return gTouchNeeds[kNeed_UIConfirm] && GetNewNeedState(kNeed_UIConfirm);
}

bool UserWantsOutContinuous(void)
{
	return GetNeedState(kNeed_UIConfirm) || GetNeedState(kNeed_UIBack);
}

#pragma mark -


bool GetNewSDLKeyState(SDL_Scancode sdlScanCode)
{
	return gRawKeyboardState[sdlScanCode] == KEYSTATE_DOWN;
}

bool GetSDLKeyState(SDL_Scancode sdlScanCode)
{
	return gRawKeyboardState[sdlScanCode] == KEYSTATE_DOWN || gRawKeyboardState[sdlScanCode] == KEYSTATE_HELD;
}

bool GetNeedState(int needID)
{
	GAME_ASSERT(needID < NUM_CONTROL_NEEDS);
	return 0 != (gNeedStates[needID] & KEYSTATE_ACTIVE_BIT);
}

bool GetNewNeedState(int needID)
{
	GAME_ASSERT(needID < NUM_CONTROL_NEEDS);
	return gNeedStates[needID] == KEYSTATE_DOWN;
}

bool IsCmdQPressed(void)
{
#if __APPLE__
	return (GetSDLKeyState(SDL_SCANCODE_LGUI) || GetSDLKeyState(SDL_SCANCODE_RGUI))
		&& GetNewSDLKeyState(SDL_GetScancodeFromKey(SDLK_Q, NULL));
#else
	// on non-mac systems, alt-f4 is handled by the system
	return false;
#endif
}


#pragma mark -

/****************************** SDL JOYSTICK FUNCTIONS ********************************/

SDL_Gamepad* TryOpenGamepad(bool showMessage)
{
	if (gSDLGamepad)
	{
		SDL_Log("Already have a valid gamepad.");
		return gSDLGamepad;
	}

	int numJoysticks = 0;
	SDL_JoystickID* joysticks = SDL_GetJoysticks(&numJoysticks);

	for (int i = 0; i < numJoysticks && gSDLGamepad == NULL; i++)
	{
		SDL_JoystickID joystickID = joysticks[i];
		if (SDL_IsGamepad(joystickID))
		{
			gSDLGamepad = SDL_OpenGamepad(joystickID);
			if (gSDLGamepad)
				GAME_ASSERT(SDL_GetGamepadID(gSDLGamepad) == joystickID);
		}
	}

	SDL_free(joysticks);
	joysticks = NULL;

	if (numJoysticks == 0)
	{
		return NULL;
	}

	if (!gSDLGamepad)
	{
		SDL_Log("Joystick(s) found, but none is suitable as an SDL_Gamepad.");
		if (showMessage)
		{
			char messageBuf[1024];
			SDL_snprintf(messageBuf, sizeof(messageBuf),
				"The game does not support your controller yet (\"%s\").\n\n"
				"You can play with the keyboard instead. Sorry!",
				SDL_GetJoystickNameForID(0));
			SDL_ShowSimpleMessageBox(
				SDL_MESSAGEBOX_WARNING,
				"Controller not supported",
				messageBuf,
				gSDLWindow);
		}
		return NULL;
	}

	SDL_Log("Opened joystick %d as controller: %s", SDL_GetGamepadID(gSDLGamepad), SDL_GetGamepadName(gSDLGamepad));

	gSDLHaptic = SDL_OpenHapticFromJoystick(SDL_GetGamepadJoystick(gSDLGamepad));
	if (gSDLHaptic)
	{
		SDL_InitHapticRumble(gSDLHaptic);
	}

	return gSDLGamepad;
}

static void OnJoystickRemoved(SDL_JoystickID which)
{
	if (NULL == gSDLGamepad)		// don't care, I didn't open any controller
		return;

	if (which != SDL_GetGamepadID(gSDLGamepad))	// don't care, this isn't the joystick I'm using
		return;

	SDL_Log("Current joystick was removed: %d", which);

	// Nuke haptic device, if any
	if (gSDLHaptic)
	{
		SDL_CloseHaptic(gSDLHaptic);
		gSDLHaptic = NULL;
	}

	// Nuke reference to this controller+joystick
	SDL_CloseGamepad(gSDLGamepad);
	gSDLGamepad = NULL;

	// Try to open another gamepad if any is connected.
	TryOpenGamepad(false);
}

int32_t GetLeftStickMagnitude_Fix32(void)
{
	if (IsTouchControlsVisible() && gTouchLayout.context == kTouchContext_Gameplay
		&& gTouchState.output.moveMagnitude > 0.0f)
	{
		return (int32_t)(0x10000 * gTouchState.output.moveMagnitude);
	}

	if (!gSDLGamepad)
	{
		return 0;
	}

	int dxRaw = (int) SDL_GetGamepadAxis(gSDLGamepad, SDL_GAMEPAD_AXIS_LEFTX);
	int dyRaw = (int) SDL_GetGamepadAxis(gSDLGamepad, SDL_GAMEPAD_AXIS_LEFTY);

	int magnitudeSquared = dxRaw * dxRaw + dyRaw * dyRaw;

	if (magnitudeSquared < kJoystickDeadZone * kJoystickDeadZone)
	{
		return 0;
	}

	return (int32_t)(0x10000 * sqrtf(dxRaw * dxRaw + dyRaw * dyRaw) / 32767.0f);
}

short GetRightStick8WayAim(void)
{
	if (IsTouchControlsVisible() && gTouchLayout.context == kTouchContext_Gameplay
		&& gTouchState.output.aim != TOUCH_AIM_NONE)
	{
		_Static_assert(AIM_UP == 0 && AIM_RIGHT == 2 && AIM_DOWN == 4 && AIM_LEFT == 6 && AIM_UP_LEFT == 7,
			"touch aim octants must match AIM_xxx numbering");
		return (short) gTouchState.output.aim;
	}

	if (!gSDLGamepad)
	{
		return AIM_NONE;
	}

	int dxRaw = (int) SDL_GetGamepadAxis(gSDLGamepad, SDL_GAMEPAD_AXIS_RIGHTX);
	int dyRaw = (int) SDL_GetGamepadAxis(gSDLGamepad, SDL_GAMEPAD_AXIS_RIGHTY);

	bool right	= dxRaw > kJoystickDeadZone;
	bool left	= dxRaw < -kJoystickDeadZone;
	bool down	= dyRaw > kJoystickDeadZone;
	bool up		= dyRaw < -kJoystickDeadZone;

	if (down)
	{
		if (right)		return AIM_DOWN_RIGHT;
		else if (left)	return AIM_DOWN_LEFT;
		else			return AIM_DOWN;
	}
	else if (up)
	{
		if (right)		return AIM_UP_RIGHT;
		else if (left)	return AIM_UP_LEFT;
		else			return AIM_UP;
	}
	else
	{
		if (right)		return AIM_RIGHT;
		else if (left)	return AIM_LEFT;
		else			return AIM_NONE;
	}
}
