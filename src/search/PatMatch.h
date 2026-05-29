// Glob/wildcard pattern matching ported from the Pegasus DataStore Utilities.
//
// Pattern syntax:
//   *           zero or more of any character
//   ?           exactly one character
//   [a-z]       one char in a set (inclusive range)
//   [^a-z]      one char NOT in the set
//   [set|n-m]   n..m repetitions of a set char (also |n, |-n, |n-)
//   \c          literal c (escape)
// Returns matched length (non-zero) or 0. Throws std::logic_error on a
// malformed pattern (callers catch and treat as "no match").
#pragma once

#include <cstddef>

namespace lv {

// Does `str` match `p` from the start? `openend` allows a prefix match.
size_t patMatch(const char* str, const char* p, bool openend = false,
                bool caseSensitive = true);

// First position (1-based) at which `p` matches anywhere in `str`, else 0.
// Optionally reports the matched length.
size_t patPos(const char* str, const char* p, size_t* matchLen = nullptr);

}  // namespace lv
