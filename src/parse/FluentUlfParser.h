// Parser for FluentControl .ulf logs.
//
// Format: an <xmllog> root containing one <Log .../> element per record.
// Records are usually one physical line and self-closing, but error records
// span multiple lines with <LocalizedText>/<Exception><![CDATA[..]]></Exception>
// /<ThreadId> children and a closing </Log>. Attributes of interest: TimeStamp,
// Channel (-> thread/lane), Type, Severity, Message (XML-escaped; may contain
// {0D}{0A} control notation, left as literal text). Type/Severity map to named
// styles so the Tags panel can filter by them.
//
// Parsed tolerantly (record scan, not a strict DOM) for speed, streaming and
// crash-truncated files.
#pragma once

#include <cstdint>
#include <string_view>

#include "parse/ILogParser.h"

namespace lv {

class LogModel;

class FluentUlfParser : public ILogParser {
public:
    void reset() override;
    size_t feed(std::string_view data, LogModel& model, bool final) override;
    void parse(std::string_view data, LogModel& model) override;
    const char* name() const override { return "FluentControl ULF"; }

    static bool looksLikeUlf(std::string_view head);

private:
    uint32_t recNo_ = 0;
};

}  // namespace lv
