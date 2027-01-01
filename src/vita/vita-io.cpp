/*
** vita-io.cpp
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
*/

#ifdef __vita__

#include "vita-io.h"
#include "vita-cost.h"

#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

#include <algorithm>
#include <mutex>
#include <unordered_map>
#include <vector>

#include <stdint.h>
#include <string.h>

extern "C" {
int __real_sceIoGetstat(const char *path, SceIoStat *stat);
SceUID __real_sceIoOpen(const char *path, int flags, SceMode mode);
SceSSize __real_sceIoRead(SceUID file, void *data, SceSize size);
int __real_sceIoMkdir(const char *path, SceMode mode);
int __real_sceIoRename(const char *from, const char *to);
}

static const int NOT_FOUND = 0x80010002;

/* Everything in the game's folder, as hashes of the lower case path in it */
static std::vector<uint64_t> names;
static std::string root;
static volatile bool ready = false;

/* Files that were looked up; they do not change. */
static std::mutex statsLock;
static std::unordered_map<uint64_t, SceIoStat> stats;

/* "ux0:/a" and "ux0:a" are the same. */
static std::string plain(const char *path) {
    std::string result(path);
    const size_t colon = result.find(':');
    if (colon != std::string::npos)
        while (result.size() > colon + 1 && result[colon + 1] == '/')
            result.erase(colon + 1, 1);
    while (!result.empty() && result[result.size() - 1] == '/')
        result.erase(result.size() - 1);
    return result;
}

static uint64_t hash(const char *name) {
    uint64_t h = 14695981039346656037ull;
    for (; *name; ++name) {
        unsigned char c = *name;
        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
        h = (h ^ c) * 1099511628211ull;
    }
    return h;
}

/* Whether the list can tell if this exists: the folders the game only reads,
 * and the archive it does not have. Names with accents are left to the
 * system, which has its own rules for their case. */
static bool covered(const char *name) {
    for (const char *c = name; *c; ++c)
        if ((unsigned char)*c >= 128 || *c == '\\' || (*c == '/' && (c[1] == '/' || c[1] == '.')))
            return false;
    if (!strncasecmp(name, "Graphics/", 9) || !strncasecmp(name, "Audio/", 6))
        return true;
    const char *dot = strrchr(name, '.');
    return !strchr(name, '/') && dot && (!strcasecmp(dot, ".rgssad") || !strcasecmp(dot, ".rgss2a") || !strcasecmp(dot, ".rgss3a"));
}

/* The path in the game's folder when the list covers it, or nothing */
static bool inList(const char *path, uint64_t &key) {
    if (!ready || !path)
        return false;
    const std::string full = plain(path);
    if (full.size() <= root.size() + 1 || full.compare(0, root.size(), root) || full[root.size()] != '/')
        return false;
    const char *name = full.c_str() + root.size() + 1;
    while (name[0] == '.' && name[1] == '/')
        name += 2;
    if (!covered(name))
        return false;
    key = hash(name);
    return true;
}

/* A game that writes there after all */
static void changed(const char *path) {
    uint64_t key;
    if (inList(path, key))
        ready = false;
}

void vitaFilesBegin(const std::string &folder) {
    ready = false;
    names.clear();
    root = plain(folder.c_str());
}

void vitaFilesAdd(const std::string &name) { names.push_back(hash(name.c_str())); }

void vitaFilesEnd() {
    std::sort(names.begin(), names.end());
    std::lock_guard<std::mutex> lock(statsLock);
    stats.clear();
    ready = !names.empty();
}

uint64_t vitaPictureKey(const char *name) {
    while (name[0] == '.' && name[1] == '/')
        name += 2;
    return ready && !strncasecmp(name, "Graphics/", 9) ? hash(name) : 0;
}

extern "C" int __wrap_sceIoGetstat(const char *path, SceIoStat *stat) {
    uint64_t key;
    if (!inList(path, key)) {
        VitaCost cost(VitaCost::STAT);
        return __real_sceIoGetstat(path, stat);
    }
    if (!std::binary_search(names.begin(), names.end(), key))
        return NOT_FOUND;
    {
        std::lock_guard<std::mutex> lock(statsLock);
        const auto it = stats.find(key);
        if (it != stats.end()) {
            *stat = it->second;
            return 0;
        }
    }
    int result;
    {
        VitaCost cost(VitaCost::STAT);
        result = __real_sceIoGetstat(path, stat);
    }
    if (result >= 0) {
        std::lock_guard<std::mutex> lock(statsLock);
        if (stats.size() >= 2000)
            stats.clear();
        stats[key] = *stat;
    }
    return result;
}

extern "C" SceUID __wrap_sceIoOpen(const char *path, int flags, SceMode mode) {
    uint64_t key;
    if (flags & (SCE_O_CREAT | SCE_O_WRONLY))
        changed(path);
    else if (inList(path, key) && !std::binary_search(names.begin(), names.end(), key))
        return NOT_FOUND;
    VitaCost cost(VitaCost::OPEN);
    return __real_sceIoOpen(path, flags, mode);
}

extern "C" SceSSize __wrap_sceIoRead(SceUID file, void *data, SceSize size) {
    VitaCost cost(VitaCost::READ);
    const SceSSize result = __real_sceIoRead(file, data, size);
    if (result > 0)
        cost.amount(result);
    return result;
}

extern "C" int __wrap_sceIoMkdir(const char *path, SceMode mode) {
    changed(path);
    return __real_sceIoMkdir(path, mode);
}

extern "C" int __wrap_sceIoRename(const char *from, const char *to) {
    changed(from);
    changed(to);
    return __real_sceIoRename(from, to);
}

#endif /* __vita__ */
