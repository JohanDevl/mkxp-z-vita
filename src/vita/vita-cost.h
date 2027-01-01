/*
** vita-cost.h
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
**
** Where the time of a frame goes, for boot.log. The emulator cannot tell: its
** driver and its memory card are not the console's.
*/

#ifndef VITA_COST_H
#define VITA_COST_H

#ifdef __vita__

#include <stdint.h>

/* Adds the time it exists to one kind. Only for the thread of the scripts,
 * elsewhere it does nothing. Kinds can contain each other: reading a picture
 * is also part of decoding it. */
class VitaCost {
public:
    enum Kind { STAT, OPEN, READ, DECODE, UPLOAD, TARGET, TEXT, BLT, GC, DRAW, SWAP, KINDS };

    explicit VitaCost(Kind kind);
    ~VitaCost();
    void amount(unsigned int bytes) { bytes_ = bytes; }

    static void begin(Kind kind);
    static void end(Kind kind);

    /* Call on the thread of the scripts */
    static void start();

    /* A frame is over, ms after the last one. Logs it when it took long. */
    static void frame(float ms);

    /* Logs what an average frame was made of, and starts again. */
    static void average();

private:
    const Kind kind_;
    const uint64_t start_;
    unsigned int bytes_;
};

#endif /* __vita__ */

#endif /* VITA_COST_H */
