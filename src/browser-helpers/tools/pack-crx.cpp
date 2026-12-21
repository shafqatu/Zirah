// zirah-pack-crx: packs a Chrome-type browser extension (a zip) into a CRX3
// file signed with an RSA key, at build time. Not installed.
//
//   zirah-pack-crx KEY.pem IN.zip OUT.crx OUT.id
//       KEY.pem made first (RSA-2048, PKCS#8, mode 0600) when it doesn't exist;
//       OUT.id gets the extension id (32 letters a-p), which the browser
//       derives from the key: the same key always gives the same id.
//   zirah-pack-crx --id KEY.pem      prints the id
//
// The CRX3 format (Chromium's components/crx_file/crx3.proto):
//   "Cr24", version 3 (LE32), header length (LE32), CrxFileHeader, the zip
//   CrxFileHeader { repeated AsymmetricKeyProof sha256_with_rsa = 2;
//                   bytes signed_header_data = 10000; }
//   AsymmetricKeyProof { bytes public_key = 1; bytes signature = 2; }
//   signed_header_data = SignedData { bytes crx_id = 1; }   (first 16 bytes of SHA-256 of the key)
//   signature: RSA PKCS#1 v1.5 with SHA-256 over
//     "CRX3 SignedData\0" + LE32(len(signed_header_data)) + signed_header_data + the zip
// Such a signature is deterministic: the same key and zip give the same file.
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <sys/stat.h>
#include <vector>

namespace
{
using Bytes = std::vector<unsigned char>;

[[noreturn]] void die(const std::string &what)
{
    std::fprintf(stderr, "zirah-pack-crx: %s\n", what.c_str());
    std::exit(1);
}

bool readFile(const std::string &path, Bytes *out)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out->assign(std::istreambuf_iterator<char>(f), {});
    return true;
}

void writeFile(const std::string &path, const Bytes &data)
{
    const std::string tmp = path + ".new";
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char *>(data.data()), std::streamsize(data.size()));
    f.close();
    if (!f || std::rename(tmp.c_str(), path.c_str()) != 0) die("can't write " + path);
}

void varint(Bytes &out, unsigned long long v)
{
    while (v >= 0x80) {
        out.push_back(static_cast<unsigned char>(v | 0x80));
        v >>= 7;
    }
    out.push_back(static_cast<unsigned char>(v));
}

void bytesField(Bytes &out, unsigned field, const Bytes &value)
{
    varint(out, (static_cast<unsigned long long>(field) << 3) | 2);
    varint(out, value.size());
    out.insert(out.end(), value.begin(), value.end());
}

void le32(Bytes &out, unsigned v)
{
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<unsigned char>(v >> (8 * i)));
}

EVP_PKEY *loadOrMakeKey(const std::string &path, bool make)
{
    if (FILE *f = std::fopen(path.c_str(), "rb")) {
        EVP_PKEY *key = PEM_read_PrivateKey(f, nullptr, nullptr, nullptr);
        std::fclose(f);
        if (!key) die("can't read the key " + path);
        if (EVP_PKEY_get_base_id(key) != EVP_PKEY_RSA) die(path + " isn't an RSA key (Chrome-type browsers derive an extension's id from an RSA key)");
        return key;
    }
    if (!make) die("no key at " + path);
    EVP_PKEY *key = EVP_RSA_gen(2048);
    if (!key) die("can't make a key");
    const std::string tmp = path + ".new";
    const mode_t old = ::umask(077);
    FILE *f = std::fopen(tmp.c_str(), "wb");
    ::umask(old);
    if (!f || !PEM_write_PrivateKey(f, key, nullptr, nullptr, 0, nullptr, nullptr) || std::fclose(f) != 0
        || std::rename(tmp.c_str(), path.c_str()) != 0)
        die("can't write the key " + path);
    std::fprintf(stderr, "zirah-pack-crx: made a new key, %s (keep it: the extension's id comes from it)\n", path.c_str());
    return key;
}

Bytes publicKeyDer(EVP_PKEY *key)
{
    unsigned char *der = nullptr;
    const int n = i2d_PUBKEY(key, &der);
    if (n <= 0) die("can't encode the public key");
    Bytes out(der, der + n);
    OPENSSL_free(der);
    return out;
}

Bytes sha256(const Bytes &data)
{
    Bytes out(32);
    unsigned len = 0;
    if (!EVP_Digest(data.data(), data.size(), out.data(), &len, EVP_sha256(), nullptr) || len != 32) die("SHA-256 failed");
    return out;
}

Bytes crxId(const Bytes &spki)
{
    Bytes h = sha256(spki);
    h.resize(16);
    return h;
}

std::string idText(const Bytes &crxId)
{
    std::string s;
    for (unsigned char b : crxId) {
        s += char('a' + (b >> 4));
        s += char('a' + (b & 15));
    }
    return s;
}

Bytes sign(EVP_PKEY *key, const Bytes &message)
{
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    EVP_PKEY_CTX *pctx = nullptr;
    size_t len = 0;
    Bytes sig;
    if (!ctx || EVP_DigestSignInit(ctx, &pctx, EVP_sha256(), nullptr, key) != 1
        || EVP_PKEY_CTX_set_rsa_padding(pctx, RSA_PKCS1_PADDING) != 1
        || EVP_DigestSign(ctx, nullptr, &len, message.data(), message.size()) != 1)
        die("can't sign");
    sig.resize(len);
    if (EVP_DigestSign(ctx, sig.data(), &len, message.data(), message.size()) != 1) die("can't sign");
    sig.resize(len);
    EVP_MD_CTX_free(ctx);
    return sig;
}
}

int main(int argc, char *argv[])
{
    if (argc == 3 && std::strcmp(argv[1], "--id") == 0) {
        EVP_PKEY *key = loadOrMakeKey(argv[2], false);
        std::printf("%s\n", idText(crxId(publicKeyDer(key))).c_str());
        EVP_PKEY_free(key);
        return 0;
    }
    if (argc != 5) {
        std::fputs("usage: zirah-pack-crx KEY.pem IN.zip OUT.crx OUT.id | --id KEY.pem\n", stderr);
        return 2;
    }
    EVP_PKEY *key = loadOrMakeKey(argv[1], true);
    Bytes zip;
    if (!readFile(argv[2], &zip) || zip.size() < 4 || std::memcmp(zip.data(), "PK", 2) != 0) die(std::string("not a zip: ") + argv[2]);

    const Bytes spki = publicKeyDer(key);
    const Bytes id = crxId(spki);
    Bytes signedData;
    bytesField(signedData, 1, id);

    Bytes message;
    static const char kMagic[] = "CRX3 SignedData";
    message.insert(message.end(), kMagic, kMagic + sizeof kMagic);   // with its NUL
    le32(message, unsigned(signedData.size()));
    message.insert(message.end(), signedData.begin(), signedData.end());
    message.insert(message.end(), zip.begin(), zip.end());
    const Bytes signature = sign(key, message);

    Bytes proof;
    bytesField(proof, 1, spki);
    bytesField(proof, 2, signature);
    Bytes header;
    bytesField(header, 2, proof);
    bytesField(header, 10000, signedData);

    Bytes crx{'C', 'r', '2', '4'};
    le32(crx, 3);
    le32(crx, unsigned(header.size()));
    crx.insert(crx.end(), header.begin(), header.end());
    crx.insert(crx.end(), zip.begin(), zip.end());
    writeFile(argv[3], crx);
    const std::string text = idText(id) + "\n";
    writeFile(argv[4], Bytes(text.begin(), text.end()));
    EVP_PKEY_free(key);
    return 0;
}
