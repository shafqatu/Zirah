#include "advert.h"

#include <openssl/evp.h>

#include <algorithm>

namespace earbuds
{
namespace
{
bool aes(const uint8_t *key, const uint8_t *in, uint8_t *to, bool encrypt)
{
    EVP_CIPHER_CTX *c = EVP_CIPHER_CTX_new();
    if (!c) return false;
    int n = 0;
    const bool ok = EVP_CipherInit_ex(c, EVP_aes_128_ecb(), nullptr, key, nullptr, encrypt) == 1 && EVP_CIPHER_CTX_set_padding(c, 0) == 1
                 && EVP_CipherUpdate(c, to, &n, in, 16) == 1 && n == 16;
    EVP_CIPHER_CTX_free(c);
    return ok;
}
Charge exact(uint8_t v)
{
    const int l = v & 0x7f;
    return l <= 100 ? Charge{l, bool(v & 0x80)} : Charge{};
}
}

std::optional<Advert> readAdvert(View d)
{
    if (d.size() < 11 || d[0] != 0x07) return {};
    Advert a;
    a.product = uint16_t(d[3] | d[4] << 8);
    a.pairing = d[2] == 0x00;
    if (a.pairing) return a;
    if (d.size() < 27) return {};
    const uint8_t status = d[5];
    a.leftFirst = status & 0x20;
    a.inCase = status & 0x40;
    // The lid is known only to a bud lying in the case
    a.lid = !a.inCase ? Advert::Unknown : d[8] & 0x08 ? Advert::Closed : Advert::Open;
    a.lidCount = d[8] & 0x07;
    if (const int tens = d[7] & 15; tens <= 10) a.box = {tens * 10, bool(d[7] & 0x40)};
    switch (d[10]) {
    case 0x00: a.busy = Advert::Free; break;
    case 0x04: a.busy = Advert::Idle; break;
    case 0x05: a.busy = Advert::Music; break;
    case 0x06: case 0x07: case 0x09: a.busy = Advert::Call; break;
    default: a.busy = Advert::Other;
    }
    std::copy_n(d.begin() + 11, 16, a.sealed.begin());
    return a;
}

std::optional<Charges> openAdvert(const Advert &a, View key, bool headset)
{
    std::array<uint8_t, 16> p{};
    if (a.pairing || key.size() != 16 || !aes(key.data(), a.sealed.data(), p.data(), false)) return {};
    Charges c;
    if (headset) { c.one = exact(p[1]); return c; }
    c.left = exact(a.leftFirst ? p[1] : p[2]);
    c.right = exact(a.leftFirst ? p[2] : p[1]);
    c.box = exact(p[3]);
    if (c.box.level == 0 && !a.inCase) c.box = {};      // only a bud in the case can read it
    return c;
}

bool isFrom(std::string_view address, View irk)
{
    if (irk.size() != 16 || address.size() != 17) return false;
    std::array<uint8_t, 6> a{};
    for (size_t i = 0; i < 6; ++i) {
        int v = 0;
        for (size_t j = 0; j < 2; ++j) {
            const char ch = address[i * 3 + j];
            const int x = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : -1;
            if (x < 0) return false;
            v = v * 16 + x;
        }
        a[i] = uint8_t(v);
    }
    if ((a[0] & 0xc0) != 0x40) return false;            // not a changing address at all
    std::array<uint8_t, 16> key{}, block{}, made{};
    std::reverse_copy(irk.begin(), irk.end(), key.begin());
    std::copy_n(a.begin(), 3, block.begin() + 13);
    return aes(key.data(), block.data(), made.data(), true) && std::equal(a.begin() + 3, a.end(), made.begin() + 13);
}
}
