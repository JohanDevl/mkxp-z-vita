/*
** spritebatch.cpp
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
*/

#ifdef __vita__

#include "spritebatch.h"

#include "gl-fun.h"
#include "global-ibo.h"
#include "glstate.h"
#include "shader.h"
#include "sharedstate.h"

#include <vector>

namespace SpriteBatch
{

static const size_t MAX_QUADS = 2000;

static std::vector<Vertex> vertices;
static Key current;

static bool same(const Key &a, const Key &b)
{
	return a.tex == b.tex && a.texSize == b.texSize && a.blendType == b.blendType && a.effect == b.effect &&
	       (!a.effect || (a.tone == b.tone && a.color == b.color));
}

void add(const Key &key, const Vertex quad[4], const float matrix[16], float opacity)
{
	if (!vertices.empty() && (!same(key, current) || vertices.size() >= MAX_QUADS * 4))
		flush();

	current = key;

	for (int i = 0; i < 4; ++i)
	{
		const Vec2 &pos = quad[i].pos;
		Vertex vert;
		vert.pos = Vec2(matrix[0] * pos.x + matrix[4] * pos.y + matrix[12],
		                matrix[1] * pos.x + matrix[5] * pos.y + matrix[13]);
		vert.texPos = quad[i].texPos;
		vert.color = Vec4(1, 1, 1, opacity);
		vertices.push_back(vert);
	}
}

static void setUp(ShaderBase &shader)
{
	shader.applyViewportProj();
	shader.setTranslation(Vec2i());
	TEX::bind(current.tex);
	shader.setTexSize(current.texSize);
}

void flush()
{
	if (vertices.empty())
		return;

	const size_t quads = vertices.size() / 4;
	shState->ensureQuadIBO(quads);

	if (current.effect)
	{
		SpriteBatchShader &shader = shState->shaders().spriteBatch;
		shader.bind();
		shader.setTone(current.tone);
		shader.setColor(current.color);
		setUp(shader);
	}
	else
	{
		SimpleAlphaShader &shader = shState->shaders().simpleAlpha;
		shader.bind();
		setUp(shader);
	}

	glState.blendMode.pushSet(current.blendType);
	TEX::setSmooth(false);

	/* Out of plain memory, which the driver copies. Writing to a buffer
	 * object makes it wait for the drawings before that used it. */
	if (gl.BindVertexArray)
		gl.BindVertexArray(0);
	VBO::unbind();
	IBO::bind(shState->globalIBO().ibo);

	const char *base = reinterpret_cast<const char *>(&vertices[0]);
	for (GLsizei i = 0; i < VertexTraits<Vertex>::attrCount; ++i)
	{
		const VertexAttribute &va = VertexTraits<Vertex>::attr[i];
		gl.EnableVertexAttribArray(va.index);
		gl.VertexAttribPointer(va.index, va.size, va.type, GL_FALSE, sizeof(Vertex),
		                       base + reinterpret_cast<size_t>(va.offset));
	}

	gl.DrawElements(GL_TRIANGLES, quads * 6, _GL_INDEX_TYPE, 0);

	for (GLsizei i = 0; i < VertexTraits<Vertex>::attrCount; ++i)
		gl.DisableVertexAttribArray(VertexTraits<Vertex>::attr[i].index);
	IBO::unbind();

	glState.blendMode.pop();
	vertices.clear();
}

}

#endif // __vita__
