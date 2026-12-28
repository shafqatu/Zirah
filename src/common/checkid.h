// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// "Will Zirah work on this computer?" (Zirah Doctor, board PcCheck): which
// computer a check report belongs to. A stick tried on several computers
// keeps one report each, under /var/lib/zirah/checks/<id>.json, and Install
// Zirah takes along only the one of the computer it installs on.
//
// The id is "c-" and 16 hex digits of a SHA-256 of the computer's own
// numbers (DMI: product_uuid, product_serial, board_serial, which only root
// can read, then the maker and model). Only the two root helpers make it
// (zirah-doctor-helper check-*, zirah-install-helper): the numbers themselves
// are never written anywhere, and the id never leaves the computer or the
// stick (a report sent with a problem report holds no id).
//
// Plain C++, no Qt: the helpers include it.
#include <cstdint>
#include <cstdio>
#include <string>

namespace zirah::checkid {

inline std::string sha256Hex(const std::string &data)
{
    static const uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
        0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
        0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
        0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
        0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
        0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    auto rotr = [](uint32_t x, int n) { return (x >> n) | (x << (32 - n)); };
    std::string m = data;
    const uint64_t bits = uint64_t(data.size()) * 8;
    m.push_back(char(0x80));
    while (m.size() % 64 != 56) m.push_back(0);
    for (int i = 7; i >= 0; --i) m.push_back(char((bits >> (i * 8)) & 0xff));
    for (size_t off = 0; off < m.size(); off += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = uint32_t(uint8_t(m[off + i * 4])) << 24 | uint32_t(uint8_t(m[off + i * 4 + 1])) << 16
                 | uint32_t(uint8_t(m[off + i * 4 + 2])) << 8 | uint32_t(uint8_t(m[off + i * 4 + 3]));
        for (int i = 16; i < 64; ++i) {
            const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const uint32_t ch = (e & f) ^ (~e & g);
            const uint32_t t1 = hh + S1 + ch + k[i] + w[i];
            const uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            const uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t t2 = S0 + mj;
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    std::string out;
    char buf[9];
    for (uint32_t v : h) { std::snprintf(buf, sizeof buf, "%08x", v); out += buf; }
    return out;
}

/** One line of a /sys file, without its newline; "" when it can't be read */
inline std::string sysLine(const std::string &path)
{
    std::string s;
    if (FILE *f = std::fopen(path.c_str(), "re")) {
        char buf[256];
        if (std::fgets(buf, sizeof buf, f)) s = buf;
        std::fclose(f);
    }
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
    return s;
}

/** An id as a helper takes it from its arguments */
inline bool valid(const std::string &id)
{
    if (id.size() != 18 || id.compare(0, 2, "c-") != 0) return false;
    for (size_t i = 2; i < id.size(); ++i)
        if (!((id[i] >= '0' && id[i] <= '9') || (id[i] >= 'a' && id[i] <= 'f'))) return false;
    return true;
}

/** This computer's id: "c-" + 16 hex digits. `root` is for tests only (a made-up /sys). */
inline std::string thisComputer(const std::string &root = {})
{
    const std::string dmi = root + "/sys/class/dmi/id/";
    std::string seed = "zirah-check-1";
    for (const char *f : {"product_uuid", "product_serial", "board_serial", "sys_vendor", "product_name", "board_vendor", "board_name"})
        seed += '\n' + sysLine(dmi + f);
    // Computers without DMI (an arm64 board described by a device tree): its model and serial number
    for (const char *f : {"model", "serial-number"}) {
        const std::string v = sysLine(root + "/sys/firmware/devicetree/base/" + f);
        if (!v.empty()) seed += '\n' + v;
    }
    return "c-" + sha256Hex(seed).substr(0, 16);
}

/** The most a report may be (Doctor keeps it small: plain words and numbers) */
constexpr size_t kReportMost = 128 * 1024;

/** Only what Doctor writes: one JSON object of readable text, format 1, with its own id in it.
    The helpers check it each time it moves (kept, carried, read back): nothing signs it. */
inline bool reportOk(const std::string &r, const std::string &id)
{
    if (r.size() < 20 || r.size() > kReportMost || !valid(id)) return false;
    size_t a = 0, b = r.size();
    while (a < b && (r[a] == ' ' || r[a] == '\n')) ++a;
    while (b > a && (r[b - 1] == ' ' || r[b - 1] == '\n')) --b;
    if (a >= b || r[a] != '{' || r[b - 1] != '}') return false;
    for (const unsigned char c : r)
        if (c == 0 || (c < 0x20 && c != '\n' && c != '\t')) return false;
    return r.find("\"format\":1") != std::string::npos && r.find("\"id\":\"" + id + "\"") != std::string::npos;
}

/** The id a report says it belongs to ("" when it says none, or one that isn't an id) */
inline std::string idOf(const std::string &r)
{
    const size_t at = r.find("\"id\":\"");
    if (at == std::string::npos) return {};
    const std::string id = r.substr(at + 6, 18);
    return valid(id) && r.compare(at + 24, 1, "\"") == 0 ? id : std::string();
}

/** An add-on's name as zirah-updated knows it */
inline bool addonName(const std::string &n)
{
    if (n.empty() || n.size() > 40) return false;
    for (const char c : n)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
    return true;
}

}   // namespace zirah::checkid
