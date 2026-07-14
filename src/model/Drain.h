// Drain-style online log template mining (roadmap #4): groups messages that
// share a printf-style template, tolerating parameters the digit-masking of
// Signature.h alone can't catch (barcodes, paths, changing words).
//
// The classic Drain fixed-depth parse tree, STL-only and streaming-friendly
// (feed() one message at a time — follow-tail just keeps feeding):
//   token count -> first kPrefixDepth masked tokens -> leaf clusters,
// where an incoming message joins the leaf cluster whose template matches the
// most token positions (>= kSimThreshold), and positions that differ become
// "<*>" wildcards in the template. Tokens carrying digits are pre-masked via
// SigTokenIsVariable, so most parameters never split a cluster in the first
// place; a crowded prefix level falls back to a "<*>" branch so high-variety
// leading tokens (e.g. a barcode first word) can't blow up the tree.
//
// Cluster ids are stable for the lifetime of the instance (they index
// clusters()), so callers may keep per-line cluster ids across feeds.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace lv {

class Drain {
 public:
    struct Cluster {
        std::vector<std::string> tokens;  // template; "<*>" marks a wildcard
        uint32_t count = 0;               // messages fed into this cluster
    };

    // Classify one message; returns the (possibly new) cluster id.
    int32_t feed(std::string_view msg);

    const std::vector<Cluster>& clusters() const { return clusters_; }
    std::string templateText(int32_t id) const;  // tokens joined with single spaces
    void clear();

 private:
    // A parse-tree node: internal levels key children by a masked token; the
    // level below kPrefixDepth holds the leaf's cluster ids instead.
    struct Node {
        std::map<std::string, Node, std::less<>> kids;
        std::vector<int32_t> leaf;
    };

    static constexpr double kSimThreshold = 0.5;  // min matching-token share to join
    static constexpr size_t kPrefixDepth = 2;     // tree depth below the token count
    static constexpr size_t kMaxChildren = 48;    // per level; overflow keys as "<*>"
    static constexpr size_t kMaxTokens = 120;     // similarity cost cap on huge lines

    std::map<size_t, Node> root_;  // token count -> subtree
    std::vector<Cluster> clusters_;
};

}  // namespace lv
