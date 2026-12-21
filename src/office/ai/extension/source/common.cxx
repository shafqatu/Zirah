#include "common.hxx"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace zirahai
{
int countWords(const OUString &s)
{
    int n = 0;
    bool in = false;
    for (sal_Int32 i = 0; i < s.getLength(); ++i) {
        const sal_Unicode c = s[i];
        const bool w = !(c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == 0xA0 || c == 0x2029 || c == 0x2028);
        if (w && !in) ++n;
        in = w;
    }
    return n;
}

OUString grouped(sal_Int64 n)
{
    std::string d = std::to_string(n < 0 ? -n : n), out;
    for (size_t i = 0; i < d.size(); ++i) {
        if (i && (d.size() - i) % 3 == 0) out += ',';
        out += d[i];
    }
    return S((n < 0 ? "-" : "") + out);
}

OUString kb(sal_Int64 bytes)
{
    char buf[32];
    if (bytes < 1024) std::snprintf(buf, sizeof buf, "%lld bytes", static_cast<long long>(bytes));
    else if (bytes < 1000 * 1000) std::snprintf(buf, sizeof buf, "%.1f KB", bytes / 1024.0);
    else if (bytes < 1000LL * 1000 * 1000) std::snprintf(buf, sizeof buf, "%.0f MB", bytes / 1e6);
    else std::snprintf(buf, sizeof buf, "%.1f GB", bytes / 1e9);
    return S(buf);
}

// ---- JSON ---------------------------------------------------------------------------

namespace
{
const Json kNull;

struct Parser
{
    const std::string &t;
    size_t i = 0;
    int depth = 0;

    void ws()
    {
        while (i < t.size() && (t[i] == ' ' || t[i] == '\t' || t[i] == '\n' || t[i] == '\r')) ++i;
    }
    static void put(std::string &out, unsigned cp)
    {
        if (cp < 0x80) out += char(cp);
        else if (cp < 0x800) { out += char(0xC0 | (cp >> 6)); out += char(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { out += char(0xE0 | (cp >> 12)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
        else { out += char(0xF0 | (cp >> 18)); out += char(0x80 | ((cp >> 12) & 0x3F)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
    }
    unsigned hex4()
    {
        if (i + 4 > t.size()) return 0xFFFD;
        unsigned v = unsigned(std::strtoul(t.substr(i, 4).c_str(), nullptr, 16));
        i += 4;
        return v;
    }
    std::string string()
    {
        std::string out;
        ++i;   // "
        while (i < t.size() && t[i] != '"') {
            char c = t[i++];
            if (c != '\\') { out += c; continue; }
            if (i >= t.size()) break;
            c = t[i++];
            switch (c) {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'u': {
                unsigned cp = hex4();
                if (cp >= 0xD800 && cp < 0xDC00 && i + 6 <= t.size() && t[i] == '\\' && t[i + 1] == 'u') {
                    i += 2;
                    const unsigned lo = hex4();
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                }
                put(out, cp);
                break;
            }
            default: out += c;
            }
        }
        ++i;   // "
        return out;
    }
    Json value()
    {
        Json j;
        ws();
        if (i >= t.size() || ++depth > 64) return j;
        const char c = t[i];
        if (c == '{') {
            j.type = Json::Object;
            ++i;
            ws();
            while (i < t.size() && t[i] != '}') {
                ws();
                if (i >= t.size() || t[i] != '"') break;
                std::string k = string();
                ws();
                if (i < t.size() && t[i] == ':') ++i;
                j.o.emplace_back(std::move(k), value());
                ws();
                if (i < t.size() && t[i] == ',') ++i;
                ws();
            }
            ++i;
        } else if (c == '[') {
            j.type = Json::Array;
            ++i;
            ws();
            while (i < t.size() && t[i] != ']') {
                j.a.push_back(value());
                ws();
                if (i < t.size() && t[i] == ',') ++i;
                ws();
            }
            ++i;
        } else if (c == '"') {
            j.type = Json::String;
            j.s = string();
        } else if (t.compare(i, 4, "true") == 0) {
            j.type = Json::Bool;
            j.b = true;
            i += 4;
        } else if (t.compare(i, 5, "false") == 0) {
            j.type = Json::Bool;
            i += 5;
        } else if (t.compare(i, 4, "null") == 0) {
            i += 4;
        } else {
            char *end = nullptr;
            j.n = std::strtod(t.c_str() + i, &end);
            if (end && end != t.c_str() + i) {
                j.type = Json::Number;
                i = size_t(end - t.c_str());
            } else {
                ++i;
            }
        }
        --depth;
        return j;
    }
};
}

const Json &Json::operator[](const char *key) const
{
    if (type == Object)
        for (const auto &kv : o)
            if (kv.first == key) return kv.second;
    return kNull;
}

bool Json::has(const char *key) const
{
    if (type == Object)
        for (const auto &kv : o)
            if (kv.first == key) return true;
    return false;
}

Json Json::parse(const std::string &text)
{
    Parser p{text};
    return p.value();
}

std::string jsonQuote(const std::string &utf8)
{
    std::string out = "\"";
    for (const unsigned char c : utf8) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof buf, "\\u%04x", c);
                out += buf;
            } else {
                out += char(c);
            }
        }
    }
    return out + "\"";
}

std::string askLine(const char *task, const char *purpose, const std::vector<Handed> &handed, const std::vector<Message> &messages, int retry)
{
    std::string s = "{\"op\":\"ask\",\"task\":" + jsonQuote(std::string(task)) + ",\"purpose\":" + jsonQuote(std::string(purpose)) +
                    ",\"retry\":" + std::to_string(retry) + ",\"handed\":[";
    for (size_t i = 0; i < handed.size(); ++i) {
        if (i) s += ',';
        s += "{\"kind\":" + jsonQuote(handed[i].kind) + ",\"label\":" + jsonQuote(handed[i].label) + ",\"size\":" + std::to_string(handed[i].size) + "}";
    }
    s += "],\"messages\":[";
    for (size_t i = 0; i < messages.size(); ++i) {
        if (i) s += ',';
        s += "{\"role\":" + jsonQuote(messages[i].role) + ",\"content\":" + jsonQuote(messages[i].content) + "}";
    }
    return s + "]}\n";
}

OUString between(const char *tag, const OUString &words)
{
    const OUString t = S(tag);
    // The words can't close the markers themselves
    const OUString clean = words.replaceAll(S("</") + t + S(">"), S("< /") + t + S(">"));
    return S("<") + t + S(">\n") + clean + S("\n</") + t + S(">");
}
}
