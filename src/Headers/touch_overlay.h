//
// touch_overlay.h
// Renderer-agnostic helpers that turn the touch layout into textured quads.
// Both GLRender.c and SDLRender.c draw these on top of the game framebuffer,
// at the window's native resolution (not the game's 640x480 / 832x480 canvas).
//

#pragma once

#include <SDL3/SDL.h>
#include <stdbool.h>

#define TOUCH_OVERLAY_MAX_QUADS 16

typedef struct
{
	// Destination rectangle in window pixels (origin top-left)
	float x;
	float y;
	float w;
	float h;

	// Source rectangle in normalized atlas coordinates
	float u0;
	float v0;
	float u1;
	float v1;

	float alpha;	// [0, 1]
	float tint;		// [0, 1] RGB multiplier (idle controls are slightly dimmed)
} TouchOverlayQuad;

// Fill `quads` for a drawable of the given pixel size. Returns 0 if the overlay is hidden.
int TouchOverlay_BuildQuads(int pixelWidth, int pixelHeight, TouchOverlayQuad* quads, int maxQuads);

// Load Data/Images/touchcontrols.png as a premultiplied-alpha RGBA32 surface
// (bytes R,G,B,A in memory). Returns NULL if the atlas can't be loaded;
// the caller owns the surface.
SDL_Surface* TouchOverlay_LoadAtlas(void);
