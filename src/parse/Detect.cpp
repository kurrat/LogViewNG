#include "parse/Detect.h"

#include "model/LogModel.h"
#include "parse/ApacheParser.h"
#include "parse/BioNexParser.h"
#include "parse/BuildMonitorParser.h"
#include "parse/DirectorParser.h"
#include "parse/EVOwareParser.h"
#include "parse/FluentUlfParser.h"
#include "parse/NimbraParser.h"
#include "parse/PegasusParser.h"
#include "parse/W3CParser.h"
#include "parse/ZedParser.h"

namespace lv {

std::unique_ptr<ILogParser> MakeParser(std::string_view head) {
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
    if (ZedParser::looksLikeZed(head))
        return std::make_unique<ZedParser>();
    if (DirectorParser::looksLikeDirector(head))
        return std::make_unique<DirectorParser>();
    if (BuildMonitorParser::looksLikeBuildMonitor(head))
        return std::make_unique<BuildMonitorParser>();
    if (NimbraParser::looksLikeNimbra(head))
        return std::make_unique<NimbraParser>();
    if (EVOwareParser::looksLikeEVOware(head))
        return std::make_unique<EVOwareParser>();
    return std::make_unique<PegasusParser>();
}

const char* ParseAuto(std::string_view data, LogModel& model) {
    auto p = MakeParser(data);
    p->parse(data, model);
    return p->name();
}

}  // namespace lv
