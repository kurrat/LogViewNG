#include "parse/EvtxParser.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <unordered_map>
#include <vector>

#include "model/LogModel.h"
#include "parse/ParseUtil.h"

namespace lv {

namespace {

constexpr size_t kHeaderSize = 4096;
constexpr size_t kChunkSize = 65536;
constexpr size_t kChunkHeader = 512;
constexpr uint64_t kAuditFailure = 0x0010000000000000ull;

// Binary XML tokens (0x40 on a token: more follows — attributes, or data).
enum : uint8_t {
    kEof = 0x00, kOpenElement = 0x01, kCloseStart = 0x02, kCloseEmpty = 0x03, kEndElement = 0x04,
    kValue = 0x05, kAttribute = 0x06, kCData = 0x07, kCharRef = 0x08, kEntityRef = 0x09,
    kTemplateInstance = 0x0c, kSubstitution = 0x0d, kOptionalSubstitution = 0x0e,
    kFragmentHeader = 0x0f,
};

// Value types (0x80 on a type: an array of it).
enum : uint8_t {
    kNull = 0x00, kString = 0x01, kAnsiString = 0x02, kInt8 = 0x03, kUInt8 = 0x04, kInt16 = 0x05,
    kUInt16 = 0x06, kInt32 = 0x07, kUInt32 = 0x08, kInt64 = 0x09, kUInt64 = 0x0a, kReal32 = 0x0b,
    kReal64 = 0x0c, kBool = 0x0d, kBinary = 0x0e, kGuid = 0x0f, kSizeT = 0x10, kFileTime = 0x11,
    kSysTime = 0x12, kSid = 0x13, kHexInt32 = 0x14, kHexInt64 = 0x15, kBinXml = 0x21,
};

void appendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out += (char)cp;
    } else if (cp < 0x800) {
        out += (char)(0xC0 | (cp >> 6));
        out += (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += (char)(0xE0 | (cp >> 12));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    } else {
        out += (char)(0xF0 | (cp >> 18));
        out += (char)(0x80 | ((cp >> 12) & 0x3F));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    }
}

// What the reader of a record is told, in document order.
struct Visitor {
    virtual void start(const std::string& name) = 0;
    virtual void attr(const std::string& name, const std::string& value, uint64_t fileTime) = 0;
    virtual void text(const std::string& value) = 0;
    virtual void end() = 0;
};

// One value of a template instance: where it is in the chunk.
struct Sub {
    uint32_t off = 0;
    uint16_t size = 0;
    uint8_t type = 0;
};

// Walks the binary XML of one chunk. All offsets are from the chunk's start.
class BinXml {
public:
    BinXml(const uint8_t* chunk, size_t size, std::unordered_map<uint32_t, std::string>& names)
        : c_(chunk), n_(size), names_(names) {}

    // Read the document in [pos, end). False when the data is not as expected.
    bool read(size_t pos, size_t end, Visitor& v) {
        v_ = &v;
        bad_ = false;
        stream(pos, std::min(end, n_), nullptr, 0);
        return !bad_;
    }

private:
    uint16_t u16(size_t o) const { return (uint16_t)(c_[o] | (c_[o + 1] << 8)); }
    uint32_t u32(size_t o) const {
        return (uint32_t)c_[o] | ((uint32_t)c_[o + 1] << 8) | ((uint32_t)c_[o + 2] << 16) |
               ((uint32_t)c_[o + 3] << 24);
    }
    uint64_t u64(size_t o) const { return (uint64_t)u32(o) | ((uint64_t)u32(o + 4) << 32); }

    // Are `n` bytes at `pos` inside [.., end)? Marks the document bad when not.
    bool need(size_t pos, size_t n, size_t end) {
        if (pos + n <= end && end <= n_) return true;
        bad_ = true;
        return false;
    }

    void utf16(size_t off, size_t units, std::string& out) const {
        for (size_t i = 0; i < units; ++i) {
            uint32_t cp = u16(off + 2 * i);
            if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < units) {
                uint32_t lo = u16(off + 2 * (i + 1));
                if (lo >= 0xDC00 && lo < 0xE000) {
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    ++i;
                }
            }
            appendUtf8(out, cp);
        }
    }

    // The name stored at `off`. When it is stored right here (`off` == `pos`),
    // `pos` moves behind it.
    const std::string& name(uint32_t off, size_t& pos) {
        static const std::string kNone;
        if (!need(off, 8, n_)) return kNone;
        size_t units = u16(off + 6);
        if (!need(off + 8, units * 2, n_)) return kNone;
        if (off == pos) pos = off + 8 + units * 2 + 2;
        auto it = names_.find(off);
        if (it == names_.end()) {
            std::string s;
            utf16(off + 8, units, s);
            it = names_.emplace(off, std::move(s)).first;
        }
        return it->second;
    }

    void stream(size_t pos, size_t end, const std::vector<Sub>* subs, int depth) {
        while (pos < end && !bad_) {
            switch (c_[pos]) {
                case kFragmentHeader:
                    pos += 4;
                    break;
                case kTemplateInstance:
                    templateInstance(pos, end, depth);
                    return;
                case kOpenElement:
                case kOpenElement | 0x40:
                    element(pos, end, subs, depth);
                    break;
                case kEof:
                    return;
                default:
                    bad_ = true;
            }
        }
    }

    void templateInstance(size_t pos, size_t end, int depth) {
        if (depth > 8 || !need(pos, 10, end)) {
            bad_ = true;
            return;
        }
        pos += 6;  // the token, a version byte, the template's id
        uint32_t def = u32(pos);
        pos += 4;
        // The definition: next (4), GUID (16), size (4), then its document. It
        // stands right here the first time the chunk uses the template.
        if (!need(def, 24, n_)) return;
        uint32_t defSize = u32(def + 20);
        if (!need((size_t)def + 24, defSize, n_)) return;
        if (def == pos) pos = (size_t)def + 24 + defSize;

        // The values: a count, a (size, type) for each, then their data.
        if (!need(pos, 4, n_)) return;
        uint32_t count = u32(pos);
        pos += 4;
        if (count > 8192 || !need(pos, (size_t)count * 4, n_)) {
            bad_ = true;
            return;
        }
        std::vector<Sub> subs(count);
        size_t data = pos + (size_t)count * 4;
        for (uint32_t i = 0; i < count; ++i) {
            subs[i].size = u16(pos + 4 * i);
            subs[i].type = c_[pos + 4 * i + 2];
            subs[i].off = (uint32_t)data;
            data += subs[i].size;
        }
        if (data > n_) {
            bad_ = true;
            return;
        }
        stream((size_t)def + 24, (size_t)def + 24 + defSize, &subs, depth + 1);
    }

    void element(size_t& pos, size_t end, const std::vector<Sub>* subs, int depth) {
        if (depth > 64 || !need(pos, 11, end)) {
            bad_ = true;
            return;
        }
        bool hasAttrs = (c_[pos] & 0x40) != 0;
        pos += 7;  // the token, a dependency id, the element's size
        uint32_t nameOff = u32(pos);
        pos += 4;
        const std::string& nm = name(nameOff, pos);
        if (bad_) return;
        v_->start(nm);

        std::string value;
        if (hasAttrs) {
            if (!need(pos, 4, end)) return;
            pos += 4;  // the size of the attribute list
            while (pos < end && (c_[pos] & 0xBF) == kAttribute) {
                if (!need(pos, 5, end)) return;
                uint32_t aOff = u32(pos + 1);
                pos += 5;
                const std::string& an = name(aOff, pos);
                if (bad_) return;
                value.clear();
                uint64_t ft = 0;
                while (pos < end && textToken(pos, end, subs, value, &ft, depth, false)) {}
                if (bad_) return;
                v_->attr(an, value, ft);
            }
        }
        if (!need(pos, 1, end)) return;
        if (c_[pos] == kCloseEmpty) {
            ++pos;
            v_->end();
            return;
        }
        if (c_[pos] != kCloseStart) {
            bad_ = true;
            return;
        }
        ++pos;
        while (pos < end && !bad_) {
            uint8_t t = c_[pos];
            if (t == kEndElement) {
                ++pos;
                v_->end();
                return;
            }
            if ((t & 0xBF) == kOpenElement) {
                element(pos, end, subs, depth + 1);
                continue;
            }
            value.clear();
            if (!textToken(pos, end, subs, value, nullptr, depth, true)) {
                bad_ = true;
                return;
            }
            if (!value.empty()) v_->text(value);
        }
        bad_ = true;  // the element did not end
    }

    // A token that stands for text: a value, a substitution, a character. Adds
    // the text to `out`; a substitution that is a document of its own is read as
    // child elements instead (`nested`). False when the token is none of them.
    bool textToken(size_t& pos, size_t end, const std::vector<Sub>* subs, std::string& out,
                   uint64_t* fileTime, int depth, bool nested) {
        switch (c_[pos] & 0xBF) {
            case kValue: {
                if (!need(pos, 4, end)) return false;
                if (c_[pos + 1] != kString) {
                    bad_ = true;
                    return false;
                }
                size_t units = u16(pos + 2);
                if (!need(pos + 4, units * 2, end)) return false;
                utf16(pos + 4, units, out);
                pos += 4 + units * 2;
                return true;
            }
            case kSubstitution:
            case kOptionalSubstitution: {
                if (!need(pos, 4, end)) return false;
                size_t id = u16(pos + 1);
                pos += 4;
                if (!subs || id >= subs->size()) return true;  // nothing to put in
                const Sub& s = (*subs)[id];
                if (s.type == kBinXml) {
                    if (nested) stream(s.off, (size_t)s.off + s.size, nullptr, depth + 1);
                } else {
                    formatValue(s, out, fileTime);
                }
                return true;
            }
            case kCharRef:
                if (!need(pos, 3, end)) return false;
                appendUtf8(out, u16(pos + 1));
                pos += 3;
                return true;
            case kEntityRef: {
                if (!need(pos, 5, end)) return false;
                uint32_t off = u32(pos + 1);
                pos += 5;
                const std::string& e = name(off, pos);
                out += e == "lt" ? '<' : e == "gt" ? '>' : e == "amp" ? '&' : e == "quot" ? '"'
                       : e == "apos" ? '\'' : '?';
                return !bad_;
            }
            case kCData: {
                if (!need(pos, 3, end)) return false;
                size_t units = u16(pos + 1);
                if (!need(pos + 3, units * 2, end)) return false;
                utf16(pos + 3, units, out);
                pos += 3 + units * 2;
                return true;
            }
            default:
                return false;
        }
    }

    static size_t fixedSize(uint8_t type) {
        switch (type) {
            case kInt8: case kUInt8: return 1;
            case kInt16: case kUInt16: return 2;
            case kInt32: case kUInt32: case kReal32: case kBool: case kHexInt32: return 4;
            case kInt64: case kUInt64: case kReal64: case kFileTime: case kHexInt64: return 8;
            case kGuid: case kSysTime: return 16;
            default: return 0;
        }
    }

    void formatValue(const Sub& s, std::string& out, uint64_t* fileTime) const {
        if (s.size == 0) return;
        uint8_t base = s.type & 0x7F;
        if (!(s.type & 0x80)) return scalar(base, s.off, s.size, out, fileTime);
        // An array: strings end with a zero each, other types have a fixed size.
        if (base == kString) {
            size_t units = s.size / 2, start = 0;
            bool first = true;
            for (size_t i = 0; i <= units; ++i) {
                if (i < units && u16(s.off + 2 * i) != 0) continue;
                if (i > start) {
                    if (!first) out += ", ";
                    utf16(s.off + 2 * start, i - start, out);
                    first = false;
                }
                start = i + 1;
            }
            return;
        }
        size_t each = fixedSize(base);
        if (!each) return scalar(kBinary, s.off, s.size, out, nullptr);
        for (size_t o = 0; o + each <= s.size; o += each) {
            if (o) out += ", ";
            scalar(base, s.off + o, each, out, nullptr);
        }
    }

    void scalar(uint8_t type, size_t off, size_t size, std::string& out, uint64_t* fileTime) const {
        char buf[64];
        buf[0] = 0;
        auto fits = [&](size_t n) { return size >= n; };
        switch (type) {
            case kString: {
                size_t units = size / 2;
                while (units && u16(off + 2 * (units - 1)) == 0) --units;
                utf16(off, units, out);
                return;
            }
            case kAnsiString:
                for (size_t i = 0; i < size && c_[off + i]; ++i) appendUtf8(out, c_[off + i]);
                return;
            case kInt8: if (fits(1)) std::snprintf(buf, sizeof(buf), "%d", (int8_t)c_[off]); break;
            case kUInt8: if (fits(1)) std::snprintf(buf, sizeof(buf), "%u", c_[off]); break;
            case kInt16: if (fits(2)) std::snprintf(buf, sizeof(buf), "%d", (int16_t)u16(off)); break;
            case kUInt16: if (fits(2)) std::snprintf(buf, sizeof(buf), "%u", u16(off)); break;
            case kInt32: if (fits(4)) std::snprintf(buf, sizeof(buf), "%d", (int32_t)u32(off)); break;
            case kUInt32: if (fits(4)) std::snprintf(buf, sizeof(buf), "%u", u32(off)); break;
            case kInt64:
                if (fits(8)) std::snprintf(buf, sizeof(buf), "%lld", (long long)u64(off));
                break;
            case kUInt64:
                if (fits(8)) std::snprintf(buf, sizeof(buf), "%llu", (unsigned long long)u64(off));
                break;
            case kReal32:
                if (fits(4)) {
                    uint32_t raw = u32(off);
                    float f;
                    std::memcpy(&f, &raw, 4);
                    std::snprintf(buf, sizeof(buf), "%g", (double)f);
                }
                break;
            case kReal64:
                if (fits(8)) {
                    uint64_t raw = u64(off);
                    double d;
                    std::memcpy(&d, &raw, 8);
                    std::snprintf(buf, sizeof(buf), "%g", d);
                }
                break;
            case kBool: if (fits(4)) std::snprintf(buf, sizeof(buf), "%s", u32(off) ? "true" : "false"); break;
            case kHexInt32: if (fits(4)) std::snprintf(buf, sizeof(buf), "0x%x", u32(off)); break;
            case kHexInt64:
                if (fits(8)) std::snprintf(buf, sizeof(buf), "0x%llx", (unsigned long long)u64(off));
                break;
            case kSizeT:
                if (size == 8) std::snprintf(buf, sizeof(buf), "0x%llx", (unsigned long long)u64(off));
                else if (fits(4)) std::snprintf(buf, sizeof(buf), "0x%x", u32(off));
                break;
            case kFileTime:
                if (fits(8)) {
                    if (fileTime) *fileTime = u64(off);
                    out += EvtxParser::FormatFileTime(u64(off), /*local=*/true);
                }
                return;
            case kSysTime:
                if (fits(16))
                    std::snprintf(buf, sizeof(buf), "%04u-%02u-%02u %02u:%02u:%02u.%03u", u16(off),
                                  u16(off + 2), u16(off + 6), u16(off + 8), u16(off + 10),
                                  u16(off + 12), u16(off + 14));
                break;
            case kGuid:
                if (fits(16))
                    std::snprintf(buf, sizeof(buf),
                                  "{%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x}", u32(off),
                                  u16(off + 4), u16(off + 6), c_[off + 8], c_[off + 9], c_[off + 10],
                                  c_[off + 11], c_[off + 12], c_[off + 13], c_[off + 14],
                                  c_[off + 15]);
                break;
            case kSid: {
                if (!fits(8) || size < 8 + (size_t)c_[off + 1] * 4) return;
                uint64_t auth = 0;
                for (int i = 2; i < 8; ++i) auth = (auth << 8) | c_[off + i];
                std::snprintf(buf, sizeof(buf), "S-%u-%llu", c_[off], (unsigned long long)auth);
                out += buf;
                for (size_t i = 0; i < c_[off + 1]; ++i) {
                    std::snprintf(buf, sizeof(buf), "-%u", u32(off + 8 + 4 * i));
                    out += buf;
                }
                return;
            }
            case kBinary:
                for (size_t i = 0; i < size; ++i) {
                    std::snprintf(buf, sizeof(buf), "%02X", c_[off + i]);
                    out += buf;
                }
                return;
            default:
                return;
        }
        out += buf;
    }

    const uint8_t* c_;
    size_t n_;
    std::unordered_map<uint32_t, std::string>& names_;
    Visitor* v_ = nullptr;
    bool bad_ = false;
};

// Picks from an event what a log line shows.
struct Record : Visitor {
    std::string provider, eventId, channel, message, data;
    int level = -1;
    uint64_t keywords = 0, timeCreated = 0;

    void clear() {
        provider.clear();
        eventId.clear();
        channel.clear();
        message.clear();
        data.clear();
        level = -1;
        keywords = timeCreated = 0;
        path_.clear();
        leaf_ = false;
    }

    void start(const std::string& name) override {
        path_.push_back(&name);
        if (inData()) {
            leaf_ = true;
            leafName_ = (name == "Data") ? std::string() : name;
            leafNamed_ = false;
            leafText_.clear();
        }
    }
    void attr(const std::string& name, const std::string& value, uint64_t fileTime) override {
        if (inSystem()) {
            const std::string& el = *path_[2];
            if (el == "Provider" && (name == "Name" || (name == "EventSourceName" && provider.empty())))
                provider = value;
            else if (el == "TimeCreated" && name == "SystemTime")
                timeCreated = fileTime;
        } else if (inData() && name == "Name") {
            leafName_ = value;
            leafNamed_ = true;
        }
    }
    void text(const std::string& value) override {
        if (inSystem()) {
            const std::string& el = *path_[2];
            if (el == "EventID") eventId = value;
            else if (el == "Level") level = std::atoi(value.c_str());
            else if (el == "Keywords") keywords = std::strtoull(value.c_str(), nullptr, 16);
            else if (el == "Channel") channel = value;
        } else if (inData()) {
            leafText_ += value;
        } else if (path_.size() == 3 && *path_[1] == "RenderingInfo" && *path_[2] == "Message") {
            message += value;
        }
    }
    void end() override {
        // An empty value is kept only under a name of its own (<Data Name="…"/>);
        // "(NULL)" is what classic events put for a string they do not have.
        if (leafText_ == "(NULL)" && !leafNamed_) leafText_.clear();
        if (leaf_ && inData() && (!leafText_.empty() || leafNamed_)) {
            if (!data.empty()) data += ", ";
            if (!leafName_.empty()) {
                data += leafName_;
                data += '=';
            }
            data += leafText_;
        }
        leaf_ = false;
        if (!path_.empty()) path_.pop_back();
    }

private:
    bool inSystem() const { return path_.size() == 3 && *path_[1] == "System"; }
    // Below <EventData>, <UserData> and the like: the event's own values.
    bool inData() const {
        return path_.size() >= 3 && *path_[1] != "System" && *path_[1] != "RenderingInfo";
    }

    std::vector<const std::string*> path_;
    bool leaf_ = false;  // the open element has had no child element
    bool leafNamed_ = false;  // … and a Name attribute
    std::string leafName_, leafText_;
};

// One line per record: line breaks and tabs become blanks, runs of them one.
void appendFlat(std::string& out, std::string_view text) {
    bool blank = false;
    for (char c : text) {
        if ((unsigned char)c <= ' ') {
            blank = !out.empty();
            continue;
        }
        if (blank) out += ' ';
        blank = false;
        out += c;
    }
}

uint32_t rd32(std::string_view d, size_t o) {
    return (uint32_t)(uint8_t)d[o] | ((uint32_t)(uint8_t)d[o + 1] << 8) |
           ((uint32_t)(uint8_t)d[o + 2] << 16) | ((uint32_t)(uint8_t)d[o + 3] << 24);
}
uint64_t rd64(std::string_view d, size_t o) {
    return (uint64_t)rd32(d, o) | ((uint64_t)rd32(d, o + 4) << 32);
}

// A record as it goes to the model.
struct Line {
    uint64_t when;  // FILETIME
    std::string thread, body;
    const char* style;
};

void readChunk(std::string_view chunk, std::vector<Line>& lines) {
    std::unordered_map<uint32_t, std::string> names;
    BinXml xml((const uint8_t*)chunk.data(), chunk.size(), names);
    Record rec;
    std::string body;
    uint64_t lastId = 0;
    size_t off = kChunkHeader;
    while (off + 28 <= chunk.size() && rd32(chunk, off) == 0x00002a2a) {
        uint32_t size = rd32(chunk, off + 4);
        uint64_t id = rd64(chunk, off + 8);
        // What follows the last record is what an earlier use of the chunk left.
        if (size < 28 || off + size > chunk.size() || (lastId && id <= lastId)) break;
        lastId = id;

        rec.clear();
        bool ok = xml.read(off + 24, off + size - 4, rec);
        uint64_t when = rec.timeCreated ? rec.timeCreated : rd64(chunk, off + 16);

        std::string_view thread = rec.provider;
        if (thread.starts_with("Microsoft-Windows-")) thread.remove_prefix(18);
        if (thread.empty()) thread = "eventlog";

        const char* style = "INFORMATION";
        if (rec.level == 1 || rec.level == 2) style = "ERROR";
        else if (rec.level == 3) style = "WARNING";
        else if (rec.level == 5) style = "DEBUG";
        else if (rec.keywords & kAuditFailure) style = "WARNING";

        body.clear();
        if (!rec.eventId.empty()) {
            body += '[';
            body += rec.eventId;
            body += "] ";
        }
        appendFlat(body, rec.message.empty() ? rec.data : rec.message);
        if (!ok) body += rec.eventId.empty() ? "(event could not be read)" : " (event cut short)";

        lines.push_back({when, std::string(thread), body, style});
        off += size;
    }
}

}  // namespace

bool EvtxParser::looksLikeEvtx(std::string_view head) {
    return head.size() >= 8 && std::memcmp(head.data(), "ElfFile\0", 8) == 0;
}

std::string EvtxParser::FormatFileTime(uint64_t fileTime, bool local) {
    // 100 ns since 1601 -> ms since 1970.
    int64_t ms = (int64_t)(fileTime / 10000) - 11644473600000ll;
    std::string ts;
    if (ms < 0) return ts;
    if (local) {
        pu::EpochMsToLocalTs(ms, ts);
        return ts;
    }
    __time64_t secs = (__time64_t)(ms / 1000);
    std::tm tm{};
    if (_gmtime64_s(&tm, &secs) != 0) return ts;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d.%03d", tm.tm_year + 1900,
                  tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, (int)(ms % 1000));
    return buf;
}

void EvtxParser::reset() {
    lineNo_ = 0;
    headerDone_ = false;
}

void EvtxParser::parse(std::string_view data, LogModel& model) {
    reset();
    feed(data, model, /*final=*/true);
    model.applyFilter();
}

size_t EvtxParser::feed(std::string_view data, LogModel& model, bool final) {
    size_t pos = 0;
    if (!headerDone_) {
        if (data.size() < kHeaderSize) return final ? data.size() : 0;
        pos = kHeaderSize;
        headerDone_ = true;
    }

    // The chunks at hand, in the order of their records: a log that is full
    // starts anew at its first chunk, so the file's order is not the events'.
    struct Chunk {
        size_t off, size;
        uint64_t firstId;
    };
    std::vector<Chunk> chunks;
    while (pos + kChunkHeader <= data.size()) {
        size_t size = std::min(kChunkSize, data.size() - pos);
        if (size < kChunkSize && !final) break;  // wait for the rest of the chunk
        if (std::memcmp(data.data() + pos, "ElfChnk\0", 8) == 0)
            chunks.push_back({pos, size, rd64(data, pos + 24)});
        pos += size;
    }
    if (final) pos = data.size();
    std::stable_sort(chunks.begin(), chunks.end(),
                     [](const Chunk& a, const Chunk& b) { return a.firstId < b.firstId; });

    // Events are written a little out of the order they happened in: show them
    // by their time, as Event Viewer does.
    std::vector<Line> lines;
    for (const Chunk& c : chunks) readChunk(data.substr(c.off, c.size), lines);
    std::stable_sort(lines.begin(), lines.end(),
                     [](const Line& a, const Line& b) { return a.when < b.when; });

    pu::LineSink sink(model);
    for (const Line& l : lines)
        sink.add(sink.thread(l.thread), ++lineNo_, FormatFileTime(l.when, /*local=*/true), l.style,
                 l.body);
    return pos;
}

}  // namespace lv
