#include "search/PatMatch.h"

#include <stdexcept>

namespace lv {

namespace {
constexpr char NEGATE = '^';

inline char up(char c) { return (c >= 'a' && c <= 'z') ? char(c - 32) : c; }

inline const char* strEnd(const char* s) {
    while (*s) ++s;
    return s;
}

inline unsigned getInt(const char*& p) {
    unsigned v = 0;
    while (*p >= '0' && *p <= '9') { v = v * 10 + unsigned(*p - '0'); ++p; }
    return v;
}
}  // namespace

// Faithful port of Pegasus patmatch(). See PatMatch.h for the syntax.
size_t patMatch(const char* str, const char* p, bool openend, bool cs) {
    bool negate, match;
    char c;
    const char* strIn = str;
    const char* sstart;
    const char* send;
    const char* popt;
    const char* pmatch;
    const char* pmatch0;
    unsigned smin, smax, scount;

    while (*p) {
        if ((!*str) && (*p != '*') && (*p != '['))
            return 0;

        switch (c = *p++) {
            case '*':
                while (*p == '*') p++;
                if (!*p) return size_t(strEnd(str) - str) + 1;
                if ((*p != '?') && (*p != '[') && (*p != '\\'))
                    while (*str && (*p != *str)) str++;
                while (*str) {
                    size_t pm = patMatch(str, p, openend, cs);
                    if (pm) return size_t(str - strIn) + pm;
                    str++;
                }
                return 0;

            case '?':
                if (*str) break;
                return 0;

            case '[':
                if (*p != NEGATE) {
                    negate = false;
                } else {
                    negate = true;
                    p++;
                }
                scount = 0;
                sstart = p;
                popt = nullptr;
                while (*p && *p != ']' && *p != '|') p++;
                if (!*p) throw std::logic_error("closing ] not found");

                if (*p == '|') {
                    p++;
                    if (*p == '-') {
                        smin = 0;
                        p++;
                        if ((*p < '0') || (*p > '9')) return 0;
                        smax = getInt(p);
                    } else {
                        smin = getInt(p);
                        if (*p == '-') {
                            p++;
                            if (*p == ']') {
                                smax = 0xFFFFFFFF;
                            } else {
                                if ((*p < '0') || (*p > '9')) return 0;
                                smax = getInt(p);
                            }
                        } else {
                            smax = smin;
                        }
                    }
                    while (*p && *p != ']' && *p != '|') p++;
                    if (*p == '|') {
                        p++;
                        popt = p;
                        int brackets = 1;
                        while (*p) {
                            if (*p == '\\') {
                                p++;
                            } else {
                                if (*p == '[') brackets++;
                                if (*p == ']') brackets--;
                            }
                            if (brackets == 0) break;
                            p++;
                        }
                        if (*p != ']') throw std::logic_error("closing ] not found");
                    }
                    if (!*p++) throw std::logic_error("unexpected end of pattern");
                    send = p;
                } else {
                    smin = 1;
                    smax = 1;
                    send = ++p;
                }

                pmatch = nullptr;
                pmatch0 = nullptr;
                do {
                    if (scount >= smin) {
                        if (popt && (scount > 0))
                            throw std::runtime_error("optional pattern not implemented");
                        size_t pm = patMatch(str, send, openend, cs);
                        if (scount == 0)
                            pmatch0 = pm ? str + pm - 1 : nullptr;
                        else
                            pmatch = pm ? str + pm - 1 : nullptr;
                    }
                    match = false;
                    p = sstart;
                    while (!match && (c = *p++)) {
                        if (!*p) return 0;
                        char strChar = cs ? *str : up(*str);
                        char setc = cs ? c : up(c);
                        if (*p == '-') {
                            if (!*++p) return 0;
                            char hi = cs ? *p : up(*p);
                            if ((*p != ']') && (*p != '|')) {
                                if ((strChar == setc) || (strChar == hi) ||
                                    ((strChar > setc) && (strChar < hi)))
                                    match = true;
                            } else {
                                if (strChar >= setc) match = true;
                                break;
                            }
                        } else {
                            if (setc == strChar) match = true;
                            if ((*p != ']') && (*p != '|')) {
                                if ((cs ? *p : up(*p)) == strChar) match = true;
                            } else {
                                break;
                            }
                        }
                    }

                    if (negate == match) {
                        if (scount == 0)
                            return pmatch0 ? size_t(pmatch0 - strIn) : 0;
                        else
                            return pmatch ? size_t(pmatch - strIn) : 0;
                    }
                    scount++;
                    str++;
                } while (scount < smax);

                if (popt && (scount > 0))
                    return 0;

                str--;
                p = send;
                break;

            case '\\':
                if (*p) c = *p++;
                [[fallthrough]];
            default:
                if ((cs ? *str : up(*str)) != (cs ? c : up(c)))
                    return 0;
                break;
        }
        str++;
    }

    if (openend) return size_t(str - strIn) + 1;
    return *str ? 0 : size_t(str - strIn) + 1;
}

size_t patPos(const char* str, const char* p, size_t* matchLen) {
    const char* such = str;
    while (*such) {
        size_t found = patMatch(such, p, true);
        if (found) {
            if (matchLen) *matchLen = found;
            return size_t(such - str) + 1;
        }
        // A leading '*' already tried every suffix of `such`, so no later
        // start can match either — stop instead of rescanning (O(n²) per line).
        if (*p == '*') break;
        such++;
    }
    if (matchLen) *matchLen = 0;
    return 0;
}

}  // namespace lv
