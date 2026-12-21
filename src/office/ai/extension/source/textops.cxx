#include "textops.hxx"

#include <com/sun/star/datatransfer/DataFlavor.hpp>
#include <com/sun/star/datatransfer/UnsupportedFlavorException.hpp>
#include <com/sun/star/datatransfer/XTransferable.hpp>
#include <com/sun/star/datatransfer/clipboard/SystemClipboard.hpp>
#include <com/sun/star/datatransfer/clipboard/XClipboard.hpp>
#include <com/sun/star/document/XUndoManagerSupplier.hpp>
#include <com/sun/star/frame/DispatchHelper.hpp>
#include <com/sun/star/frame/XDispatchHelper.hpp>
#include <com/sun/star/frame/XDispatchProvider.hpp>
#include <com/sun/star/frame/XFrame.hpp>
#include <com/sun/star/text/XRedline.hpp>
#include <com/sun/star/view/XSelectionSupplier.hpp>
#include <cppuhelper/implbase1.hxx>

#include <algorithm>
#include <set>

using namespace ::com::sun::star;

namespace zirahai
{
const char *const kAuthor = "Professor (Zirah AI)";

Reference<document::XUndoManager> undoManager(const Reference<frame::XModel> &model)
{
    Reference<document::XUndoManagerSupplier> s(model, UNO_QUERY);
    return s.is() ? s->getUndoManager() : nullptr;
}

RecordOff::RecordOff(const Reference<frame::XModel> &model) : m_doc(model, UNO_QUERY), m_model(model)
{
    // Writer lays out what changed once, when the controllers are unlocked:
    // with the change marks already there (else the first line can show
    // without them until it's laid out again)
    if (m_model.is()) m_model->lockControllers();
    if (!m_doc.is()) return;
    try {
        m_doc->getPropertyValue(S("RecordChanges")) >>= m_was;
        if (m_was) m_doc->setPropertyValue(S("RecordChanges"), Any(false));
    } catch (...) {
        m_doc.clear();
    }
}

RecordOff::~RecordOff()
{
    if (m_doc.is() && m_was) {
        try {
            m_doc->setPropertyValue(S("RecordChanges"), Any(true));
        } catch (...) {
        }
    }
    if (m_model.is()) {
        try {
            m_model->unlockControllers();
        } catch (...) {
        }
    }
}

UndoLock::UndoLock(const Reference<frame::XModel> &model) : m_undo(undoManager(model))
{
    if (m_undo.is()) m_undo->lock();
}

UndoLock::~UndoLock()
{
    if (m_undo.is()) {
        try {
            m_undo->unlock();
        } catch (...) {
        }
    }
}

OUString cleanForDocument(const OUString &answer)
{
    // Lines, without Markdown's marks
    std::vector<OUString> lines;
    sal_Int32 i = 0;
    // (the markers the person's words came in, if it wrote them back)
    const OUString a = answer.replaceAll(S("\r\n"), S("\n")).replaceAll(S("\r"), S("\n")).replaceAll(S("<text>"), OUString()).replaceAll(S("</text>"), OUString());
    while (i <= a.getLength()) {
        sal_Int32 nl = a.indexOf('\n', i);
        if (nl < 0) nl = a.getLength();
        OUString line = a.copy(i, nl - i);
        // "## Heading" and "**bold**"
        sal_Int32 h = 0;
        while (h < line.getLength() && line[h] == '#') ++h;
        if (h > 0 && h < line.getLength() && line[h] == ' ') line = line.copy(h + 1);
        line = line.replaceAll(S("**"), OUString()).replaceAll(S("__"), OUString());
        lines.push_back(line.trim());
        i = nl + 1;
    }
    // Paragraphs: an empty line (or more) between them; single breaks kept as paragraphs too
    OUStringBuffer out;
    bool pendingBreak = false;
    for (const OUString &l : lines) {
        if (l.isEmpty()) {
            if (out.getLength()) pendingBreak = true;
            continue;
        }
        if (out.getLength()) out.append(sal_Unicode('\r'));
        pendingBreak = false;
        out.append(l);
    }
    (void)pendingBreak;
    OUString s = out.makeStringAndClear().trim();
    // Quotes around everything
    if (s.getLength() > 2) {
        const sal_Unicode f = s[0], l = s[s.getLength() - 1];
        if ((f == '"' && l == '"') || (f == 0x201C && l == 0x201D)) s = s.copy(1, s.getLength() - 2).trim();
        // Small models put a whole draft in [brackets]; brackets are for facts it wasn't given
        else if (f == '[' && l == ']' && s.indexOf(']') == s.getLength() - 1) s = s.copy(1, s.getLength() - 2).trim();
    }
    return s;
}

Reference<text::XTextCursor> writeMarked(const Reference<text::XText> &text, const Reference<text::XTextRange> &at, const OUString &cleaned)
{
    Reference<text::XTextCursor> cur = text->createTextCursorByRange(at);
    cur->collapseToStart();
    // setString selects what it wrote (Writer: SwUnoCursorHelper::SetString)
    cur->setString(cleaned);
    if (cur->isCollapsed() && cleaned.getLength() > 0) cur->goLeft(sal_Int16(std::min<sal_Int32>(cleaned.getLength(), 32767)), true);
    Sequence<beans::PropertyValue> props(1);
    props.getArray()[0] = pv("RedlineAuthor", Any(S(kAuthor)));
    Reference<text::XRedline>(cur, UNO_QUERY_THROW)->makeRedline(S("Insert"), props);
    return cur;
}

void markDeleted(const Reference<text::XTextRange> &range)
{
    Sequence<beans::PropertyValue> props(1);
    props.getArray()[0] = pv("RedlineAuthor", Any(S(kAuthor)));
    Reference<text::XRedline> r(range, UNO_QUERY);
    if (!r.is()) {
        Reference<text::XTextCursor> c = range->getText()->createTextCursorByRange(range);
        r.set(c, UNO_QUERY);
    }
    if (r.is()) r->makeRedline(S("Delete"), props);
}

namespace
{
void runOnSelection(const Reference<frame::XFrame> &frame, const Reference<uno::XComponentContext> &ctx, const Reference<text::XTextRange> &range,
                    const char *command)
{
    if (!frame.is() || !range.is()) return;
    Reference<view::XSelectionSupplier> sel(frame->getController(), UNO_QUERY);
    if (!sel.is()) return;
    sel->select(Any(range));
    Reference<frame::XDispatchHelper> h = frame::DispatchHelper::create(ctx);
    Reference<frame::XDispatchProvider> p(frame, UNO_QUERY);
    h->executeDispatch(p, S(command), S(""), 0, Sequence<beans::PropertyValue>());
    // The cursor goes behind it again
    Reference<text::XTextCursor> end = range->getText()->createTextCursorByRange(range->getEnd());
    sel->select(Any(Reference<text::XTextRange>(end, UNO_QUERY)));
}
}

void acceptChanges(const Reference<frame::XFrame> &frame, const Reference<uno::XComponentContext> &ctx, const Reference<text::XTextRange> &range)
{
    try {
        runOnSelection(frame, ctx, range, ".uno:AcceptTrackedChange");
    } catch (...) {
    }
}

void rejectChanges(const Reference<frame::XFrame> &frame, const Reference<uno::XComponentContext> &ctx, const Reference<text::XTextRange> &range)
{
    try {
        runOnSelection(frame, ctx, range, ".uno:RejectTrackedChange");
    } catch (...) {
    }
}

// ---- Names, numbers and dates ---------------------------------------------------------

namespace
{
bool isDigit(sal_Unicode c) { return c >= '0' && c <= '9'; }
bool isUpper(sal_Unicode c) { return (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7); }
bool isLetter(sal_Unicode c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c < 0x250 && c != 0xD7 && c != 0xF7); }

// Numbers written as words ("Three days", "a second stage"); not in a
// translation, where they become other words
const char *const kNumberWords[] = {"zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve",
                                    "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen", "twenty", "thirty",
                                    "forty", "fifty", "sixty", "seventy", "eighty", "ninety", "hundred", "thousand", "million", "billion",
                                    "dozen", "half", "twice", "double", "triple", "first", "second", "third", "fourth", "fifth", "sixth",
                                    "seventh", "eighth", "ninth", "tenth", "eleventh", "twelfth", "once", "both", "none"};
// Days and months are names even when they start a sentence
const char *const kDateWords[] = {"Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday", "January", "February",
                                  "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};

bool oneOf(const OUString &w, const char *const *list, size_t n, bool ignoreCase)
{
    for (size_t k = 0; k < n; ++k)
        if (ignoreCase ? w.equalsIgnoreAsciiCaseAscii(list[k]) : w.equalsAscii(list[k])) return true;
    return false;
}

// "4,200", "7 pm", "31.12.2026", "€9,800": the digits with their separators, no trailing dot or comma
std::vector<OUString> numbers(const OUString &s, bool words)
{
    std::vector<OUString> out;
    sal_Int32 i = 0;
    while (i < s.getLength()) {
        if (words && isLetter(s[i]) && (i == 0 || !isLetter(s[i - 1]))) {
            sal_Int32 j = i;
            while (j < s.getLength() && isLetter(s[j])) ++j;
            const OUString w = s.copy(i, j - i);
            if (oneOf(w, kNumberWords, std::size(kNumberWords), true)) out.push_back(w.toAsciiLowerCase());
            i = j;
            continue;
        }
        if (!isDigit(s[i])) {
            ++i;
            continue;
        }
        sal_Int32 j = i;
        auto groupSep = [](sal_Unicode c) { return c == 0xA0 || c == 0x202F || c == 0x2009; };
        while (j < s.getLength() && (isDigit(s[j]) || ((s[j] == ',' || s[j] == '.' || s[j] == ':' || s[j] == '/' || groupSep(s[j])) && j + 1 < s.getLength() && isDigit(s[j + 1]))))
            ++j;
        // "4,200", "4.200" and "4 200" are one number: a separator before
        // exactly three digits groups thousands; any other stays ("3.5", "31.12")
        OUStringBuffer n;
        for (sal_Int32 k = i; k < j; ++k) {
            const sal_Unicode c = s[k];
            if (c == ',' || c == '.' || groupSep(c)) {
                sal_Int32 digits = 0;
                while (k + 1 + digits < j && isDigit(s[k + 1 + digits])) ++digits;
                if (digits == 3) continue;
                n.append(c == ',' ? sal_Unicode('.') : c);   // a decimal comma is a point
                continue;
            }
            n.append(c);
        }
        out.push_back(n.makeStringAndClear());
        i = j;
    }
    return out;
}

// Words starting with a capital that don't start a sentence
std::vector<OUString> names(const OUString &s)
{
    std::vector<OUString> out;
    bool sentenceStart = true;
    sal_Int32 i = 0;
    while (i < s.getLength()) {
        const sal_Unicode c = s[i];
        if (!isLetter(c)) {
            if (c == '.' || c == '!' || c == '?' || c == '\r' || c == '\n' || c == ':') sentenceStart = true;
            ++i;
            continue;
        }
        sal_Int32 j = i;
        while (j < s.getLength() && (isLetter(s[j]) || s[j] == '\'' || s[j] == '-')) ++j;
        const OUString w = s.copy(i, j - i);
        if ((!sentenceStart || oneOf(w, kDateWords, std::size(kDateWords), false)) && isUpper(c) && w.getLength() > 1 && w != "I")
            out.push_back(w);
        sentenceStart = false;
        i = j;
    }
    return out;
}
}

FactCheck checkFacts(const OUString &original, const OUString &rewritten, bool namesToo)
{
    FactCheck f;
    std::vector<OUString> before = numbers(original, namesToo), after = numbers(rewritten, namesToo);
    std::set<OUString> b(before.begin(), before.end()), a(after.begin(), after.end());
    for (const OUString &n : b) (a.count(n) ? f.kept : f.missing).push_back(n);
    for (const OUString &n : a)
        if (!b.count(n)) f.added.push_back(n);
    if (namesToo) {
        std::vector<OUString> nb = names(original);
        const OUString lower = rewritten;
        std::set<OUString> seen;
        for (const OUString &n : nb) {
            if (seen.count(n)) continue;
            seen.insert(n);
            if (rewritten.indexOf(n) < 0) f.missing.push_back(n);
        }
    }
    return f;
}

OUString FactCheck::summary() const
{
    auto join = [](const std::vector<OUString> &v) {
        OUStringBuffer b;
        for (size_t i = 0; i < v.size() && i < 6; ++i) {
            if (i) b.append(S(" · "));
            b.append(v[i]);
        }
        if (v.size() > 6) b.append(S(" …"));
        return b.makeStringAndClear();
    };
    if (clean()) return kept.empty() ? OUString() : S("Numbers kept: ") + join(kept);
    OUStringBuffer b;
    b.append(S("Check before you keep it: "));
    if (!missing.empty()) b.append(S("not in the new text: ") + join(missing));
    if (!missing.empty() && !added.empty()) b.append(S("; "));
    if (!added.empty()) b.append(S("new numbers: ") + join(added));
    return b.makeStringAndClear();
}

// ---- Rewrites ---------------------------------------------------------------------------

namespace
{
int shortTarget(int words) { return std::max(1, int(words * 2.0 / 3.0 + 0.5)); }

OUString quoted(const std::vector<OUString> &v)
{
    OUStringBuffer b;
    for (size_t i = 0; i < v.size() && i < 4; ++i) {
        if (i) b.append(S(", "));
        b.append(S("“") + v[i] + S("”"));
    }
    return b.makeStringAndClear();
}

// The words, lower case, letters only
std::set<OUString> wordSet(const OUString &s, bool skipCapitals)
{
    std::set<OUString> out;
    sal_Int32 i = 0;
    while (i < s.getLength()) {
        if (!isLetter(s[i])) {
            ++i;
            continue;
        }
        sal_Int32 j = i;
        while (j < s.getLength() && isLetter(s[j])) ++j;
        const OUString w = s.copy(i, j - i);
        if (w.getLength() >= 4 && !(skipCapitals && isUpper(w[0]))) out.insert(w.toAsciiLowerCase());
        i = j;
    }
    return out;
}

bool sameWords(const OUString &a, const OUString &b)
{
    auto squeeze = [](const OUString &s) {
        OUStringBuffer o;
        bool space = false;
        for (sal_Int32 i = 0; i < s.getLength(); ++i) {
            const sal_Unicode c = s[i];
            if (c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == 0x2029) {
                space = true;
                continue;
            }
            if (space && o.getLength()) o.append(sal_Unicode(' '));
            space = false;
            o.append(c);
        }
        return o.makeStringAndClear();
    };
    return squeeze(a) == squeeze(b);
}
}

OUString rewriteInstruction(const OUString &style, const OUString &original, const OUString &extra)
{
    const int words = countWords(original);
    const OUString keep = S(" Keep every fact, name, number and date exactly as written; change only the wording.");
    const OUString asLong = S(", about as long as it is now (") + N(words) + (words == 1 ? S(" word).") : S(" words)."));
    if (style == "shorten")
        return S("Rewrite the text between the markers in about ") + N(shortTarget(words)) + S(" words; it has ") + N(words) +
               S(" now. Say the same facts in fewer words: shorter phrases, no filler, nothing said twice. Keep every name, number and "
                 "date exactly as written.");
    if (style == "plainer") return S("Rewrite the text between the markers in plainer words, with shorter sentences") + asLong + keep;
    if (style == "friendlier") return S("Rewrite the text between the markers so it sounds friendlier and warmer") + asLong + keep;
    if (style == "formal") return S("Rewrite the text between the markers so it sounds more formal") + asLong + keep;
    if (style == "spelling")
        return S("Correct only the spelling, grammar and punctuation of the text between the markers. Change nothing else; if nothing is "
                 "wrong, give it back as it is.");
    if (style == "translate")
        return S("Translate the text between the markers into ") + extra + S(". Write all of it in ") + extra +
               S("; keep names, numbers and dates as they are.");
    return extra + S(" (This is about the text between the markers.)");
}

OUString rewriteRequest(const OUString &style, const OUString &original, const OUString &extra)
{
    return rewriteInstruction(style, original, extra) + S("\n\n") + between("text", original);
}

OUString rewriteProblem(const OUString &style, const OUString &original, const OUString &result, const OUString &extra)
{
    const int before = countWords(original), after = countWords(result);
    if (style == "shorten") {
        const int target = shortTarget(before);
        if (after >= before) return S("it isn't shorter: ") + N(before) + S(" → ") + N(after) + S(" words");
        // (a word or two less isn't what Shorten means)
        if (after > before * 0.9)
            return S("it's hardly shorter: ") + N(before) + S(" → ") + N(after) + S(" words, where about ") + N(target) + S(" were asked for");
        if (after < target * 0.85) return S("it's too short: ") + N(after) + S(" words, where about ") + N(target) + S(" were asked for");
    }
    const bool restyle = style == "plainer" || style == "friendlier" || style == "formal";
    if (restyle && sameWords(original, result)) return S("it came back unchanged");
    if (restyle || style == "shorten") {
        const FactCheck f = checkFacts(original, result, true);
        if (!f.clean()) {
            if (f.missing.size() == 1 && f.added.size() == 1)
                return S("a name or number changed: “") + f.missing[0] + S("” became “") + f.added[0] + S("”");
            OUString why = S("names or numbers changed");
            if (!f.missing.empty()) why += S(": ") + quoted(f.missing) + (f.missing.size() == 1 ? S(" is missing") : S(" are missing"));
            if (!f.added.empty()) why += (f.missing.empty() ? S(": ") : S("; ")) + quoted(f.added) + (f.added.size() == 1 ? S(" is new") : S(" are new"));
            return why;
        }
    }
    if (style == "translate" && !extra.equalsIgnoreAsciiCase("English")) {
        // Still the original's words: most of its ordinary words (not names) are there again
        const std::set<OUString> from = wordSet(original, true), to = wordSet(result, false);
        int same = 0;
        for (const OUString &w : from) same += to.count(w) ? 1 : 0;
        if (from.size() >= 4 && same * 2 >= int(from.size())) return S("it's still in the original language, not ") + extra;
    }
    return OUString();
}

OUString rewriteRetry(const OUString &style, const OUString &original, const OUString &extra, const OUString &problem)
{
    return S("That isn't right: ") + problem + S(". Do it again. ") + rewriteInstruction(style, original, extra) +
           S(" Reply with only the new text.");
}

// ---- The clipboard ---------------------------------------------------------------------

namespace
{
class TextTransfer : public cppu::WeakImplHelper1<datatransfer::XTransferable>
{
public:
    explicit TextTransfer(const OUString &t) : m_text(t) {}
    Any SAL_CALL getTransferData(const datatransfer::DataFlavor &f) override
    {
        if (!isDataFlavorSupported(f)) throw datatransfer::UnsupportedFlavorException();
        return Any(m_text);
    }
    Sequence<datatransfer::DataFlavor> SAL_CALL getTransferDataFlavors() override
    {
        Sequence<datatransfer::DataFlavor> s(1);
        s.getArray()[0] = flavor();
        return s;
    }
    sal_Bool SAL_CALL isDataFlavorSupported(const datatransfer::DataFlavor &f) override
    {
        return f.MimeType.startsWith(S("text/plain"));
    }

private:
    static datatransfer::DataFlavor flavor()
    {
        datatransfer::DataFlavor f;
        f.MimeType = S("text/plain;charset=utf-16");
        f.HumanPresentableName = S("Unicode text");
        f.DataType = cppu::UnoType<OUString>::get();
        return f;
    }
    OUString m_text;
};
}

void copyText(const Reference<uno::XComponentContext> &ctx, const OUString &text)
{
    try {
        Reference<datatransfer::clipboard::XClipboard> cb(datatransfer::clipboard::SystemClipboard::create(ctx), UNO_QUERY_THROW);
        cb->setContents(new TextTransfer(text), nullptr);
    } catch (...) {
    }
}
}
