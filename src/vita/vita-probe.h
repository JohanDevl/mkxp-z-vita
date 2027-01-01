/*
** vita-probe.h
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
*/

#ifndef MKXPZ_VITA_PROBE_H
#define MKXPZ_VITA_PROBE_H

#ifdef __vita__

/* What the GPU driver is started with, in KiB */
struct VitaGpuHints {
    unsigned int driver, pdsFragment, parameters;
};
extern VitaGpuHints vitaGpuHints;

/* Call first thing in main(). With a file config/gpu-probe.txt, this run and
 * the next ones measure how many render targets each set of hints allows; the
 * best set is then kept in config/gpu.txt. Returns whether this run does. */
bool vitaProbeSetup();

/* The measure itself, on the thread of the GL context. Starts the program
 * again and does not return, unless there is nothing to measure. */
void vitaProbeRun();

/* Copies boot.log lines to probe.log while measuring */
void vitaProbeLog(const char *line);

#endif /* __vita__ */

#endif /* MKXPZ_VITA_PROBE_H */
