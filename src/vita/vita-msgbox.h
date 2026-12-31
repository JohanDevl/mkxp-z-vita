/*
** vita-msgbox.h
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
*/

#ifndef MKXPZ_VITA_MSGBOX_H
#define MKXPZ_VITA_MSGBOX_H

#ifdef __vita__

/* Shows a message on the RGSS thread and returns once it is confirmed. */
void vitaShowMessageBox(const char *body);

#endif /* __vita__ */

#endif /* MKXPZ_VITA_MSGBOX_H */
