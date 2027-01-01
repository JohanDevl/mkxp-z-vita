/*
** vita-trace.h
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
*/

#ifndef VITA_TRACE_H
#define VITA_TRACE_H

/* Logs the system calls refused to the GPU driver. After its modules are
 * loaded, before the GL context is made. */
void vitaTraceInstall();

/* Logs how many objects the driver made and freed. */
void vitaTraceCounts(const char *when);

#endif // VITA_TRACE_H
