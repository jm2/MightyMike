#if !(GLRENDER)

#include <SDL3/SDL.h>
#include "myglobals.h"
#include "externs.h"
#include "misc.h"
#include "renderdrivers.h"
#include "framebufferfilter.h"
#include "touch_overlay.h"
#include "input.h"

#if _DEBUG
#define CHECK_SDL_ERROR(success)										\
	do {					 											\
		if (!success)													\
			DoFatalSDLError(success, __func__, __LINE__);				\
	} while(0)

static void DoFatalSDLError(int error, const char* file, int line)
{
	static char alertbuf[1024];
	SDL_snprintf(alertbuf, sizeof(alertbuf), "SDL error %d\nin %s:%d\n%s", error, file, line, SDL_GetError());
	DoFatalAlert(alertbuf);
}
#else
#define CHECK_SDL_ERROR(success) (void) (success)
#endif

static SDL_Renderer*	gSDLRenderer		= NULL;
static SDL_Texture*		gSDLTexture			= NULL;
static color_t*			gFinalFramebuffer	= NULL;
static SDL_Texture*		gTouchAtlasTexture	= NULL;
static bool				gTouchAtlasFailed	= false;
const char*				gRendererName		= "NULL";
Boolean					gCanDoHQStretch		= true;

Boolean SDLRender_Init(void)
{
	gSDLRenderer = SDL_CreateRenderer(gSDLWindow, NULL);
	if (!gSDLRenderer)
		return false;
	// The texture bound to the renderer is created in-game after loading the prefs.

#if !(NOVSYNC)
	SDL_SetRenderVSync(gSDLRenderer, 1);
#endif
	
	const char* sdlRendererName = SDL_GetRendererName(gSDLRenderer);
	if (sdlRendererName)
	{
		static char rendererName[32];
		SDL_snprintf(rendererName, sizeof(rendererName), "sdl-%s-%d", sdlRendererName, (int) sizeof(color_t) * 8);
		gRendererName = rendererName;
	}
	
	SDL_SetRenderLogicalPresentation(gSDLRenderer, VISIBLE_WIDTH, VISIBLE_HEIGHT, SDL_LOGICAL_PRESENTATION_LETTERBOX);

	return true;
}

static void SDLRender_NukeTextureAndBuffers(void)
{
	if (gFinalFramebuffer)
	{
		DisposePtr((Ptr) gFinalFramebuffer);
		gFinalFramebuffer = NULL;
	}

	if (gSDLTexture)
	{
		SDL_DestroyTexture(gSDLTexture);
		gSDLTexture = NULL;
	}
}

void SDLRender_Shutdown(void)
{
	ShutdownRenderThreads();

	SDLRender_NukeTextureAndBuffers();

	if (gTouchAtlasTexture)
	{
		SDL_DestroyTexture(gTouchAtlasTexture);
		gTouchAtlasTexture = NULL;
	}
	gTouchAtlasFailed = false;

	if (gSDLRenderer)
	{
		SDL_DestroyRenderer(gSDLRenderer);
		gSDLRenderer = NULL;
	}
}

void SDLRender_InitTexture(void)
{
	// Nuke old texture and RGBA buffers
	SDLRender_NukeTextureAndBuffers();

	bool crisp = (gEffectiveScalingType == kScaling_PixelPerfect);
	int textureSizeMultiplier = (gEffectiveScalingType == kScaling_HQStretch) ? 2 : 1;

	// Allocate buffer
	gFinalFramebuffer = (color_t*) NewPtrClear((VISIBLE_WIDTH * 2) * (VISIBLE_HEIGHT * 2) * (int) sizeof(color_t));
	GAME_ASSERT(gFinalFramebuffer);

	// Recreate texture
	gSDLTexture = SDL_CreateTexture(
			gSDLRenderer,
#if FRAMEBUFFER_COLOR_DEPTH == 16
			SDL_PIXELFORMAT_RGB565,
#else
			SDL_PIXELFORMAT_RGBA8888,
#endif
			SDL_TEXTUREACCESS_STREAMING,
			VISIBLE_WIDTH * textureSizeMultiplier,
			VISIBLE_HEIGHT * textureSizeMultiplier);
	GAME_ASSERT(gSDLTexture);

	// Set scaling quality
	SDL_SetTextureScaleMode(gSDLTexture, crisp ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);

	// Set logical size
	SDL_SetRenderLogicalPresentation(gSDLRenderer, VISIBLE_WIDTH, VISIBLE_HEIGHT, crisp ? SDL_LOGICAL_PRESENTATION_INTEGER_SCALE : SDL_LOGICAL_PRESENTATION_LETTERBOX);
}

static SDL_Texture* GetTouchAtlasTexture(void)
{
	if (gTouchAtlasTexture || gTouchAtlasFailed)
		return gTouchAtlasTexture;

	SDL_Surface* atlas = TouchOverlay_LoadAtlas();
	if (atlas)
	{
		gTouchAtlasTexture = SDL_CreateTextureFromSurface(gSDLRenderer, atlas);
		SDL_DestroySurface(atlas);
	}

	if (gTouchAtlasTexture)
	{
		SDL_SetTextureScaleMode(gTouchAtlasTexture, SDL_SCALEMODE_LINEAR);
		if (!SDL_SetTextureBlendMode(gTouchAtlasTexture, SDL_BLENDMODE_BLEND_PREMULTIPLIED))
			SDL_SetTextureBlendMode(gTouchAtlasTexture, SDL_BLENDMODE_BLEND);
	}
	else
	{
		gTouchAtlasFailed = true;
		DisableTouchControls();
	}

	return gTouchAtlasTexture;
}

// Draw the touch overlay over the whole window, at native resolution,
// regardless of the game's logical presentation (letterboxing, integer scaling).
static void DrawTouchOverlay(void)
{
	// The whole window in pixels: the current (logical) output size would only be
	// the letterboxed game area, which is smaller than the touch layout's window.
	int pw = 0;
	int ph = 0;
	if (!SDL_GetRenderOutputSize(gSDLRenderer, &pw, &ph))
		return;

	TouchOverlayQuad quads[TOUCH_OVERLAY_MAX_QUADS];
	int numQuads = TouchOverlay_BuildQuads(pw, ph, quads, TOUCH_OVERLAY_MAX_QUADS);
	if (numQuads <= 0)
		return;

	SDL_Texture* atlas = GetTouchAtlasTexture();
	if (!atlas)
		return;

	int logicalW = 0;
	int logicalH = 0;
	SDL_RendererLogicalPresentation logicalMode = SDL_LOGICAL_PRESENTATION_DISABLED;
	SDL_GetRenderLogicalPresentation(gSDLRenderer, &logicalW, &logicalH, &logicalMode);
	SDL_SetRenderLogicalPresentation(gSDLRenderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);

	float atlasW = 0;
	float atlasH = 0;
	SDL_GetTextureSize(atlas, &atlasW, &atlasH);

	for (int i = 0; i < numQuads; i++)
	{
		const TouchOverlayQuad* q = &quads[i];
		SDL_FRect src = { q->u0 * atlasW, q->v0 * atlasH, (q->u1 - q->u0) * atlasW, (q->v1 - q->v0) * atlasH };
		SDL_FRect dst = { q->x, q->y, q->w, q->h };

		// Premultiplied alpha: scale color by alpha too
		float c = q->tint * q->alpha;
		SDL_SetTextureColorModFloat(atlas, c, c, c);
		SDL_SetTextureAlphaModFloat(atlas, q->alpha);
		SDL_RenderTexture(gSDLRenderer, atlas, &src, &dst);
	}

	SDL_SetRenderLogicalPresentation(gSDLRenderer, logicalW, logicalH, logicalMode);
}

void SDLRender_PresentFramebuffer(void)
{
	bool success = true;

	//-------------------------------------------------------------------------
	// Convert indexed to RGBA, with optional post-processing

	ConvertFramebufferMT(gFinalFramebuffer);

	//-------------------------------------------------------------------------
	// Update SDL texture

	int pitch = VISIBLE_WIDTH * (int) sizeof(color_t);

	if (gEffectiveScalingType == kScaling_HQStretch)
		pitch *= 2;

	success = SDL_UpdateTexture(gSDLTexture, NULL, gFinalFramebuffer, pitch);
	CHECK_SDL_ERROR(success);

	//-------------------------------------------------------------------------
	// Present it

	SDL_RenderClear(gSDLRenderer);
	success = SDL_RenderTexture(gSDLRenderer, gSDLTexture, NULL, NULL);
	CHECK_SDL_ERROR(success);
	DrawTouchOverlay();
	SDL_RenderPresent(gSDLRenderer);
}

#endif
