#pragma once
// Debian package versions and dependency fields, the way dpkg reads them.
// Plain C++ (no Qt), so the root helper (src/admin) and PackageInfo share it.
//
//   compareVersions("1:2.0-1", "2.1")      > 0   (the epoch wins)
//   satisfies("2.4-1", ">=", "2.0")        true
//   parseDepends("libc6 (>= 2.36), libfoo1 | libfoo2")
//     -> {{libc6 >= 2.36}, {libfoo1, libfoo2}}
#include <cctype>
#include <cstdlib>
#include <string>
#include <vector>

namespace zirah::deb
{
namespace detail
{
inline int order(int c)
{
    if (std::isdigit(c)) return 0;
    if (std::isalpha(c)) return c;
    if (c == '~') return -1;
    if (c) return c + 256;
    return 0;
}

// dpkg's verrevcmp(): letters before non-letters, "~" before everything,
// digit runs compared as numbers
inline int verrevcmp(const char *a, const char *b)
{
    while (*a || *b) {
        int firstDiff = 0;
        while ((*a && !std::isdigit(static_cast<unsigned char>(*a))) || (*b && !std::isdigit(static_cast<unsigned char>(*b)))) {
            const int ac = order(static_cast<unsigned char>(*a));
            const int bc = order(static_cast<unsigned char>(*b));
            if (ac != bc) return ac - bc;
            ++a;
            ++b;
        }
        while (*a == '0') ++a;
        while (*b == '0') ++b;
        while (std::isdigit(static_cast<unsigned char>(*a)) && std::isdigit(static_cast<unsigned char>(*b))) {
            if (!firstDiff) firstDiff = *a - *b;
            ++a;
            ++b;
        }
        if (std::isdigit(static_cast<unsigned char>(*a))) return 1;
        if (std::isdigit(static_cast<unsigned char>(*b))) return -1;
        if (firstDiff) return firstDiff;
    }
    return 0;
}

inline std::string trim(const std::string &s)
{
    const auto a = s.find_first_not_of(" \t\n");
    if (a == std::string::npos) return {};
    const auto b = s.find_last_not_of(" \t\n");
    return s.substr(a, b - a + 1);
}

inline std::vector<std::string> split(const std::string &s, char sep)
{
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) { out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    out.push_back(cur);
    return out;
}
}   // namespace detail

/** <0, 0 or >0, like dpkg --compare-versions. */
inline int compareVersions(const std::string &a, const std::string &b)
{
    struct V { long epoch = 0; std::string upstream, revision; };
    auto parse = [](std::string s) {
        V v;
        s = detail::trim(s);
        const auto colon = s.find(':');
        if (colon != std::string::npos) {
            v.epoch = std::strtol(s.substr(0, colon).c_str(), nullptr, 10);
            s = s.substr(colon + 1);
        }
        const auto dash = s.rfind('-');
        if (dash != std::string::npos) {
            v.revision = s.substr(dash + 1);
            s = s.substr(0, dash);
        }
        v.upstream = s;
        return v;
    };
    const V x = parse(a), y = parse(b);
    if (x.epoch != y.epoch) return x.epoch < y.epoch ? -1 : 1;
    if (const int r = detail::verrevcmp(x.upstream.c_str(), y.upstream.c_str())) return r;
    return detail::verrevcmp(x.revision.c_str(), y.revision.c_str());
}

/** Does @version meet "@op @wanted"? (<<, <=, =, >=, >>, and the old < and >) */
inline bool satisfies(const std::string &version, const std::string &op, const std::string &wanted)
{
    if (op.empty()) return true;
    const int c = compareVersions(version, wanted);
    if (op == "<<") return c < 0;
    if (op == "<=" || op == "<") return c <= 0;
    if (op == "=") return c == 0;
    if (op == ">=" || op == ">") return c >= 0;
    if (op == ">>") return c > 0;
    return false;
}

/** One alternative of a dependency: "libfoo1:any (>= 2.0)" */
struct Relation
{
    std::string name, op, version;
    std::string text() const { return op.empty() ? name : name + " (" + op + " " + version + ")"; }
};

/** "a (>= 1), b | c" -> clauses of alternatives; architecture qualifiers dropped. */
inline std::vector<std::vector<Relation>> parseRelations(const std::string &field)
{
    std::vector<std::vector<Relation>> out;
    for (const std::string &clauseText : detail::split(field, ',')) {
        std::vector<Relation> clause;
        for (const std::string &altText : detail::split(clauseText, '|')) {
            std::string s = detail::trim(altText);
            if (s.empty()) continue;
            Relation r;
            const auto paren = s.find('(');
            std::string name = detail::trim(s.substr(0, paren));
            // "[amd64]" and "<!nocheck>" only appear in source packages; drop them anyway
            name = name.substr(0, name.find_first_of(" [<"));
            const auto colon = name.find(':');
            if (colon != std::string::npos) name.resize(colon);
            r.name = name;
            if (paren != std::string::npos) {
                const auto close = s.find(')', paren);
                std::string inside = detail::trim(s.substr(paren + 1, close == std::string::npos ? std::string::npos : close - paren - 1));
                size_t i = 0;
                while (i < inside.size() && (inside[i] == '<' || inside[i] == '>' || inside[i] == '=')) ++i;
                r.op = inside.substr(0, i);
                r.version = detail::trim(inside.substr(i));
            }
            if (!r.name.empty()) clause.push_back(r);
        }
        if (!clause.empty()) out.push_back(clause);
    }
    return out;
}
}   // namespace zirah::deb
