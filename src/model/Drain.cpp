#include "model/Drain.h"

#include "model/Signature.h"

namespace lv {

namespace {

// Split on space/tab runs, masking digit-bearing tokens to the wildcard (the
// same rule Signature.h uses for the condense fold), capped at kMaxTokens.
void Tokenize(std::string_view msg, size_t maxTokens, std::vector<std::string_view>& out) {
    out.clear();
    size_t i = 0, n = msg.size();
    while (i < n && out.size() < maxTokens) {
        while (i < n && (msg[i] == ' ' || msg[i] == '\t')) ++i;
        if (i >= n) break;
        size_t start = i;
        while (i < n && msg[i] != ' ' && msg[i] != '\t') ++i;
        std::string_view tok = msg.substr(start, i - start);
        out.push_back(SigTokenIsVariable(tok) ? kSigWildcard : tok);
    }
}

}  // namespace

int32_t Drain::feed(std::string_view msg) {
    std::vector<std::string_view> toks;
    Tokenize(msg, kMaxTokens, toks);

    // Descend: token count, then the leading masked tokens (a level with too
    // many distinct children shunts new keys into its "<*>" branch).
    Node* node = &root_[toks.size()];
    for (size_t d = 0; d < kPrefixDepth && d < toks.size(); ++d) {
        std::string_view key = toks[d];
        auto it = node->kids.find(key);
        if (it == node->kids.end()) {
            if (node->kids.size() >= kMaxChildren) key = kSigWildcard;
            it = node->kids.try_emplace(std::string(key)).first;
        }
        node = &it->second;
    }

    // Best-matching leaf cluster: highest share of position-equal tokens.
    // (Pre-masked parameters are "<*>" on both sides and match; a template
    // wildcard from an earlier merge does NOT match a literal token, which
    // guards against clusters drifting toward all-wildcards.)
    int32_t best = -1;
    size_t bestEq = 0;
    for (int32_t id : node->leaf) {
        const Cluster& c = clusters_[(size_t)id];
        size_t eq = 0;
        for (size_t i = 0; i < toks.size(); ++i)
            if (c.tokens[i] == toks[i]) ++eq;
        if (best < 0 || eq > bestEq) { best = id; bestEq = eq; }
    }
    if (best >= 0 && (toks.empty() || (double)bestEq / (double)toks.size() >= kSimThreshold)) {
        Cluster& c = clusters_[(size_t)best];
        for (size_t i = 0; i < toks.size(); ++i)
            if (c.tokens[i] != toks[i]) c.tokens[i] = std::string(kSigWildcard);
        ++c.count;
        return best;
    }

    // No fit: this message starts a new cluster in the leaf.
    int32_t id = (int32_t)clusters_.size();
    Cluster& c = clusters_.emplace_back();
    c.tokens.reserve(toks.size());
    for (std::string_view t : toks) c.tokens.emplace_back(t);
    c.count = 1;
    node->leaf.push_back(id);
    return id;
}

std::string Drain::templateText(int32_t id) const {
    std::string out;
    if (id < 0 || (size_t)id >= clusters_.size()) return out;
    const Cluster& c = clusters_[(size_t)id];
    for (const std::string& t : c.tokens) {
        if (!out.empty()) out.push_back(' ');
        out += t;
    }
    return out;
}

void Drain::clear() {
    root_.clear();
    clusters_.clear();
}

}  // namespace lv
