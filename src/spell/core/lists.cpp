#include "lists.h"

#include <QByteArray>
#include <QDir>
#include <QFile>

#include <cerrno>
#include <dlfcn.h>
#include <iconv.h>

namespace zirah::spell
{
namespace
{

// ---- hunspell's C interface (hunspell/hunspell.h, 1.7) ------------------------
struct Hunhandle;
struct HunspellApi
{
    Hunhandle *(*create)(const char *aff, const char *dic) = nullptr;
    void (*destroy)(Hunhandle *) = nullptr;
    int (*spell)(Hunhandle *, const char *) = nullptr;
    char *(*encoding)(Hunhandle *) = nullptr;
    int (*suggest)(Hunhandle *, char ***, const char *) = nullptr;
    void (*freeList)(Hunhandle *, char ***, int) = nullptr;
    bool ok = false;
};

const HunspellApi &hunspellApi()
{
    static const HunspellApi api = [] {
        HunspellApi a;
        void *lib = ::dlopen("libhunspell-1.7.so.0", RTLD_NOW | RTLD_LOCAL);
        if (!lib) return a;
        a.create = reinterpret_cast<decltype(a.create)>(::dlsym(lib, "Hunspell_create"));
        a.destroy = reinterpret_cast<decltype(a.destroy)>(::dlsym(lib, "Hunspell_destroy"));
        a.spell = reinterpret_cast<decltype(a.spell)>(::dlsym(lib, "Hunspell_spell"));
        a.encoding = reinterpret_cast<decltype(a.encoding)>(::dlsym(lib, "Hunspell_get_dic_encoding"));
        a.suggest = reinterpret_cast<decltype(a.suggest)>(::dlsym(lib, "Hunspell_suggest"));
        a.freeList = reinterpret_cast<decltype(a.freeList)>(::dlsym(lib, "Hunspell_free_list"));
        a.ok = a.create && a.destroy && a.spell && a.encoding && a.suggest && a.freeList;
        return a;
    }();
    return api;
}

/** Text in a list's own encoding (most are UTF-8; some older ones ISO 8859-x). */
class Recode
{
public:
    explicit Recode(const QByteArray &encoding)
    {
        const QByteArray e = encoding.trimmed().toUpper();
        m_utf8 = e.isEmpty() || e == "UTF-8" || e == "UTF8";
        if (!m_utf8) {
            m_to = ::iconv_open(e.constData(), "UTF-8");
            m_from = ::iconv_open("UTF-8", e.constData());
        }
    }
    ~Recode()
    {
        if (m_to != iconv_t(-1)) ::iconv_close(m_to);
        if (m_from != iconv_t(-1)) ::iconv_close(m_from);
    }
    Recode(const Recode &) = delete;
    Recode &operator=(const Recode &) = delete;
    /** False: the word has letters the list's encoding can't hold (so it isn't in it). */
    bool to(const QString &text, QByteArray *out) const
    {
        const QByteArray utf8 = text.toUtf8();
        if (m_utf8) { *out = utf8; return true; }
        return convert(m_to, utf8, out);
    }
    QString from(const char *text) const
    {
        if (m_utf8) return QString::fromUtf8(text);
        QByteArray out;
        return convert(m_from, QByteArray(text), &out) ? QString::fromUtf8(out) : QString();
    }

private:
    static bool convert(iconv_t cd, const QByteArray &in, QByteArray *out)
    {
        if (cd == iconv_t(-1)) return false;
        ::iconv(cd, nullptr, nullptr, nullptr, nullptr);
        out->resize(in.size() * 4 + 8);
        char *src = const_cast<char *>(in.constData());
        size_t left = size_t(in.size());
        char *dst = out->data();
        size_t room = size_t(out->size());
        if (::iconv(cd, &src, &left, &dst, &room) == size_t(-1)) return false;
        out->resize(out->size() - int(room));
        return true;
    }
    bool m_utf8 = true;
    iconv_t m_to = iconv_t(-1), m_from = iconv_t(-1);
};

class HunspellList : public WordList
{
public:
    HunspellList(Hunhandle *h) : m_h(h), m_code(QByteArray(hunspellApi().encoding(h))) {}
    ~HunspellList() override { hunspellApi().destroy(m_h); }
    bool knows(const QString &word) override
    {
        QByteArray w;
        if (!m_code.to(word, &w)) return false;
        if (hunspellApi().spell(m_h, w.constData()) != 0) return true;
        // Typed with the typographic apostrophe (don’t), listed with the plain one
        if (word.contains(QChar(0x2019))) {
            QString plain = word;
            plain.replace(QChar(0x2019), u'\'');
            return m_code.to(plain, &w) && hunspellApi().spell(m_h, w.constData()) != 0;
        }
        return false;
    }
    QStringList suggest(const QString &word, int most) override
    {
        QByteArray w;
        if (!m_code.to(word, &w)) return {};
        char **list = nullptr;
        const int n = hunspellApi().suggest(m_h, &list, w.constData());
        QStringList out;
        for (int i = 0; i < n && out.size() < most; ++i) {
            const QString s = m_code.from(list[i]);
            if (!s.isEmpty() && !out.contains(s)) out << s;
        }
        if (list) hunspellApi().freeList(m_h, &list, n);
        return out;
    }

private:
    Hunhandle *m_h;
    Recode m_code;
};

// ---- Voikko's C interface (libvoikko/voikko.h) -------------------------------
struct VoikkoHandle;
struct VoikkoApi
{
    VoikkoHandle *(*init)(const char **error, const char *lang, const char *path) = nullptr;
    void (*terminate)(VoikkoHandle *) = nullptr;
    int (*spell)(VoikkoHandle *, const char *) = nullptr;
    char **(*suggest)(VoikkoHandle *, const char *) = nullptr;
    void (*freeList)(char **) = nullptr;
    bool ok = false;
};

const VoikkoApi &voikkoApi()
{
    static const VoikkoApi api = [] {
        VoikkoApi a;
        void *lib = ::dlopen("libvoikko.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!lib) return a;
        a.init = reinterpret_cast<decltype(a.init)>(::dlsym(lib, "voikkoInit"));
        a.terminate = reinterpret_cast<decltype(a.terminate)>(::dlsym(lib, "voikkoTerminate"));
        a.spell = reinterpret_cast<decltype(a.spell)>(::dlsym(lib, "voikkoSpellCstr"));
        a.suggest = reinterpret_cast<decltype(a.suggest)>(::dlsym(lib, "voikkoSuggestCstr"));
        a.freeList = reinterpret_cast<decltype(a.freeList)>(::dlsym(lib, "voikkoFreeCstrArray"));
        a.ok = a.init && a.terminate && a.spell && a.suggest && a.freeList;
        return a;
    }();
    return api;
}

class VoikkoList : public WordList
{
public:
    explicit VoikkoList(VoikkoHandle *h) : m_h(h) {}
    ~VoikkoList() override { voikkoApi().terminate(m_h); }
    bool knows(const QString &word) override { return voikkoApi().spell(m_h, word.toUtf8().constData()) == 1; }   // VOIKKO_SPELL_OK
    QStringList suggest(const QString &word, int most) override
    {
        QStringList out;
        if (char **list = voikkoApi().suggest(m_h, word.toUtf8().constData())) {
            for (int i = 0; list[i] && out.size() < most; ++i) out << QString::fromUtf8(list[i]);
            voikkoApi().freeList(list);
        }
        return out;
    }

private:
    VoikkoHandle *m_h;
};

}   // namespace

std::unique_ptr<WordList> WordList::hunspell(const QString &dir, const QString &name)
{
    const QString aff = QDir(dir).filePath(name + QStringLiteral(".aff")), dic = QDir(dir).filePath(name + QStringLiteral(".dic"));
    if (!QFile::exists(aff) || !QFile::exists(dic) || !hunspellApi().ok) return nullptr;
    Hunhandle *h = hunspellApi().create(QFile::encodeName(aff).constData(), QFile::encodeName(dic).constData());
    if (!h) return nullptr;
    return std::make_unique<HunspellList>(h);
}

bool WordList::haveVoikko()
{
    // voikko-fi's morphology; libvoikko itself is in the same pack
    for (const char *d : {"/usr/lib/voikko/5/mor-standard/mor.vfst", "/usr/share/voikko/5/mor-standard/mor.vfst"})
        if (QFile::exists(QLatin1String(d))) return true;
    return false;
}

std::unique_ptr<WordList> WordList::voikko()
{
    if (!haveVoikko() || !voikkoApi().ok) return nullptr;
    const char *error = nullptr;
    VoikkoHandle *h = voikkoApi().init(&error, "fi", nullptr);
    if (!h) return nullptr;
    return std::make_unique<VoikkoList>(h);
}

}   // namespace zirah::spell
