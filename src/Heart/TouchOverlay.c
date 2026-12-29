//
// TouchOverlay.c
// Turn the touch layout + finger state into quads for the renderers,
// and load the toy-store sprite atlas.
//

#include "myglobals.h"
#include "externs.h"
#include "misc.h"
#include "input.h"
#include "touch_controls.h"
#include "touch_overlay.h"

const TouchLayout* GetTouchOverlayLayout(void);
const TouchControllerState* GetTouchOverlayState(void);

static void SetIconUV(TouchOverlayQuad* q, int icon)
{
	const float cell = 1.0f / TOUCH_ATLAS_COLUMNS;
	const int rows = (NUM_TOUCH_ICONS + TOUCH_ATLAS_COLUMNS - 1) / TOUCH_ATLAS_COLUMNS;
	const float cellV = 1.0f / rows;

	int col = icon % TOUCH_ATLAS_COLUMNS;
	int row = icon / TOUCH_ATLAS_COLUMNS;

	q->u0 = col * cell;
	q->u1 = q->u0 + cell;
	q->v0 = row * cellV;
	q->v1 = q->v0 + cellV;
}

static bool AddQuad(TouchOverlayQuad* quads, int* numQuads, int maxQuads,
					const TouchLayout* layout, float pixelScale,
					int icon, float cx, float cy, float diameter,
					float alpha, float tint)
{
	if (*numQuads >= maxQuads)
		return false;

	TouchOverlayQuad* q = &quads[(*numQuads)++];

	float px = (cx + layout->logicalWidth * 0.5f) * pixelScale;
	float py = (cy + layout->logicalHeight * 0.5f) * pixelScale;
	float size = diameter * pixelScale;

	q->x = px - size * 0.5f;
	q->y = py - size * 0.5f;
	q->w = size;
	q->h = size;
	q->alpha = alpha;
	q->tint = tint;
	SetIconUV(q, icon);
	return true;
}

int TouchOverlay_BuildQuads(int pixelWidth, int pixelHeight, TouchOverlayQuad* quads, int maxQuads)
{
	if (!quads || maxQuads <= 0 || pixelWidth <= 0 || pixelHeight <= 0)
		return 0;

	if (!IsTouchControlsVisible())
		return 0;

	const TouchLayout* layout = GetTouchOverlayLayout();
	const TouchControllerState* state = GetTouchOverlayState();
	if (!layout || !state || layout->logicalHeight <= 0.0f)
		return 0;

	const float pixelScale = (float) pixelHeight / layout->logicalHeight;
	const uint8_t opacity = gGamePrefs.touchOpacity;
	const float kIdleTint = 0.92f;
	const float kPressedTint = 1.0f;

	int numQuads = 0;

	// Sticks: ring, then the nub that follows the thumb
	for (int s = 0; s < NUM_TOUCH_STICKS; s++)
	{
		const TouchStickSpec* st = &layout->sticks[s];
		const TouchStickState* stick = &state->sticks[s];
		if (!st->enabled)
			continue;

		bool active = stick->active;
		float baseX = (st->floating && active) ? stick->anchorX : st->restX;
		float baseY = (st->floating && active) ? stick->anchorY : st->restY;

		float alpha = TouchControls_GetOpacityAlpha(opacity, active);
		if (st->floating && !active)
			alpha *= 0.55f;		// a floating stick at rest is only a hint of where to put your thumb

		float tint = active ? kPressedTint : kIdleTint;

		AddQuad(quads, &numQuads, maxQuads, layout, pixelScale, st->baseIcon,
				baseX, baseY, st->ringDiameter, alpha, tint);

		AddQuad(quads, &numQuads, maxQuads, layout, pixelScale, st->nubIcon,
				baseX + stick->x * st->maxTravel, baseY + stick->y * st->maxTravel,
				st->nubDiameter * (active ? 0.94f : 1.0f), alpha, tint);
	}

	// Buttons
	for (int i = 0; i < layout->numButtons; i++)
	{
		const TouchButtonSpec* btn = &layout->buttons[i];
		bool pressed = btn->control > kTouchControl_None && btn->control < NUM_TOUCH_CONTROLS
					&& state->controlPressed[btn->control];

		AddQuad(quads, &numQuads, maxQuads, layout, pixelScale, btn->icon,
				btn->cx, btn->cy, btn->diameter * (pressed ? 0.92f : 1.0f),
				TouchControls_GetOpacityAlpha(opacity, pressed),
				pressed ? kPressedTint : kIdleTint);
	}

	return numQuads;
}

SDL_Surface* TouchOverlay_LoadAtlas(void)
{
	FSSpec spec;
	short refNum = 0;
	long size = 0;

	if (noErr != FSMakeFSSpec(gDataSpec.vRefNum, gDataSpec.parID, ":Images:touchcontrols.png", &spec)
		|| noErr != FSpOpenDF(&spec, fsRdPerm, &refNum))
	{
		SDL_Log("Touch overlay atlas not found");
		return NULL;
	}

	if (noErr != GetEOF(refNum, &size) || size <= 0)
	{
		FSClose(refNum);
		return NULL;
	}

	Ptr bytes = NewPtr(size);
	long readCount = size;
	OSErr err = FSRead(refNum, &readCount, bytes);
	FSClose(refNum);

	if (err != noErr || readCount != size)
	{
		DisposePtr(bytes);
		return NULL;
	}

#if SDL_VERSION_ATLEAST(3, 4, 0)
	SDL_Surface* png = SDL_LoadPNG_IO(SDL_IOFromConstMem(bytes, (size_t) size), true);
#else
	// Only reachable when building against an older system SDL; every official build
	// uses the pinned SDL submodule.
	SDL_Surface* png = NULL;
	SDL_SetError("decoding PNG requires SDL 3.4 or newer");
#endif
	DisposePtr(bytes);

	if (!png)
	{
		SDL_Log("Couldn't decode touch overlay atlas: %s", SDL_GetError());
		return NULL;
	}

	SDL_Surface* rgba = SDL_ConvertSurface(png, SDL_PIXELFORMAT_RGBA32);
	SDL_DestroySurface(png);

	if (!rgba)
		return NULL;

	SDL_PremultiplySurfaceAlpha(rgba, false);
	return rgba;
}
