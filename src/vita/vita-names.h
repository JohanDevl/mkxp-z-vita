/*
** vita-names.h
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
*/

#ifndef MKXPZ_VITA_NAMES_H
#define MKXPZ_VITA_NAMES_H

#ifdef __vita__

#include <string>

/* UTF-8 with the accents joined to their letters (NFC), or the name
 * unchanged when there is nothing to join. */
std::string vitaComposeName(const std::string &name);

#endif /* __vita__ */

#endif /* MKXPZ_VITA_NAMES_H */
