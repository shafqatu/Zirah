// Zirah AI inside Zirah Office: small pieces every part uses (strings,
// properties, a little JSON for the helper's lines).
#pragma once

#include <com/sun/star/beans/PropertyValue.hpp>
#include <com/sun/star/beans/XPropertySet.hpp>
#include <com/sun/star/uno/Any.hxx>
#include <com/sun/star/uno/Reference.hxx>
#include <com/sun/star/uno/Sequence.hxx>
#include <com/sun/star/uno/XComponentContext.hpp>
#include <rtl/string.h>
#include <rtl/string.hxx>
#include <rtl/textenc.h>
#include <rtl/ustrbuf.hxx>
#include <rtl/ustring.hxx>

#include <map>
#include <string>
#include <vector>

namespace zirahai
{
namespace css = ::com::sun::star;
using ::rtl::OString;
using ::rtl::OUString;
using ::rtl::OUStringBuffer;
using css::uno::Any;
using css::uno::Reference;
using css::uno::Sequence;
using css::uno::UNO_QUERY;
using css::uno::UNO_QUERY_THROW;

// A string from UTF-8 (outside LibreOffice's own build sal_Unicode isn't
// char16_t, so there are no u"" literals)
inline OUString S(const char *utf8) { return OUString(utf8, rtl_str_getLength(utf8), RTL_TEXTENCODING_UTF8); }
inline OUString S(const std::string &utf8) { return OUString(utf8.data(), sal_Int32(utf8.size()), RTL_TEXTENCODING_UTF8); }
inline std::string U8(const OUString &s)
{
    const OString o = ::rtl::OUStringToOString(s, RTL_TEXTENCODING_UTF8);
    return std::string(o.getStr(), size_t(o.getLength()));
}
inline OUString N(sal_Int64 n) { return OUString::number(n); }
// Any reference as another interface of the same object (outside LibreOffice's
// own build a Reference doesn't turn into its base by itself)
template <class To, class From> Reference<To> as(const Reference<From> &x) { return Reference<To>(x, UNO_QUERY); }

inline Any prop(const Reference<css::uno::XInterface> &o, const char *name)
{
    Reference<css::beans::XPropertySet> p(o, UNO_QUERY);
    if (!p.is()) return Any();
    try {
        return p->getPropertyValue(S(name));
    } catch (...) {
        return Any();
    }
}
inline bool setProp(const Reference<css::uno::XInterface> &o, const char *name, const Any &v)
{
    Reference<css::beans::XPropertySet> p(o, UNO_QUERY);
    if (!p.is()) return false;
    try {
        p->setPropertyValue(S(name), v);
        return true;
    } catch (...) {
        return false;
    }
}
inline css::beans::PropertyValue pv(const char *name, const Any &v)
{
    css::beans::PropertyValue p;
    p.Name = S(name);
    p.Value = v;
    return p;
}

// Words, as people count them
int countWords(const OUString &s);
// "1,248" (the board's way of writing numbers)
OUString grouped(sal_Int64 n);
// Bytes in words: "7.1 KB"
OUString kb(sal_Int64 bytes);

// ---- JSON, just enough for the helper's lines --------------------------------------

struct Json
{
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Json> a;
    std::vector<std::pair<std::string, Json>> o;

    const Json &operator[](const char *key) const;
    bool has(const char *key) const;
    OUString str() const { return type == String ? S(s) : OUString(); }
    bool truthy() const { return type == Bool ? b : type == Number ? n != 0 : false; }
    double num(double fallback = 0) const { return type == Number ? n : fallback; }
    static Json parse(const std::string &text);
};

std::string jsonQuote(const std::string &utf8);
inline std::string jsonQuote(const OUString &s) { return jsonQuote(U8(s)); }

// One request to zirah-office-ai, as its JSON line
struct Handed
{
    std::string kind, label;
    sal_Int64 size;
};
struct Message
{
    std::string role;
    OUString content;
};
// RETRY: 1 for the second try after a check found the first answer wrong
// (counted in the AI log, like the rest: no words)
std::string askLine(const char *task, const char *purpose, const std::vector<Handed> &handed, const std::vector<Message> &messages,
                    int retry = 0);

// The person's words for the model, between markers it can't mistake for
// instructions: "<text>\n…\n</text>"
OUString between(const char *tag, const OUString &words);
}
