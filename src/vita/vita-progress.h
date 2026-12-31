/*
** vita-progress.h
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
*/

#ifndef MKXPZ_VITA_PROGRESS_H
#define MKXPZ_VITA_PROGRESS_H

#ifdef __vita__

/* The loading bar of the start, before the game draws anything. Called on
 * the thread that owns the GL context; cheap to call often. */
void vitaProgressStep();                      /* one more file seen */
void vitaProgressScripts(int done, int total); /* scripts compiled */

#endif /* __vita__ */

#endif /* MKXPZ_VITA_PROGRESS_H */
