/*
** spritebatch.h
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
**
** A draw call is slow with the GPU driver of the Vita, about 0.1 ms, and games
** like Pokemon Essentials make a sprite of every tile on the screen. Sprites
** that follow each other and share their texture and effects are drawn with
** a single call.
*/

#ifndef SPRITEBATCH_H
#define SPRITEBATCH_H

#ifdef __vita__

#include "etc-internal.h"
#include "etc.h"
#include "gl-util.h"
#include "vertex.h"

namespace SpriteBatch
{
	struct Key
	{
		TEX::ID tex;
		Vec2i texSize;
		BlendType blendType;

		/* Without, tone and color are not looked at */
		bool effect;
		Vec4 tone, color;
	};

	/* Draws the sprites so far first if this one differs. */
	void add(const Key &key, const Vertex quad[4], const float matrix[16], float opacity);

	/* Call before anything else is drawn or changes the state for drawing. */
	void flush();
}

#endif // __vita__

#endif // SPRITEBATCH_H
