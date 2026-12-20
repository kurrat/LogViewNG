#include "analysis/Operations.h"

#include <algorithm>
#include <cmath>
#include <regex>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#include "model/LogModel.h"
#include "model/Signature.h"
#include "model/TimeKey.h"

namespace lv {

namespace {

constexpr size_t kMaxTokens = 120;      // Drain's cap: template positions align up to here
constexpr size_t kMaxKeyWords = 6;
constexpr size_t kMaxTypes = 60;
constexpr size_t kMatchWindow = 16;     // open starts compared for a shared variable token

enum class Role : uint8_t { None, Start, End };

// Verb vocabularies (normalized: lowercase, markup and edge punctuation stripped).
const std::unordered_set<std::string_view>& StartWords() {
    static const std::unordered_set<std::string_view> s = {
        "start", "started", "starting", "starts", "begin", "begins", "beginning", "began",
        "sending", "send", "init", "initializing", "initialising", "entering", "enter",
        "executing", "launching", "launch", "opening", "calling", "requesting", "loading",
        "unloading", "invoking", "invoke"};
    return s;
}
const std::unordered_set<std::string_view>& EndWords() {
    static const std::unordered_set<std::string_view> s = {
        "finished", "finish", "finishing", "completed", "complete", "completes", "done", "end",
        "ended", "ending", "ends", "result", "results", "response", "reply", "replied",
        "returned", "stopped", "exiting", "exited", "leaving", "succeeded", "failed", "passed",
        "terminated", "closed", "concluded", "took"};
    return s;
}
const std::unordered_set<std::string_view>& FailWords() {
    static const std::unordered_set<std::string_view> s = {
        "failed", "fail", "failure", "nok", "error", "aborted"};
    return s;
}

// "<debug>Sending" -> "sending", "command:" -> "command", "'X'" -> "x".
std::string NormWord(std::string_view tok) {
    std::string w;
    w.reserve(tok.size());
    for (size_t i = 0; i < tok.size(); ++i) {
        if (tok[i] == '<') {  // drop markup tags like <debug>, <clear>, <ok>
            size_t gt = tok.find('>', i);
            if (gt != std::string_view::npos) { i = gt; continue; }
        }
        char c = tok[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        w.push_back(c);
    }
    auto alnum = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (unsigned char)c >= 0x80 || c == '_';
    };
    size_t b = 0, e = w.size();
    while (b < e && !alnum(w[b])) ++b;
    while (e > b && !alnum(w[e - 1])) --e;
    return w.substr(b, e - b);
}

// Display form of a raw token: markup removed, case kept.
std::string DisplayWord(std::string_view tok) {
    std::string w;
    for (size_t i = 0; i < tok.size(); ++i) {
        if (tok[i] == '<') {
            size_t gt = tok.find('>', i);
            if (gt != std::string_view::npos) { i = gt; continue; }
        }
        w.push_back(tok[i]);
    }
    return w;
}

void SplitRaw(std::string_view msg, std::vector<std::string_view>& out) {
    out.clear();
    size_t i = 0, n = msg.size();
    while (i < n && out.size() < kMaxTokens) {
        while (i < n && (msg[i] == ' ' || msg[i] == '\t')) ++i;
        if (i >= n) break;
        size_t s = i;
        while (i < n && msg[i] != ' ' && msg[i] != '\t') ++i;
        out.push_back(msg.substr(s, i - s));
    }
}

bool IsWild(const std::string& t) { return t == kSigWildcard; }

// A line's role + key, from its template tokens and (for verbs Drain turned
// into <*>) its own raw tokens.
struct LineRole {
    Role role = Role::None;
    std::string key;    // normalized key words
    std::string label;  // display: leading literal words incl. the verbs
};

LineRole Classify(const std::vector<std::string>& tpl, const std::vector<std::string_view>& raw) {
    LineRole r;
    const bool aligned = raw.size() == tpl.size();
    std::vector<uint8_t> verb(tpl.size(), 0);  // 1 start, 2 end
    bool anyStart = false, anyEnd = false;
    for (size_t i = 0; i < tpl.size(); ++i) {
        std::string w;
        if (!IsWild(tpl[i])) w = NormWord(tpl[i]);
        else if (aligned && !SigTokenIsVariable(raw[i])) w = NormWord(raw[i]);
        else continue;
        if (w.empty()) continue;
        if (EndWords().count(w)) { verb[i] = 2; anyEnd = true; }
        else if (StartWords().count(w)) { verb[i] = 1; anyStart = true; }
    }
    if (!anyStart && !anyEnd) return r;
    r.role = anyEnd ? Role::End : Role::Start;
    size_t words = 0;
    bool started = false;
    size_t i = 0;
    for (; i < tpl.size() && words < kMaxKeyWords; ++i) {
        if (verb[i]) {
            std::string_view src = IsWild(tpl[i]) ? raw[i] : std::string_view(tpl[i]);
            if (!r.label.empty()) r.label += ' ';
            r.label += DisplayWord(src);
            continue;
        }
        if (IsWild(tpl[i])) {
            if (!started) continue;  // skip leading variable tokens (timestamps, counters)
            break;
        }
        std::string w = NormWord(tpl[i]);
        if (w.empty()) continue;
        started = true;
        if (!r.key.empty()) r.key += ' ';
        r.key += w;
        ++words;
        if (!r.label.empty()) r.label += ' ';
        r.label += DisplayWord(tpl[i]);
    }
    // Verbs past the key ("lambda thread <*> started") still belong in the label.
    for (; i < tpl.size(); ++i) {
        if (!verb[i]) continue;
        std::string_view src = IsWild(tpl[i]) ? raw[i] : std::string_view(tpl[i]);
        if (!r.label.empty()) r.label += ' ';
        r.label += DisplayWord(src);
    }
    // A key must carry at least one letter, or unrelated lines would pair.
    bool letter = false;
    for (char c : r.key) letter |= (c >= 'a' && c <= 'z');
    if (!letter) r.role = Role::None;
    return r;
}

int64_t Percentile(std::vector<int64_t> v, double q) {
    if (v.empty()) return -1;
    size_t k = (size_t)std::min<double>((double)v.size() - 1, std::floor(q * (double)(v.size() - 1) + 0.5));
    std::nth_element(v.begin(), v.begin() + (ptrdiff_t)k, v.end());
    return v[k];
}

void FinishStats(OpType& t) {
    std::vector<int64_t> ms;
    t.failed = t.unfinished = t.withErrors = 0;
    for (const OpSpan& s : t.spans) {
        if (s.ms >= 0) ms.push_back(s.ms);
        t.failed += s.failed;
        t.unfinished += s.unfinished;
        t.withErrors += s.errorsInside > 0;
    }
    t.medianMs = Percentile(ms, 0.5);
    t.p95Ms = Percentile(ms, 0.95);
    t.maxMs = ms.empty() ? -1 : *std::max_element(ms.begin(), ms.end());
}

// Error lines (severity 2) per thread, as sorted input indices, so "errors on
// the start's thread inside the span" is two binary searches.
struct ErrorIndex {
    std::unordered_map<uint32_t, std::vector<uint32_t>> byThread;
    uint32_t count(uint32_t thread, size_t from, size_t to) const {  // (from, to) exclusive
        auto it = byThread.find(thread);
        if (it == byThread.end() || to <= from + 1) return 0;
        const auto& v = it->second;
        auto a = std::upper_bound(v.begin(), v.end(), (uint32_t)from);
        auto b = std::lower_bound(v.begin(), v.end(), (uint32_t)to);
        return b > a ? (uint32_t)(b - a) : 0;
    }
};

}  // namespace

OpsResult DetectOperations(const LogModel& m, const AnomalyInput& in,
                           const std::function<const std::vector<std::string>*(int32_t)>& templateTokens) {
    OpsResult res;
    const size_t n = in.line.size();
    res.analyzed = n;
    if (!n) return res;
    auto threadOf = [&](size_t i) -> uint32_t { return i < in.thread.size() ? in.thread[i] : 0; };
    auto sevOf = [&](size_t i) -> uint8_t { return i < in.severity.size() ? in.severity[i] : 0; };
    auto keyOf = [&](size_t i) -> uint64_t {
        return PlausibleTsKey(in.tsKey[i]) ? in.tsKey[i] : 0;
    };
    auto spanMs = [&](size_t a, size_t b) -> int64_t {
        uint64_t ka = keyOf(a), kb = keyOf(b);
        if (!ka || !kb) return -1;
        int64_t d = TsSpanMs(ka, kb);
        return d >= 0 ? d : -1;
    };

    ErrorIndex errs;
    for (size_t i = 0; i < n; ++i)
        if (sevOf(i) >= 2) errs.byThread[threadOf(i)].push_back((uint32_t)i);

    // ---- recognizer: Pegasus unit tests ----------------------------------------
    {
        static const std::regex kTest(
            R"(testing <clear>(\S+) \((\d+)\) ?(.*?) <(ok|nok)>(passed|failed))");
        OpType t;
        t.source = OpType::Source::UnitTest;
        t.label = "Unit tests";
        std::unordered_map<uint32_t, size_t> lastResult;  // thread -> input index
        std::smatch sm;
        std::string msg;
        for (size_t i = 0; i < n; ++i) {
            std::string_view raw = m.msg(m.line(in.line[i]));
            if (raw.find("testing <clear>") == std::string_view::npos) continue;
            msg.assign(raw);
            if (!std::regex_search(msg, sm, kTest)) continue;
            OpSpan s;
            const uint32_t th = threadOf(i);
            auto it = lastResult.find(th);
            size_t from = it != lastResult.end() ? it->second : i;
            s.startLine = in.line[from];
            s.endLine = in.line[i];
            s.startKey = keyOf(from);
            s.endKey = keyOf(i);
            s.ms = from != i ? spanMs(from, i) : -1;
            s.failed = sm[4].str() == "nok";
            s.thread = th;
            s.errorsInside = errs.count(th, from, i);
            s.name = sm[1].str() + " (" + sm[2].str() + ") " + sm[3].str();
            if (t.startCluster < 0 && (size_t)i < in.cluster.size()) t.startCluster = in.cluster[i];
            t.spans.push_back(std::move(s));
            lastResult[th] = i;
        }
        if (!t.spans.empty()) {
            FinishStats(t);
            res.types.push_back(std::move(t));
        }
    }

    // ---- auto-detected start/end spans ------------------------------------------
    // Per-cluster cache: templates with a literal verb classify once; others
    // only need their wildcard positions checked line by line.
    struct ClusterInfo {
        bool init = false;
        bool hasVerbLiteral = false;
        bool hasWild = false;
        bool candidate = false;  // could produce a role at all
        LineRole fixed;
    };
    std::vector<ClusterInfo> ci(in.clusterCount);
    struct Ev { uint32_t idx; Role role; };
    struct KeyAcc {
        std::vector<Ev> ev;
        uint32_t starts = 0, ends = 0;
        std::string startLabel, endLabel;
        int32_t startCluster = -1;
    };
    std::unordered_map<std::string, KeyAcc> keys;
    std::vector<std::string_view> raw;
    static const std::vector<std::string_view> kNoRaw;

    for (size_t i = 0; i < n; ++i) {
        int32_t c = i < in.cluster.size() ? in.cluster[i] : -1;
        if (c < 0 || (size_t)c >= ci.size()) continue;
        ClusterInfo& info = ci[(size_t)c];
        const std::vector<std::string>* tpl = templateTokens ? templateTokens(c) : nullptr;
        if (!tpl) continue;
        if (!info.init) {
            info.init = true;
            for (const std::string& t : *tpl) {
                if (IsWild(t)) { info.hasWild = true; continue; }
                std::string w = NormWord(t);
                if (StartWords().count(w) || EndWords().count(w)) info.hasVerbLiteral = true;
            }
            info.candidate = info.hasVerbLiteral || info.hasWild;
            if (info.hasVerbLiteral && !info.hasWild) info.fixed = Classify(*tpl, kNoRaw);
        }
        if (!info.candidate) continue;
        LineRole lr;
        if (info.hasVerbLiteral && !info.hasWild) {
            lr = info.fixed;
        } else {
            SplitRaw(m.msg(m.line(in.line[i])), raw);
            lr = Classify(*tpl, raw);
        }
        if (lr.role == Role::None) continue;
        KeyAcc& k = keys[lr.key];
        k.ev.push_back({(uint32_t)i, lr.role});
        if (lr.role == Role::Start) {
            if (!k.starts++) { k.startLabel = lr.label; k.startCluster = c; }
        } else {
            if (!k.ends++) k.endLabel = lr.label;
        }
    }

    // Variable tokens of a line (raw tokens at its template's wildcard
    // positions), for matching an end to the right open start.
    std::unordered_map<uint32_t, std::vector<std::string>> varCache;
    auto varTokens = [&](uint32_t i) -> const std::vector<std::string>& {
        auto it = varCache.find(i);
        if (it != varCache.end()) return it->second;
        std::vector<std::string>& out = varCache[i];
        int32_t c = in.cluster[i];
        const std::vector<std::string>* tpl = templateTokens ? templateTokens(c) : nullptr;
        SplitRaw(m.msg(m.line(in.line[i])), raw);
        if (tpl && tpl->size() == raw.size())
            for (size_t p = 0; p < raw.size(); ++p)
                if (IsWild((*tpl)[p]) && raw[p].size() >= 2) {
                    std::string w = NormWord(raw[p]);
                    if (w.size() >= 2 && !StartWords().count(w) && !EndWords().count(w))
                        out.push_back(std::move(w));
                }
        return out;
    };
    auto shared = [&](uint32_t a, uint32_t b) {
        const auto& va = varTokens(a);
        const auto& vb = varTokens(b);
        int s = 0;
        for (const auto& x : va)
            for (const auto& y : vb)
                if (x == y) { ++s; break; }
        return s;
    };

    struct Pairing {
        std::vector<std::pair<uint32_t, uint32_t>> pairs;  // (start idx, end idx)
        std::vector<uint32_t> open;                         // starts left open
    };
    auto pairUp = [&](const KeyAcc& k, bool perThread) {
        Pairing p;
        std::unordered_map<uint32_t, std::vector<uint32_t>> open;
        for (const Ev& e : k.ev) {
            uint32_t th = perThread ? threadOf(e.idx) : 0;
            auto& st = open[th];
            if (e.role == Role::Start) { st.push_back(e.idx); continue; }
            if (st.empty()) continue;  // orphan end
            size_t pick = perThread ? st.size() - 1 : 0;  // innermost / oldest
            if (st.size() > 1) {
                int best = 0;
                size_t lo = st.size() > kMatchWindow ? st.size() - kMatchWindow : 0;
                for (size_t j = st.size(); j-- > lo;) {
                    int s = shared(st[j], e.idx);
                    if (s > best) { best = s; pick = j; }
                }
            }
            p.pairs.emplace_back(st[pick], e.idx);
            st.erase(st.begin() + (ptrdiff_t)pick);
        }
        for (auto& kv : open)
            for (uint32_t s : kv.second) p.open.push_back(s);
        std::sort(p.open.begin(), p.open.end());
        return p;
    };
    auto accepted = [](const Pairing& p, const KeyAcc& k) {
        size_t paired = p.pairs.size();
        return paired >= 2 && paired * 2 >= std::max(k.starts, k.ends);
    };

    std::vector<OpType> autos;
    for (auto& [key, k] : keys) {
        if (k.starts < 2 || k.ends < 2) continue;
        bool cross = false;
        Pairing p = pairUp(k, true);
        if (!accepted(p, k)) {
            p = pairUp(k, false);
            if (!accepted(p, k)) continue;
            cross = true;
        }
        OpType t;
        t.source = OpType::Source::Auto;
        t.key = key;
        t.label = k.startLabel + " \xE2\x86\x92 " + k.endLabel;  // →
        t.startCluster = k.startCluster;
        t.crossThread = cross;
        for (auto [si, ei] : p.pairs) {
            OpSpan s;
            s.startLine = in.line[si];
            s.endLine = in.line[ei];
            s.startKey = keyOf(si);
            s.endKey = keyOf(ei);
            s.ms = spanMs(si, ei);
            s.thread = threadOf(si);
            s.errorsInside = errs.count(s.thread, si, ei);
            s.failed = sevOf(ei) >= 2;
            if (!s.failed) {
                SplitRaw(m.msg(m.line(in.line[ei])), raw);
                for (std::string_view r : raw)
                    if (FailWords().count(NormWord(r))) { s.failed = true; break; }
            }
            t.spans.push_back(std::move(s));
        }
        for (uint32_t si : p.open) {
            OpSpan s;
            s.startLine = s.endLine = in.line[si];
            s.startKey = keyOf(si);
            s.unfinished = true;
            s.thread = threadOf(si);
            s.errorsInside = errs.count(s.thread, si, n);
            t.spans.push_back(std::move(s));
        }
        // Chronological by start.
        std::stable_sort(t.spans.begin(), t.spans.end(), [&](const OpSpan& a, const OpSpan& b) {
            if (a.startKey != b.startKey) return a.startKey < b.startKey;
            return a.startLine < b.startLine;
        });
        FinishStats(t);
        autos.push_back(std::move(t));
    }
    std::stable_sort(autos.begin(), autos.end(), [](const OpType& a, const OpType& b) {
        uint32_t fa = a.failed + a.unfinished, fb = b.failed + b.unfinished;
        if ((fa > 0) != (fb > 0)) return fa > 0;
        if (a.spans.size() != b.spans.size()) return a.spans.size() > b.spans.size();
        return a.label < b.label;
    });
    if (autos.size() > kMaxTypes) autos.resize(kMaxTypes);
    for (auto& t : autos) res.types.push_back(std::move(t));
    return res;
}

std::vector<AnomalyFinding> SlowSpanFindings(const OpsResult& ops, uint64_t lastKey) {
    std::vector<AnomalyFinding> out;
    for (const OpType& t : ops.types) {
        size_t timed = 0, finished = 0;
        for (const OpSpan& s : t.spans) {
            timed += s.ms >= 0;
            finished += !s.unfinished;
        }
        std::vector<AnomalyFinding> mine;
        if (timed >= 8 && t.medianMs >= 0) {
            const int64_t med = std::max<int64_t>(t.medianMs, 1);
            const int64_t floor = std::max<int64_t>(1000, 10 * med);
            for (const OpSpan& s : t.spans) {
                if (s.ms < floor) continue;
                AnomalyFinding f;
                f.kind = AnomalyFinding::Kind::SlowSpan;
                f.cluster = t.startCluster;
                // Unit tests anchor on the result line (the span's start is just
                // the previous test's result); others on where the operation began.
                const bool atEnd = t.source == OpType::Source::UnitTest;
                f.line = atEnd ? s.endLine : s.startLine;
                f.count = (uint32_t)timed;
                f.gapMs = (uint64_t)s.ms;
                f.typicalMs = (uint64_t)t.medianMs;
                f.atKey = atEnd ? s.endKey : s.startKey;
                f.thread = s.thread;
                f.label = s.name.empty() ? t.label : t.label + ": " + s.name;
                f.score = std::log10(1.0 + (double)s.ms / (double)med);
                mine.push_back(std::move(f));
            }
        }
        if (finished >= 5 && finished * 10 >= t.spans.size() * 9) {
            for (const OpSpan& s : t.spans) {
                if (!s.unfinished) continue;
                AnomalyFinding f;
                f.kind = AnomalyFinding::Kind::SlowSpan;
                f.cluster = t.startCluster;
                f.line = s.startLine;
                f.count = (uint32_t)finished;
                f.toEnd = true;
                f.gapMs = (s.startKey && lastKey) ? (uint64_t)std::max<int64_t>(0, TsSpanMs(s.startKey, lastKey)) : 0;
                f.typicalMs = t.medianMs >= 0 ? (uint64_t)t.medianMs : 0;
                f.atKey = s.startKey;
                f.thread = s.thread;
                f.label = t.label;
                f.score = 1.2;
                mine.push_back(std::move(f));
            }
        }
        std::stable_sort(mine.begin(), mine.end(),
                         [](const AnomalyFinding& a, const AnomalyFinding& b) { return a.score > b.score; });
        if (mine.size() > 3) mine.resize(3);
        for (auto& f : mine) out.push_back(std::move(f));
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const AnomalyFinding& a, const AnomalyFinding& b) { return a.score > b.score; });
    if (out.size() > 10) out.resize(10);
    return out;
}

void MergeFindings(std::vector<AnomalyFinding>& findings, std::vector<AnomalyFinding> more) {
    for (auto& f : more) findings.push_back(std::move(f));
    std::stable_sort(findings.begin(), findings.end(),
                     [](const AnomalyFinding& a, const AnomalyFinding& b) { return a.score > b.score; });
}

}  // namespace lv
