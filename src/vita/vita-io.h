/*
** vita-io.h
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
**
** Looking a file up on the memory card means reading its folder, and some
** hold thousands. Games ask for many files that do not exist: each sound and
** picture with every extension, and every picture first in the folder of a
** translation. What is in Graphics and Audio is known once the path cache is
** there, so those lookups never reach the card.
*/

#ifndef VITA_IO_H
#define VITA_IO_H

#ifdef __vita__

#include <string>

#include <stdint.h>

/* The folder of the game, then everything in it with its path there */
void vitaFilesBegin(const std::string &folder);
void vitaFilesAdd(const std::string &name);
void vitaFilesEnd();

/* Stands for a picture of the game, by the name it was asked for; 0 when it is
 * not in Graphics, or could change. */
uint64_t vitaPictureKey(const char *name);

#endif /* __vita__ */

#endif /* VITA_IO_H */
