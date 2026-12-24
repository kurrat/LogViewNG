// The tokenizer, the glob matcher and the search engine.
#include "doctest/doctest.h"

#include <atomic>
#include <string>
#include <vector>

#include "helpers.h"
#include "parse/Tokenizer.h"
#include "search/PatMatch.h"
#include "search/Search.h"

using namespace lv;

namespace {
std::string Plain(const std::vector<Run>& runs) {
    std::string s;
    for (const Run& r : runs) s += r.text;
    return s;
}
}  // namespace

TEST_CASE("tokenizer: text without tags is one plain run") {
    StyleTable styles;
    std::vector<Run> runs;
    std::vector<std::string> used;
    Tokenizer(styles).tokenize("Pump started", runs, &used);
    REQUIRE(runs.size() == 1);
    CHECK(runs[0].text == "Pump started");
    CHECK_FALSE(runs[0].fg.set);
    CHECK(runs[0].flags == 0);
    CHECK(used.empty());
}

TEST_CASE("tokenizer: named styles colour the text and are reported") {
    StyleTable styles;
    std::vector<Run> runs;
    std::vector<std::string> used;
    Tokenizer(styles).tokenize("Runtime engine <mark>Demo 1.0<clear> started", runs, &used);
    CHECK(Plain(runs) == "Runtime engine Demo 1.0 started");
    // Every named tag is reported, <clear> too.
    CHECK(used == std::vector<std::string>{"MARK", "CLEAR"});
    REQUIRE(runs.size() == 3);
    CHECK(runs[0].text == "Runtime engine ");
    CHECK(runs[1].text == "Demo 1.0");
    CHECK(runs[2].text == " started");
    // <clear> ends the style: the last run looks like the first again.
    CHECK(runs[2].fg == runs[0].fg);
    CHECK(runs[2].bg == runs[0].bg);
    CHECK(runs[2].flags == runs[0].flags);
}

TEST_CASE("tokenizer: colour and style tags") {
    StyleTable styles;
    std::vector<Run> runs;
    Tokenizer(styles).tokenize("a<color=red>b<style=bold>c", runs);
    CHECK(Plain(runs) == "abc");
    REQUIRE(runs.size() == 3);
    CHECK_FALSE(runs[0].fg.set);
    CHECK(runs[1].fg == Color{255, 0, 0});
    CHECK(runs[2].fg == Color{255, 0, 0});
    CHECK((runs[2].flags & FF_Bold) != 0);
    CHECK((runs[1].flags & FF_Bold) == 0);
}

TEST_CASE("tokenizer: a style defined later is known, by any case") {
    StyleTable styles;
    CHECK(styles.find("nosuchstyle") == nullptr);
    styles.define("MyStyle", "color=green");
    REQUIRE(styles.find("MYSTYLE") != nullptr);
    CHECK(*styles.find("mystyle") == "color=green");
    std::vector<Run> runs;
    std::vector<std::string> used;
    Tokenizer(styles).tokenize("<mystyle>ok", runs, &used);
    CHECK(Plain(runs) == "ok");
    REQUIRE(used.size() == 1);
    CHECK(used[0] == "MYSTYLE");
    CHECK(runs.back().fg == Color{0, 128, 0});
}

TEST_CASE("glob: wildcards, sets and case") {
    CHECK(patMatch("hello", "hello") == 6);  // the matched length + 1, so 0 can mean "no"
    CHECK(patMatch("hello", "h*o") > 0);
    CHECK(patMatch("hello", "h?llo") > 0);
    CHECK(patMatch("hello", "h?lo") == 0);
    CHECK(patMatch("hello", "hel") == 0);                       // must match to the end
    CHECK(patMatch("hello", "hel", /*openend=*/true) > 0);      // unless a prefix is enough
    CHECK(patMatch("a5", "a[0-9]") > 0);
    CHECK(patMatch("ax", "a[0-9]") == 0);
    CHECK(patMatch("ax", "a[^0-9]") > 0);
    CHECK(patMatch("HELLO", "hello") == 0);
    CHECK(patMatch("HELLO", "hello", false, /*caseSensitive=*/false) > 0);
    CHECK(patMatch("a*b", "a\\*b") > 0);                        // an escaped star
    CHECK(patMatch("axb", "a\\*b") == 0);
}

TEST_CASE("glob: where a pattern is found in a text") {
    size_t len = 0;
    CHECK(patPos("the pump failed", "pump", &len) == 5);  // 1-based
    CHECK(len == 5);  // length + 1, as patMatch
    CHECK(patPos("the pump failed", "valve") == 0);
}

TEST_CASE("search: regex, not case-sensitive unless asked") {
    Searcher s;
    s.setQuery("pump \\d+", SearchMode::Regex, /*caseSensitive=*/false);
    REQUIRE(s.ok());
    CHECK(s.matches("Starting PUMP 12 now"));
    CHECK_FALSE(s.matches("Starting pump now"));
    s.setQuery("pump \\d+", SearchMode::Regex, /*caseSensitive=*/true);
    CHECK_FALSE(s.matches("Starting PUMP 12 now"));
    CHECK(s.matches("Starting pump 12 now"));
}

TEST_CASE("search: a broken regex is refused, not thrown") {
    Searcher s;
    s.setQuery("pump (", SearchMode::Regex, false);
    CHECK_FALSE(s.ok());
    CHECK_FALSE(s.error().empty());
    CHECK_FALSE(s.matches("pump ("));
}

TEST_CASE("search: glob") {
    Searcher s;
    s.setQuery("*pump*fail*", SearchMode::Glob, false);
    REQUIRE(s.ok());
    CHECK(s.matches("The Pump has FAILED"));
    CHECK_FALSE(s.matches("The pump is fine"));
}

TEST_CASE("search: an empty query") {
    Searcher s;
    s.setQuery("", SearchMode::Regex, false);
    CHECK(s.empty());
}

TEST_CASE("search: several conditions, all or any, with NOT") {
    QuerySpec spec;
    spec.conds.push_back({QueryOp::Contains, false, false, "pump"});
    spec.conds.push_back({QueryOp::Contains, /*negate=*/true, false, "ok"});
    Searcher s;
    s.setAdvanced(spec);
    REQUIRE(s.ok());
    CHECK(s.advanced());
    CHECK(s.matches("Pump failed"));
    CHECK_FALSE(s.matches("Pump OK"));
    CHECK_FALSE(s.matches("Valve failed"));

    spec.anyMode = true;
    spec.conds = {{QueryOp::Contains, false, false, "pump"},
                  {QueryOp::Regex, false, false, "valve \\d"}};
    s.setAdvanced(spec);
    REQUIRE(s.ok());
    CHECK(s.matches("Pump failed"));
    CHECK(s.matches("valve 3 open"));
    CHECK_FALSE(s.matches("valve open"));
}

TEST_CASE("search: thread and tag conditions") {
    QuerySpec spec;
    spec.conds.push_back({QueryOp::Thread, false, false, "Pump, Main*"});
    spec.conds.push_back({QueryOp::Tag, false, false, "ERROR,EXCEPTION"});
    Searcher s;
    s.setAdvanced(spec);
    REQUIRE(s.ok());
    CHECK(s.usesFields());
    LineFields pumpError{"Pump", "ERROR"};
    LineFields mainError{"MainLoop", "NOTE\nERROR"};
    LineFields pumpNote{"Pump", "NOTE"};
    LineFields otherError{"Valve", "ERROR"};
    LineFields untagged{"Pump", ""};
    CHECK(s.matches("text", &pumpError));
    CHECK(s.matches("text", &mainError));
    CHECK_FALSE(s.matches("text", &pumpNote));
    CHECK_FALSE(s.matches("text", &otherError));
    CHECK_FALSE(s.matches("text", &untagged));
    // Raw text has no thread or tags: nothing matches.
    CHECK_FALSE(s.matches("text"));
}

TEST_CASE("search: finding in a parsed log") {
    auto p = lvt::Parse(lvt::Sample("buildmonitor.log"));
    Searcher s;
    s.setQuery("failed", SearchMode::Regex, false);
    std::vector<uint32_t> rows = s.findAll(p->model);
    REQUIRE(rows.size() == 2);  // lines 4 and 9
    CHECK(rows[0] == 3);
    CHECK(rows[1] == 8);
    CHECK(s.findFrom(p->model, 0, /*forward=*/true) == 3);
    CHECK(s.findFrom(p->model, 4, true) == 8);
    CHECK(s.findFrom(p->model, 9, true) == -1);
    CHECK(s.findFrom(p->model, 7, /*forward=*/false) == 3);
}

TEST_CASE("search: where the hits are in a shown line") {
    Searcher s;
    s.setQuery("ab", SearchMode::Regex, false);
    std::vector<std::pair<int, int>> ranges;
    s.matchRangesUtf16("xxABxxab", ranges);
    REQUIRE(ranges.size() == 2);
    CHECK(ranges[0] == std::pair<int, int>{2, 4});
    CHECK(ranges[1] == std::pair<int, int>{6, 8});
}
