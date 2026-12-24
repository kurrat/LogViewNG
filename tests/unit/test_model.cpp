// The model's filters and merge order, and the template miner.
#include "doctest/doctest.h"

#include <string>
#include <vector>

#include "helpers.h"
#include "model/Drain.h"

using namespace lvt;

namespace {
const char* const kLog =
    "2026-01-15 13:00:01.000 INFO runner api: job 1 accepted\n"
    "2026-01-15 13:00:02.000 WARN commit watch: slow answer\n"
    "2026-01-15 13:00:03.000 ERROR runner api: job 1 failed\n"
    "2026-01-15 13:00:04.000 INFO commit watch: 2 new commits\n";

uint32_t ThreadId(const lv::LogModel& m, std::string_view name) {
    for (uint32_t i = 0; i < m.threads().size(); ++i)
        if (m.threads()[i].name == name) return i;
    return UINT32_MAX;
}
uint16_t StyleId(const lv::LogModel& m, std::string_view name) {
    for (uint16_t i = 0; i < m.styleList().size(); ++i)
        if (m.styleList()[i].name == name) return i;
    return UINT16_MAX;
}
}  // namespace

TEST_CASE("model: everything is shown at first, threads and tags are counted") {
    auto p = Parse(kLog);
    REQUIRE(p->size() == 4);
    CHECK(p->model.visible() == std::vector<uint32_t>{0, 1, 2, 3});
    uint32_t api = ThreadId(p->model, "runner api");
    REQUIRE(api != UINT32_MAX);
    CHECK(p->model.threads()[api].count == 2);
    uint16_t info = StyleId(p->model, "INFORMATION");
    REQUIRE(info != UINT16_MAX);
    CHECK(p->model.styleList()[info].count == 2);
}

TEST_CASE("model: an unchecked thread is hidden") {
    auto p = Parse(kLog);
    p->model.setThreadVisible(ThreadId(p->model, "runner api"), false);
    p->model.applyFilter();
    CHECK(p->model.visible() == std::vector<uint32_t>{1, 3});
}

TEST_CASE("model: with a tag unchecked only lines with a checked tag show") {
    auto p = Parse(kLog);
    p->model.setStyleVisible(StyleId(p->model, "INFORMATION"), false);
    p->model.applyFilter();
    CHECK(p->model.visible() == std::vector<uint32_t>{1, 2});
}

TEST_CASE("model: thread and tag filters combine") {
    auto p = Parse(kLog);
    p->model.setThreadVisible(ThreadId(p->model, "commit watch"), false);
    p->model.setStyleVisible(StyleId(p->model, "INFORMATION"), false);
    p->model.applyFilter();
    CHECK(p->model.visible() == std::vector<uint32_t>{2});
}

TEST_CASE("model: a text filter also applies to lines that follow") {
    auto p = Parse(kLog);
    lv::LogModel& m = p->model;
    m.setTextFilter([&m](const lv::LogLine& l) { return m.msg(l).find("job") != std::string_view::npos; });
    m.applyFilter();
    CHECK(m.visible() == std::vector<uint32_t>{0, 2});

    auto parser = lv::MakeParser(kLog);
    parser->reset();
    size_t before = m.lineCount();
    parser->feed("2026-01-15 13:00:05.000 INFO runner api: job 2 accepted\n"
                 "2026-01-15 13:00:06.000 INFO commit watch: nothing new\n",
                 m, false);
    m.filterNewLines(before);
    CHECK(m.visible() == std::vector<uint32_t>{0, 2, 4});
}

TEST_CASE("model: a reload changes the generation, following lines do not") {
    auto p = Parse(kLog);
    uint64_t g = p->model.generation();
    p->model.filterNewLines(p->model.lineCount());
    CHECK(p->model.generation() == g);
    p->model.applyFilter();
    CHECK(p->model.generation() != g);
}

TEST_CASE("model: two logs are shown in the order of their times") {
    lv::LogModel m;
    auto feed = [&m](const char* path, std::string_view text) {
        m.setCurrentSource(m.internSource(path));
        auto parser = lv::MakeParser(text);
        parser->reset();
        parser->feed(text, m, true);
    };
    feed("a.log", "2026-01-15 13:00:01.000 INFO a: one\n"
                  "2026-01-15 13:00:05.000 INFO a: five\n");
    feed("b.log", "2026-01-15 13:00:03.000 INFO b: three\n"
                  "2026-01-15 13:00:05.000 INFO b: five too\n"
                  "a line without a time\n");
    m.setMerged(true);
    m.applyFilter();
    // Equal times keep the order the files were added in; the untimed line
    // stays behind the line it belongs to.
    CHECK(m.visible() == std::vector<uint32_t>{0, 2, 1, 3, 4});
    REQUIRE(m.sources().size() == 2);
    CHECK(m.sources()[0].name == "a.log");
    CHECK(m.sources()[1].count == 3);

    m.setSourceVisible(0, false);
    m.applyFilter();
    CHECK(m.visible() == std::vector<uint32_t>{2, 3, 4});
}

TEST_CASE("templates: lines that differ in a value share a template") {
    lv::Drain drain;
    int32_t a = drain.feed("job 1 accepted by runner");
    int32_t b = drain.feed("job 27 accepted by runner");
    int32_t c = drain.feed("connection to server lost");
    int32_t d = drain.feed("job 3 accepted by builder");
    CHECK(a == b);
    CHECK(a != c);
    CHECK(d == a);  // one word of four differs: it becomes a wildcard
    REQUIRE(drain.clusters().size() == 2);
    CHECK(drain.clusters()[a].count == 3);
    CHECK(drain.templateText(a) == "job <*> accepted by <*>");
    CHECK(drain.templateText(c) == "connection to server lost");
    drain.clear();
    CHECK(drain.clusters().empty());
}
