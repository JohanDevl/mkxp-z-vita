/*
** vita-mem.h
**
** This file is part of mkxp. Memory budget on the PlayStation Vita.
**
** mkxp is free software: you can redistribute it and/or modify
** it under the terms of the GNU General Public License as published by
** the Free Software Foundation, either version 2 of the License, or
** (at your option) any later version.
*/

#ifndef MKXPZ_VITA_MEM_H
#define MKXPZ_VITA_MEM_H

#ifdef __vita__

/* Writes the state of the heap and of the kernel's budgets to boot.log. */
void vitaLogMemory(const char *when);

/* Whether the heap or the memory for textures is nearly used up */
bool vitaMemoryTight();

/* Logs the memory state when operator new fails. */
void vitaInstallMemoryHandler();

/* Whether the budget asked for with ATTRIBUTE2 was there at the start. */
bool vitaHasExtendedMemory();

/* Call for every frame: logs each time the heap has grown by another 16 MiB,
 * and the frame rate once a minute. */
void vitaTrackMemory();

#endif /* __vita__ */

#endif /* MKXPZ_VITA_MEM_H */
