#include "parse/Detect.h"

#include "model/LogModel.h"
#include "parse/ApacheParser.h"
#include "parse/BioNexParser.h"
#include "parse/BuildMonitorParser.h"
#include "parse/DirectorParser.h"
#include "parse/EVOwareParser.h"
#include "parse/EvtxParser.h"
#include "parse/FluentUlfParser.h"
#include "parse/GeneralParsers.h"
#include "parse/NimbraParser.h"
#include "parse/PegasusParser.h"
#include "parse/W3CParser.h"
#include "parse/ZedParser.h"

namespace lv {

std::unique_ptr<ILogParser> MakeParser(std::string_view head) {
    // The order matters where formats look alike: the one that asks for more
    // comes first, the generic ones last.
    if (EvtxParser::looksLikeEvtx(head))
        return std::make_unique<EvtxParser>();
    if (FluentUlfParser::looksLikeUlf(head))
        return std::make_unique<FluentUlfParser>();
    if (BioNexParser::looksLikeBioNex(head))
        return std::make_unique<BioNexParser>();
    if (W3CParser::looksLikeW3C(head))
        return std::make_unique<W3CParser>();
    if (ApacheErrorParser::looksLikeApacheError(head))
        return std::make_unique<ApacheErrorParser>();
    if (ApacheAccessParser::looksLikeApacheAccess(head))
        return std::make_unique<ApacheAccessParser>();
    if (JsonLinesParser::looksLikeJsonLines(head))
        return std::make_unique<JsonLinesParser>();
    if (ZedParser::looksLikeZed(head))
        return std::make_unique<ZedParser>();
    if (SyslogParser::looksLikeSyslog(head))
        return std::make_unique<SyslogParser>();
    if (DirectorParser::looksLikeDirector(head))
        return std::make_unique<DirectorParser>();
    if (NginxErrorParser::looksLikeNginxError(head))
        return std::make_unique<NginxErrorParser>();
    if (LogcatParser::looksLikeLogcat(head))
        return std::make_unique<LogcatParser>();
    if (BuildMonitorParser::looksLikeBuildMonitor(head))
        return std::make_unique<BuildMonitorParser>();
    if (NimbraParser::looksLikeNimbra(head))
        return std::make_unique<NimbraParser>();
    if (LogfmtParser::looksLikeLogfmt(head))
        return std::make_unique<LogfmtParser>();
    if (EVOwareParser::looksLikeEVOware(head))
        return std::make_unique<EVOwareParser>();
    if (GenericParser::looksLikeGeneric(head))
        return std::make_unique<GenericParser>();
    return std::make_unique<PegasusParser>();
}

const char* ParseAuto(std::string_view data, LogModel& model) {
    auto p = MakeParser(data);
    p->parse(data, model);
    return p->name();
}

}  // namespace lv
