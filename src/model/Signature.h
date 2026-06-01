// Message "signature" (template) extraction — the single source of truth for
// deciding when two log messages are "the same kind of message".
//
// A log line is a printf-style template plus variable parameters. The signature
// masks the variable tokens (anything carrying a digit: counters, ids, hex,
// GUIDs, durations, the @-coded ICP payloads) to "<*>" and keeps the literal
// words, so "GIO, send ICP command 86 4 RDI 28JHLGHJ@D" and
// "GIO, send ICP command 22 4 RDI 21MKIMCICC" both reduce to
// "GIO, send ICP command <*> <*> RDI <*>".
//
// Used by the canvas to fold runs of same-template lines (feature #9). It is also
// the intended foundation for later template mining (Top-N / Drain, roadmap #4),
// so keep it pure and dependency-free.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace lv {

inline constexpr std::string_view kSigWildcard = "<*>";

// True for the run-of-non-space tokens we treat as variable: a token is variable
// if any of its characters is an ASCII digit. Pure-alpha/punctuation words
// ("GIO,", "send", "RDI") are kept literally.
inline bool SigTokenIsVariable(std::string_view tok) {
    for (char c : tok)
        if (c >= '0' && c <= '9') return true;
    return false;
}

// Build the masked template text (for display in the fold summary row).
inline std::string MsgSignatureText(std::string_view msg) {
    std::string out;
    out.reserve(msg.size());
    size_t i = 0, n = msg.size();
    while (i < n) {
        // Copy a run of whitespace verbatim (preserves word spacing).
        if (msg[i] == ' ' || msg[i] == '\t') {
            out.push_back(msg[i]);
            ++i;
            continue;
        }
        size_t start = i;
        while (i < n && msg[i] != ' ' && msg[i] != '\t') ++i;
        std::string_view tok = msg.substr(start, i - start);
        if (SigTokenIsVariable(tok))
            out.append(kSigWildcard);
        else
            out.append(tok);
    }
    return out;
}

// 64-bit FNV-1a hash of the masked template — cheap equality key for grouping.
// Computed without materializing the template string.
inline uint64_t MsgSignatureHash(std::string_view msg) {
    constexpr uint64_t kOffset = 1469598103934665603ull;
    constexpr uint64_t kPrime = 1099511628211ull;
    uint64_t h = kOffset;
    auto mix = [&](char c) { h ^= (uint8_t)c; h *= kPrime; };

    size_t i = 0, n = msg.size();
    while (i < n) {
        if (msg[i] == ' ' || msg[i] == '\t') {
            mix(msg[i]);
            ++i;
            continue;
        }
        size_t start = i;
        while (i < n && msg[i] != ' ' && msg[i] != '\t') ++i;
        std::string_view tok = msg.substr(start, i - start);
        if (SigTokenIsVariable(tok))
            for (char c : kSigWildcard) mix(c);
        else
            for (char c : tok) mix(c);
    }
    return h;
}

}  // namespace lv
