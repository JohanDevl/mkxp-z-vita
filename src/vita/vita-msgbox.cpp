/*
** vita-msgbox.cpp
**
** Message boxes drawn by the engine (print, msgbox, script errors).
**
** SDL's Vita message box is the system dialog, which needs libgxm. The PVR
** driver owns the GPU here and libgxm was never initialized, so the box is
** a sprite above everything else instead.
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
*/

#ifdef __vita__

#include "vita-msgbox.h"

#include <SDL_gamecontroller.h>

#include <algorithm>
#include <climits>
#include <vector>

#include "bitmap.h"
#include "etc-internal.h"
#include "eventthread.h"
#include "font.h"
#include "graphics.h"
#include "sharedstate.h"
#include "sprite.h"

static const int MARGIN = 12;
static const int FONT_SIZE = 20;

/* Greedy wrap; a word wider than the line is cut between characters. */
static std::vector<std::string> wrapText(Bitmap &bmp, const std::string &text, int width) {
    std::vector<std::string> lines;
    std::string line, word;

    auto fits = [&](const std::string &s) { return bmp.textSize(s.c_str()).w <= width; };
    auto endWord = [&]() {
        if (word.empty())
            return;
        std::string joined = line.empty() ? word : line + " " + word;
        if (fits(joined)) {
            line = joined;
        } else {
            if (!line.empty())
                lines.push_back(line);
            line.clear();
            for (size_t i = 0; i < word.size();) {
                size_t n = 1;
                while (i + n < word.size() && ((unsigned char)word[i + n] & 0xC0) == 0x80)
                    ++n;
                const std::string ch = word.substr(i, n);
                if (!line.empty() && !fits(line + ch)) {
                    lines.push_back(line);
                    line.clear();
                }
                line += ch;
                i += n;
            }
        }
        word.clear();
    };

    for (char c : text) {
        if (c == '\r')
            continue;
        if (c == '\n') {
            endWord();
            lines.push_back(line);
            line.clear();
        } else if (c == ' ' || c == '\t') {
            endWord();
        } else {
            word += c;
        }
    }
    endWord();
    if (!line.empty())
        lines.push_back(line);
    while (!lines.empty() && lines.back().empty())
        lines.pop_back();
    return lines;
}

static bool confirmHeld() {
    const bool *buttons = EventThread::controllerState.buttons;
    return buttons[SDL_CONTROLLER_BUTTON_A] || buttons[SDL_CONTROLLER_BUTTON_B];
}

/* One frame; false once the application has to quit. */
static bool frame() {
    shState->graphics().update(false);
    return !shState->rtData().rqTerm;
}

void vitaShowMessageBox(const char *body) {
    Graphics &gfx = shState->graphics();
    const int width = gfx.width(), height = gfx.height();
    const int brightness = gfx.getBrightness();

    Font font(0, FONT_SIZE);
    Color white(255, 255, 255, 255);
    font.setColor(white);
    Bitmap page(width, height);
    page.setInitFont(&font);

    const std::vector<std::string> lines = wrapText(page, body, width - 2 * MARGIN);
    const int lineHeight = std::max(page.textSize("Ag").h, 8);
    const size_t perPage = std::max((height - 2 * MARGIN) / lineHeight - 1, 1);

    Sprite sprite;
    sprite.setZ(INT_MAX);
    sprite.setBitmap(&page);

    /* Errors like to happen in the middle of a transition or a fade. */
    gfx.transition(0);
    gfx.setBrightness(255);

    bool alive = true;
    for (size_t first = 0; alive && (first == 0 || first < lines.size()); first += perPage) {
        page.fillRect(0, 0, width, height, Vec4(0.08f, 0.10f, 0.16f, 1.0f));
        const size_t last = std::min(first + perPage, lines.size());
        for (size_t i = first; i < last; ++i)
            if (!lines[i].empty())
                page.drawText(MARGIN, MARGIN + (int)(i - first) * lineHeight, width - 2 * MARGIN, lineHeight, lines[i].c_str());
        page.drawText(MARGIN, height - MARGIN - lineHeight, width - 2 * MARGIN, lineHeight,
                      last < lines.size() ? "[X] ..." : "[X] OK", Bitmap::Right);

        /* The press that led here must not close the box. */
        while (alive && confirmHeld())
            alive = frame();
        while (alive && !confirmHeld())
            alive = frame();
    }
    while (alive && confirmHeld())
        alive = frame();

    gfx.setBrightness(brightness);
}

#endif /* __vita__ */
