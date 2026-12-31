//
//  encoding.h
//  mkxp-z
//
//  Created by ゾロアーク on 6/22/21.
//

#ifndef encoding_h
#define encoding_h

#include <string>
#include <string.h>

#include "util/encoding.h"
#include <iconv.h>
#include <uchardet.h>
#include <errno.h>
#include <stdint.h>
#ifdef __vita__
#include <SDL_stdinc.h>
#endif

namespace Encoding {

static std::string getCharset(std::string &str) {
    uchardet_t ud = uchardet_new();
    uchardet_handle_data(ud, str.c_str(), str.length());
    uchardet_data_end(ud);
    
    std::string ret(uchardet_get_charset(ud));
    uchardet_delete(ud);
    
    if (ret.empty())
        throw Exception(Exception::MKXPError, "Could not detect string encoding", str.c_str());
    return ret;
}

/* Strict check: no overlong forms, surrogates or stray bytes. */
static bool isValidUTF8(const std::string &str) {
    const unsigned char *s = reinterpret_cast<const unsigned char *>(str.data());
    const unsigned char *end = s + str.size();
    
    while (s < end) {
        int extra;
        uint32_t cp;
        
        if (*s < 0x80) { ++s; continue; }
        else if ((*s & 0xE0) == 0xC0) { extra = 1; cp = *s & 0x1F; }
        else if ((*s & 0xF0) == 0xE0) { extra = 2; cp = *s & 0x0F; }
        else if ((*s & 0xF8) == 0xF0) { extra = 3; cp = *s & 0x07; }
        else return false;
        
        if (end - s <= extra)
            return false;
        for (int i = 1; i <= extra; ++i) {
            if ((s[i] & 0xC0) != 0x80)
                return false;
            cp = (cp << 6) | (s[i] & 0x3F);
        }
        
        static const uint32_t min[] = { 0, 0x80, 0x800, 0x10000 };
        if (cp < min[extra] || cp > 0x10FFFF || (cp >= 0xD800 && cp < 0xE000))
            return false;
        s += extra + 1;
    }
    return true;
}

#ifdef __vita__
/* newlib's iconv carries no conversion table on the Vita: every
 * iconv_open fails. SDL converts the Unicode family by itself, and what
 * remains for Western games is Windows-1252, a superset of Latin-1. */
static bool convertWithoutIconv(const std::string &str, const char *charset, std::string &out) {
    if (!strncmp(charset, "UTF-", 4)) {
        char *utf8 = SDL_iconv_string("UTF-8", charset, str.data(), str.size());
        if (!utf8)
            return false;
        out = utf8;
        SDL_free(utf8);
        return true;
    }
    
    if (strcmp(charset, "WINDOWS-1252") && strncmp(charset, "ISO-8859-1", 10))
        return false;
    
    static const uint16_t high[32] = {
        0x20AC, 0x81, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8D, 0x017D, 0x8F,
        0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D, 0x017E, 0x0178
    };
    out.clear();
    for (unsigned char c : str) {
        const uint16_t cp = (c >= 0x80 && c < 0xA0) ? high[c - 0x80] : c;
        if (cp < 0x80) {
            out += (char)cp;
        } else if (cp < 0x800) {
            out += (char)(0xC0 | (cp >> 6));
            out += (char)(0x80 | (cp & 0x3F));
        } else {
            out += (char)(0xE0 | (cp >> 12));
            out += (char)(0x80 | ((cp >> 6) & 0x3F));
            out += (char)(0x80 | (cp & 0x3F));
        }
    }
    return true;
}
#endif

static std::string convertString(std::string &str, const char *charset) {
    // Conversion doesn't need to happen if it's already UTF-8
    if (!strcmp(charset, "UTF-8") || !strcmp(charset, "ASCII")) {
        return std::string(str);
    }
    
#ifdef __vita__
    {
        std::string converted;
        if (convertWithoutIconv(str, charset, converted))
            return converted;
        throw Exception(Exception::MKXPError, "Unable to convert string (Guessed encoding: %s)", charset);
    }
#endif
    
    iconv_t cd = iconv_open("UTF-8", charset);
    
    size_t inLen = str.size();
    size_t outLen = inLen * 4;
    std::string buf(outLen, '\0');
    char *inPtr = const_cast<char*>(str.c_str());
    char *outPtr = const_cast<char*>(buf.c_str());
    
    errno = 0;
    size_t result = iconv(cd, &inPtr, &inLen, &outPtr, &outLen);
    
    iconv_close(cd);
    
    if (result != (size_t)-1 && errno == 0)
    {
        buf.resize(buf.size()-outLen);
    }
    else {
        throw Exception(Exception::MKXPError, "Unable to convert string (Guessed encoding: %s)", charset);
    }
    
    return buf;
}

static std::string convertString(std::string &str) {
    // The detector guesses, and a mostly ASCII text with a few accents is
    // often taken for something else. Valid UTF-8 needs no guess.
    if (isValidUTF8(str))
        return str;
    
    return convertString(str, getCharset(str).c_str());
}
}

#endif /* encoding_h */
