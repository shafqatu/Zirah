// Zirah AI in Writer: Write here (at the cursor), Rewrite the selection, and
// Ask about this document (boards OfficeAIDraft, OfficeAIRewrite,
// OfficeAIDocument, OfficeAIStates).
#include "panel.hxx"
#include "textops.hxx"

#include <com/sun/star/container/XEnumeration.hpp>
#include <com/sun/star/container/XEnumerationAccess.hpp>
#include <com/sun/star/container/XIndexAccess.hpp>
#include <com/sun/star/document/XDocumentProperties.hpp>
#include <com/sun/star/document/XDocumentPropertiesSupplier.hpp>
#include <com/sun/star/beans/NamedValue.hpp>
#include <com/sun/star/frame/XTitle.hpp>
#include <com/sun/star/lang/XServiceInfo.hpp>
#include <com/sun/star/table/XCellRange.hpp>
#include <com/sun/star/table/XTableColumns.hpp>
#include <com/sun/star/table/XTableRows.hpp>
#include <com/sun/star/text/XPageCursor.hpp>
#include <com/sun/star/text/XParagraphCursor.hpp>
#include <com/sun/star/text/XTextContent.hpp>
#include <com/sun/star/text/XTextTable.hpp>
#include <com/sun/star/text/XTextDocument.hpp>
#include <com/sun/star/text/XTextFieldsSupplier.hpp>
#include <com/sun/star/text/XTextViewCursor.hpp>
#include <com/sun/star/text/XTextViewCursorSupplier.hpp>
#include <com/sun/star/view/XSelectionSupplier.hpp>

#include <algorithm>
#include <chrono>

using namespace ::com::sun::star;

namespace zirahai
{
namespace
{
constexpr int kWordsAtOnce = 4500;   // what one question can carry with Zirah's 8,192-piece engine

double nowSeconds()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

Reference<text::XTextViewCursor> viewCursor(Panel &p)
{
    Reference<text::XTextViewCursorSupplier> s(p.controller(), UNO_QUERY);
    return s.is() ? s->getViewCursor() : nullptr;
}

// The person's selection: the first range of it, when it isn't empty
Reference<text::XTextRange> selection(Panel &p)
{
    Reference<view::XSelectionSupplier> s(p.controller(), UNO_QUERY);
    if (!s.is()) return nullptr;
    Reference<container::XIndexAccess> ranges(s->getSelection(), UNO_QUERY);
    if (!ranges.is() || ranges->getCount() < 1) return nullptr;
    Reference<text::XTextRange> r(ranges->getByIndex(0), UNO_QUERY);
    if (!r.is() || r->getString().isEmpty()) return nullptr;
    return r;
}

sal_Int16 pageOf(Panel &p)
{
    Reference<text::XPageCursor> pc(viewCursor(p), UNO_QUERY);
    return pc.is() ? pc->getPage() : 0;
}

bool smallModel(const Json &s) { return s["model"]["smart"].num(3) <= 1; }

bool blank(const OUString &c) { return c.getLength() != 1 || c[0] == ' ' || c[0] == '\t' || c[0] == 0xA0 || c[0] == 0x2029; }

// How what it writes meets the words around the cursor: after a paragraph's
// last word it starts a new paragraph (one sentence goes on the same line),
// before a paragraph's first word it ends in one, and inside a sentence it
// keeps a space on each side
void joins(const Reference<text::XTextRange> &at, bool oneSentence, OUString &lead, OUString &trail)
{
    lead = trail = OUString();
    try {
        Reference<text::XText> text = at->getText();
        Reference<text::XParagraphCursor> p(text->createTextCursorByRange(at), UNO_QUERY);
        if (!p.is()) return;
        const bool atStart = p->isStartOfParagraph(), atEnd = p->isEndOfParagraph();
        if (atStart && atEnd) return;
        if (atEnd) {
            lead = oneSentence ? S(" ") : S("\r");
        } else if (atStart) {
            trail = oneSentence ? S(" ") : S("\r");
        }
        if (!atStart && lead.isEmpty()) {
            Reference<text::XTextCursor> b = text->createTextCursorByRange(at);
            b->goLeft(1, true);
            if (!blank(b->getString())) lead = S(" ");
        }
        if (!atEnd && trail.isEmpty()) {
            Reference<text::XTextCursor> a = text->createTextCursorByRange(at);
            a->goRight(1, true);
            if (!blank(a->getString())) trail = S(" ");
        }
        if (atEnd && oneSentence) {
            Reference<text::XTextCursor> b = text->createTextCursorByRange(at);
            b->goLeft(1, true);
            if (blank(b->getString())) lead = OUString();
        }
    } catch (...) {
        lead = trail = OUString();
    }
}

OUString answerLine(const Json &s, const OUString &tail)
{
    OUString l = modelName(s);
    const double wps = s["speed"]["wps"].num();
    if (wps > 0.05) l += S(" · about ") + N(sal_Int64(wps + 0.5)) + S(" words a second");
    l += S(" · on this computer");
    if (!tail.isEmpty()) l += S(" · ") + tail;
    return l;
}

// The small-model note (board OfficeAIStates, "Too small"): once a session
bool g_smallOk = false;

// ===================================================================================
// Write here
// ===================================================================================
class WriteSection : public Section
{
public:
    using Section::Section;

    void build() override
    {
        Ui &u = P.ui();
        m_state.build(u);
        m_strict = u.cardBegin(Ui::Ai);
        u.label(S("Strict level: a draft first, always"), Ui::CardTitle);
        u.label(S("At Strict, the professor never writes into a document by itself; it shows a draft here and you insert it."),
                Ui::CardBody);
        u.cardEnd();
        m_strictEnd = u.count() - 1;
        m_askLabel = u.label(S("What should I write here?"), Ui::Heading);
        m_request = u.edit(4);
        m_lenLabel = u.label(S("Length"), Ui::Small);
        u.sameRow();
        m_toneLabel = u.label(S("Tone"), Ui::Small);
        m_length = u.list({S("A sentence"), S("A short paragraph"), S("A paragraph"), S("A few paragraphs"), S("About a page")}, 1);
        u.sameRow();
        m_tone = u.list({S("As it is"), S("Friendly"), S("Plain"), S("Formal"), S("Warm"), S("Persuasive")}, 1);
        m_write = u.button(S("✦ Write at the cursor"), S("write"), true);
        m_hint = u.label(S("It writes where the cursor is. What it writes shows as a change by “Professor (Zirah AI)” until you keep it."), Ui::Muted);
        // The small-model note
        m_small = u.cardBegin(Ui::Warn);
        m_smallTitle = u.label(S("This model is small for writing"), Ui::CardTitle);
        m_smallBody = u.label(OUString(), Ui::CardBody);
        u.cardEnd();
        m_getBetter = u.button(S("Get a bigger model"), S("better"), true);
        u.sameRow(0);
        m_anyway = u.button(S("Write anyway"), S("anyway"));
        m_smallEnd = m_anyway;
        // The answer card
        m_card = u.cardBegin(Ui::Ai);
        m_cardTitle = u.label(OUString(), Ui::CardTitle);
        m_cardBody = u.label(OUString(), Ui::CardBody);
        m_cardFacts = u.label(OUString(), Ui::CardSmall);
        m_cardModel = u.label(OUString(), Ui::CardSmall);
        u.cardEnd();
        m_cardEnd = u.count() - 1;
        m_stop = u.button(S("Stop"), S("stop"));
        m_keep = u.button(S("✓ Keep"), S("keep"), true);
        u.sameRow(0);
        m_undo = u.button(S("Undo"), S("undo"));
        u.sameRow(0);
        m_again = u.button(S("Try again"), S("again"));
        m_insert = u.button(S("Insert at the cursor"), S("insert"), true);
        u.sameRow(0);
        m_copy = u.button(S("Copy"), S("copy"));
        m_close = u.button(S("Close"), S("close"));
        m_changeLabel = u.label(S("Change it"), Ui::Heading);
        m_shorter = u.button(S("Shorter"), S("change:shorter"));
        u.sameRow(0);
        m_longer = u.button(S("Longer"), S("change:longer"));
        u.sameRow(0);
        m_formal = u.button(S("More formal"), S("change:formal"));
        m_friendly = u.button(S("Friendlier"), S("change:friendly"));
        m_saved = u.label(S("Saved before you keep it? The file keeps it as a suggestion by “Professor (Zirah AI)”, which Word shows the same way."),
                          Ui::Small);
        m_draftFirst = u.check(S("Always show me a draft here first"), false);
        m_footer = u.label(S("🔒 Sees only what you hand it · stays on this computer"), Ui::Small);
        show(Idle);
        refresh(false);
    }

    void shown() override { refresh(true); }

    void command(const OUString &cmd) override
    {
        if (cmd == "fx:settings") {
            if (blocked(P.status()) == "unreachable") refresh(true);
            else P.openSettings();
        } else if (cmd == "write") {
            start(false);
        } else if (cmd == "anyway") {
            g_smallOk = true;
            start(false);
        } else if (cmd == "better") {
            P.openSettings();
        } else if (cmd == "stop") {
            if (m_answer) m_answer->stop();
        } else if (cmd == "keep") {
            keep();
        } else if (cmd == "undo") {
            undo();
        } else if (cmd == "again") {
            again(OUString());
        } else if (cmd.startsWith(S("change:"))) {
            const OUString c = cmd.copy(7);
            again(c == "shorter" ? S("Make it shorter.") : c == "longer" ? S("Make it a little longer.")
                  : c == "formal" ? S("Make it more formal.") : S("Make it friendlier."));
        } else if (cmd == "insert") {
            insertDraft();
        } else if (cmd == "copy") {
            copyText(P.ctx(), cleanForDocument(m_text).replaceAll(S("\r"), S("\n")));
            if (m_answer) m_answer->used("copied");
            m_answer.reset();
        } else if (cmd == "close") {
            finish(nullptr);
        }
    }

    bool run(const OUString &action) override
    {
        if (action != "write") return false;
        P.ui().focus(m_request);
        return true;
    }

    void closing() override
    {
        if (m_answer) m_answer->cancel();
        m_answer.reset();
    }

    // ---- the answer -------------------------------------------------------------------

    void answerStarted() override {}

    void answerTokens(const OUString &t) override
    {
        m_text += t;
        const int words = countWords(m_text);
        const int secs = int(nowSeconds() - m_started);
        if (m_draft) {
            P.ui().setText(m_cardTitle, S("✦ Draft, not in the document yet · ") + N(secs) + S(" s"));
            P.ui().setText(m_cardBody, cleanForDocument(m_text).replaceAll(S("\r"), S("\n\n")));
        } else {
            // Hold back the first words: a refusal never goes into the document
            if (!m_writing && m_text.trim().getLength() < 24) return;
            if (!m_writing && refusal(m_text)) return;
            streamIntoDocument();
            OUString left;
            const int want = wantedWords();
            if (words < want) {
                const OUString tl = timeLeft(P.status(), want - words);
                if (!tl.isEmpty()) left = S(" This needs ") + tl + S(" more.");
            }
            P.ui().setText(m_cardTitle, S("✦ Writing into the document · ") + N(secs) + S(" s"));
            P.ui().setText(m_cardBody, N(words) + S(" words so far, at the cursor on page ") + N(m_page) + S(".") + left);
        }
        P.relayout();
    }

    void answerDone(const Json &d) override
    {
        m_text = d["text"].str().isEmpty() ? m_text : d["text"].str();
        const int secs = int(nowSeconds() - m_started + 0.5);
        if (refusal(m_text) || cleanForDocument(m_text).isEmpty()) {
            removeStreamed();
            showRefused(cleanForDocument(m_text).isEmpty() ? S("Nothing came back.") : m_text.trim());
            return;
        }
        const OUString cleaned = cleanForDocument(m_text);
        const FactCheck facts = checkFacts(m_given, cleaned.replaceAll(S("\r"), S(" ")), false);
        OUString factLine;
        if (!facts.added.empty()) {
            factLine = S("Numbers it wasn't given: ");
            for (size_t i = 0; i < facts.added.size() && i < 5; ++i) factLine += (i ? S(" · ") : OUString()) + facts.added[i];
            factLine += S(". Check them before you keep it.");
        }
        P.ui().setText(m_cardFacts, factLine);
        P.ui().setVisible(m_cardFacts, !factLine.isEmpty());
        P.ui().setText(m_cardModel, d["modelName"].str() + S(" · handed your request, ") + grouped(m_given.getLength()) + S(" characters"));
        if (d["stopped"].truthy()) m_stopped = true;
        if (m_draft) {
            P.ui().setText(m_cardTitle, S("✦ Draft, not in the document yet · ") + N(secs) + S(" s"));
            P.ui().setText(m_cardBody, cleaned.replaceAll(S("\r"), S("\n\n")));
            show(DraftDone);
            return;
        }
        // One Undo step for all of it: what streamed in goes, the whole answer goes in again as one change
        try {
            Reference<frame::XModel> model = P.model();
            Reference<text::XText> text = m_end.is() ? m_end->getText() : nullptr;
            if (!text.is()) {
                Reference<text::XTextViewCursor> vc = viewCursor(P);
                text = vc->getText();
                m_end = text->createTextCursorByRange(vc->getEnd());
            }
            {
                UndoLock lock(model);
                RecordOff rec(model);
                if (m_start.is()) {
                    Reference<text::XTextCursor> r = text->createTextCursorByRange(as<text::XTextRange>(m_start));
                    r->gotoRange(as<text::XTextRange>(m_end), true);
                    r->setString(OUString());
                }
            }
            Reference<document::XUndoManager> undoMgr = undoManager(model);
            undoMgr->enterUndoContext(S("Professor: write"));
            {
                RecordOff rec(model);
                Reference<text::XTextCursor> w = writeMarked(text, m_end, m_lead + cleaned + m_trail);
                m_start = text->createTextCursorByRange(w->getStart());
                m_end = text->createTextCursorByRange(w->getEnd());
            }
            undoMgr->leaveUndoContext();
        } catch (const uno::Exception &e) {
            showRefused(S("It couldn't write into the document: ") + e.Message);
            return;
        }
        const int words = countWords(cleaned);
        P.ui().setText(m_cardTitle, S("✦ Written: ") + N(words) + S(" words · ") + N(secs) + S(" s"));
        P.ui().setText(m_cardBody, S("Underlined in the document as a change by “Professor (Zirah AI)”. Keep makes it yours; Undo takes "
                                     "all of it out in one step."));
        show(Written);
    }

    void answerFailed(const OUString &why) override
    {
        removeStreamed();
        showRefused(why);
    }

private:
    enum Mode { Idle, Small, Streaming, Written, DraftStreaming, DraftDone, Refused, Blocked };

    void refresh(bool fresh)
    {
        const Json &s = P.status(fresh);
        const bool blockedNow = m_state.show(P.ui(), s, "write");
        const bool strict = s["level"].s == "strict";
        P.ui().setVisible(m_strict, m_strictEnd, strict && !blockedNow);
        P.ui().setChecked(m_draftFirst, strict || s["office"]["draftFirst"].truthy() || m_wantsDraft);
        P.ui().setEnabled(m_draftFirst, !strict);
        if (blockedNow) show(Blocked);
        else if (m_mode == Blocked) show(Idle);
        else P.relayout();
    }

    void show(Mode m)
    {
        m_mode = m;
        Ui &u = P.ui();
        const bool form = m == Idle || m == Small || m == Refused;
        u.setVisible(m_askLabel, m_tone, m != Blocked);
        u.setEnabled(m_request, form);
        u.setVisible(m_write, m == Idle || m == Refused);
        u.setVisible(m_hint, m == Idle);
        u.setVisible(m_small, m_smallEnd, m == Small);
        u.setVisible(m_card, m_cardEnd, m == Streaming || m == Written || m == DraftStreaming || m == DraftDone || m == Refused);
        u.setVisible(m_cardFacts, (m == Written || m == DraftDone) && !u.text(m_cardFacts).isEmpty());
        u.setVisible(m_cardModel, m == Written || m == DraftDone);
        u.setVisible(m_stop, m == Streaming || m == DraftStreaming);
        u.setVisible(m_keep, m == Written);
        u.setVisible(m_undo, m == Written);
        u.setVisible(m_again, m == Written || m == DraftDone);
        u.setVisible(m_insert, m == DraftDone);
        u.setVisible(m_copy, m == DraftDone);
        u.setVisible(m_close, m == Refused);
        u.setVisible(m_changeLabel, m_friendly, m == Written);
        u.setVisible(m_saved, m == Written);
        u.setVisible(m_draftFirst, m == DraftDone || m == Idle);
        u.setTone(m_card, m == Refused ? Ui::Bad : Ui::Ai);
        P.relayout();
    }

    int wantedWords() const
    {
        static const int words[] = {25, 70, 130, 280, 450};
        const int i = P.ui().selected(m_length);
        return words[std::clamp(i, 0, 4)];
    }

    // A model that declines says so in its own words; these openings are never a draft
    static bool refusal(const OUString &t)
    {
        const OUString s = t.trim();
        for (const char *p : {"I can't write", "I can’t write", "I cannot write", "I can't help", "I can’t help", "I cannot help",
                              "I'm sorry, but", "I’m sorry, but", "I am sorry, but", "Sorry, I can", "I won't write", "I won’t write"})
            if (s.startsWithIgnoreAsciiCase(S(p))) return true;
        return false;
    }

    void start(bool keepRequest, const OUString &change = OUString())
    {
        (void)keepRequest;
        const Json &s = P.status(true);
        if (m_state.show(P.ui(), s, "write")) {
            show(Blocked);
            return;
        }
        Ui &u = P.ui();
        const OUString request = u.text(m_request).trim();
        if (request.isEmpty()) {
            u.focus(m_request);
            return;
        }
        if (smallModel(s) && !g_smallOk) {
            const Json &better = s["better"];
            const bool fits = better["fits"].truthy();
            u.setText(m_smallBody, modelName(s) + S(" is quick, but its paragraphs are often muddled. ") +
                                       (better["name"].s.empty() ? S("A bigger model writes much better.")
                                        : fits ? better["name"].str() + S(" or bigger writes much better, and this computer can run ") +
                                                     better["name"].str() + S(" (") + kb(sal_Int64(better["bytes"].num())) + S(").")
                                               : better["name"].str() + S(" or bigger writes much better, but it needs more memory than this computer has.")));
            u.setText(m_getBetter, better["name"].s.empty() || !fits ? S("Open the professor’s settings") : S("Get ") + better["name"].str());
            show(Small);
            return;
        }
        Reference<text::XTextViewCursor> vc = viewCursor(P);
        if (!vc.is()) return;
        m_draft = s["level"].s == "strict" || s["office"]["draftFirst"].truthy() || u.checked(m_draftFirst);
        m_wantsDraft = u.checked(m_draftFirst) && s["level"].s != "strict";
        m_text = OUString();
        m_writing = false;
        m_stopped = false;
        m_written = 0;
        m_start.clear();
        m_page = pageOf(P);
        Reference<text::XText> text = vc->getText();
        m_end = text->createTextCursorByRange(vc->getEnd());
        joins(vc->getEnd(), u.selected(m_length) == 0, m_lead, m_trail);
        m_started = nowSeconds();
        // What it's given: the request, the length and the tone; nothing of the document
        static const char *const lengths[] = {"one sentence", "a short paragraph (about 70 words)", "a paragraph (about 130 words)",
                                              "a few paragraphs (about 280 words)", "about a page (450 words)"};
        static const char *const tones[] = {"", "friendly", "plain", "formal", "warm", "persuasive"};
        const int li = std::clamp(u.selected(m_length), 0, 4), ti = std::clamp(u.selected(m_tone), 0, 5);
        OUString ask = S("Write this for my document, as the request between the markers asks.\n") + between("request", request) + S("\nLength: ") +
                       S(lengths[li]) + S(".");
        if (ti > 0) ask += S("\nTone: ") + S(tones[ti]) + S(".");
        if (!change.isEmpty()) ask += S("\nAlso: ") + change;
        m_given = request;
        if (m_answer) m_answer->cancel();
        m_answer = Answer::ask(P.ctx(), askLine("write", "office-write", {{"request", "Your request", request.getLength()}, {"choice", "Length and tone you picked", 2}},
                                                {{"user", ask}}),
                               this);
        u.setText(m_cardTitle, m_draft ? S("✦ Draft, not in the document yet") : S("✦ Writing into the document"));
        u.setText(m_cardBody, m_draft ? S("Waiting for ") + modelName(s) + S("…") : S("Starting ") + modelName(s) + S("…"));
        u.setText(m_cardModel, answerLine(s, OUString()));
        show(m_draft ? DraftStreaming : Streaming);
    }

    // The words that came, into the document at the cursor, without an Undo step yet
    void streamIntoDocument()
    {
        if (!m_end.is()) return;
        const OUString cleaned = cleanForDocument(m_text);
        // Only whole words go in while it's still coming (the last one may be cut)
        const sal_Int32 cut = cleaned.lastIndexOf(' ');
        const OUString ready = cut > 0 ? cleaned.copy(0, cut + 1) : OUString();
        if (ready.getLength() <= m_written) return;
        const OUString piece = ready.copy(m_written);
        try {
            Reference<frame::XModel> model = P.model();
            UndoLock lock(model);
            RecordOff rec(model);
            Reference<text::XText> text = m_end->getText();
            Reference<text::XTextCursor> w = writeMarked(text, m_end, m_start.is() ? piece : m_lead + piece);
            if (!m_start.is()) m_start = text->createTextCursorByRange(w->getStart());
            m_end = text->createTextCursorByRange(w->getEnd());
            m_written = ready.getLength();
            m_writing = true;
        } catch (...) {
        }
    }

    void removeStreamed()
    {
        if (!m_start.is() || !m_end.is()) return;
        try {
            Reference<frame::XModel> model = P.model();
            UndoLock lock(model);
            RecordOff rec(model);
            Reference<text::XTextCursor> r = m_start->getText()->createTextCursorByRange(as<text::XTextRange>(m_start));
            r->gotoRange(as<text::XTextRange>(m_end), true);
            r->setString(OUString());
        } catch (...) {
        }
        m_start.clear();
        m_written = 0;
        m_writing = false;
    }

    void showRefused(const OUString &why)
    {
        P.ui().setText(m_cardTitle, S("✦ It didn't write this"));
        P.ui().setText(m_cardBody, why + S("\nNothing was put in the document."));
        if (m_answer) m_answer->used("not written");
        m_answer.reset();
        show(Refused);
    }

    Reference<text::XTextRange> range() const
    {
        if (!m_start.is() || !m_end.is()) return nullptr;
        Reference<text::XTextCursor> r = m_start->getText()->createTextCursorByRange(as<text::XTextRange>(m_start));
        r->gotoRange(as<text::XTextRange>(m_end), true);
        return Reference<text::XTextRange>(r, UNO_QUERY);
    }

    void keep()
    {
        acceptChanges(P.frame(), P.ctx(), range());
        finish("kept");
    }

    void undo()
    {
        rejectChanges(P.frame(), P.ctx(), range());
        finish("undone");
    }

    void again(const OUString &change)
    {
        if (m_mode == Written) {
            rejectChanges(P.frame(), P.ctx(), range());
            if (m_answer) m_answer->used("undone");
            m_answer.reset();
        }
        start(true, change);
    }

    void insertDraft()
    {
        try {
            Reference<frame::XModel> model = P.model();
            Reference<text::XTextViewCursor> vc = viewCursor(P);
            Reference<text::XText> text = vc->getText();
            Reference<document::XUndoManager> u = undoManager(model);
            u->enterUndoContext(S("Professor: write"));
            {
                RecordOff rec(model);
                Reference<text::XTextCursor> at = text->createTextCursorByRange(vc->getEnd());
                joins(vc->getEnd(), P.ui().selected(m_length) == 0, m_lead, m_trail);
                Reference<text::XTextCursor> w = writeMarked(text, at, m_lead + cleanForDocument(m_text) + m_trail);
                m_start = text->createTextCursorByRange(w->getStart());
                m_end = text->createTextCursorByRange(w->getEnd());
            }
            u->leaveUndoContext();
        } catch (...) {
            return;
        }
        if (m_answer) m_answer->used("inserted");
        m_answer.reset();
        P.ui().setText(m_cardTitle, S("✦ Inserted at the cursor"));
        P.ui().setText(m_cardBody, S("Underlined in the document as a change by “Professor (Zirah AI)”. Keep makes it yours; Undo takes it out."));
        show(Written);
    }

    void finish(const char *used)
    {
        if (m_answer) {
            if (used) m_answer->used(used);
            else m_answer->cancel();
        }
        m_answer.reset();
        m_start.clear();
        m_end.clear();
        m_written = 0;
        show(Idle);
    }

    StateCard m_state;
    int m_strict = -1, m_strictEnd = -1;
    int m_askLabel = -1, m_request = -1, m_lenLabel = -1, m_toneLabel = -1, m_length = -1, m_tone = -1, m_write = -1, m_hint = -1;
    int m_small = -1, m_smallTitle = -1, m_smallBody = -1, m_getBetter = -1, m_anyway = -1, m_smallEnd = -1;
    int m_card = -1, m_cardTitle = -1, m_cardBody = -1, m_cardFacts = -1, m_cardModel = -1, m_cardEnd = -1;
    int m_stop = -1, m_keep = -1, m_undo = -1, m_again = -1, m_insert = -1, m_copy = -1, m_close = -1;
    int m_changeLabel = -1, m_shorter = -1, m_longer = -1, m_formal = -1, m_friendly = -1, m_saved = -1, m_draftFirst = -1, m_footer = -1;
    Mode m_mode = Idle;
    std::shared_ptr<Answer> m_answer;
    OUString m_text, m_given, m_lead, m_trail;
    Reference<text::XTextCursor> m_start, m_end;
    sal_Int32 m_written = 0;
    bool m_writing = false, m_draft = false, m_wantsDraft = false, m_stopped = false;
    sal_Int16 m_page = 0;
    double m_started = 0;
};

// ===================================================================================
// Rewrite the selection
// ===================================================================================
struct Style
{
    const char *cmd, *button, *done;   // what each asks: rewriteInstruction (textops)
};
const Style kStyles[] = {
    {"shorten", "Shorten", "Shortened"},
    {"plainer", "Plainer", "Made plainer"},
    {"friendlier", "Friendlier", "Made friendlier"},
    {"formal", "More formal", "Made more formal"},
    {"spelling", "Fix spelling", "Spelling fixed"},
};
const char *const kLanguages[] = {"Spanish", "French", "German", "Italian", "Portuguese", "Dutch", "Polish", "Turkish", "Arabic",
                                  "Urdu", "Hindi", "Chinese", "Japanese", "Korean", "English"};

class RewriteSection : public Section
{
public:
    using Section::Section;

    void build() override
    {
        Ui &u = P.ui();
        m_state.build(u);
        m_selected = u.label(OUString(), Ui::Muted);
        for (size_t i = 0; i < 5; ++i) {
            if (i != 0 && i != 3) u.sameRow(0);
            m_buttons[i] = u.button(S(kStyles[i].button), S("style:") + S(kStyles[i].cmd));
        }
        m_langLabel = u.label(S("Translate into"), Ui::Small);
        u.sameRow();
        m_putLabel = u.label(S("Put it"), Ui::Small);
        std::vector<OUString> langs;
        for (const char *l : kLanguages) langs.push_back(S(l));
        m_lang = u.list(langs, 0);
        u.sameRow();
        m_put = u.list({S("Instead of it"), S("Below the original")}, 0);
        m_translate = u.button(S("Translate"), S("translate"));
        m_howLabel = u.label(S("Or say how"), Ui::Small);
        m_how = u.edit(2);
        m_rewrite = u.button(S("✦ Rewrite"), S("custom"), true);
        // Too long
        m_long = u.cardBegin(Ui::Bad);
        m_longTitle = u.label(S("Too long to rewrite in one go"), Ui::CardTitle);
        m_longBody = u.label(OUString(), Ui::CardBody);
        m_longBar = u.bar(1);
        m_longNote = u.label(OUString(), Ui::CardSmall);
        u.cardEnd();
        m_longEnd = u.count() - 1;
        // The answer
        m_card = u.cardBegin(Ui::Ai);
        m_cardTitle = u.label(OUString(), Ui::CardTitle);
        m_before = u.label(OUString(), Ui::CardBody);
        m_after = u.label(OUString(), Ui::CardBody);
        m_facts = u.label(OUString(), Ui::CardSmall);
        m_cardNote = u.label(OUString(), Ui::CardSmall);
        u.cardEnd();
        m_cardEnd = u.count() - 1;
        m_stop = u.button(S("Stop"), S("stop"));
        m_keep = u.button(S("✓ Keep"), S("keep"), true);
        u.sameRow(0);
        m_undo = u.button(S("Undo"), S("undo"));
        u.sameRow(0);
        m_again = u.button(S("Try again"), S("again"));
        m_close = u.button(S("Close"), S("close"));
        m_checkNote = u.label(S("Names, numbers and dates are checked against the original; a changed one is flagged here before you keep it."),
                              Ui::Small);
        selectionChanged();
        show(Idle);
        m_state.show(u, P.status(), "rewrite");
    }

    void shown() override
    {
        if (m_state.show(P.ui(), P.status(true), "rewrite")) show(Blocked);
        else if (m_mode == Blocked) show(Idle);
        selectionChanged();
    }

    void selectionChanged() override
    {
        if (m_mode == Streaming || m_mode == Written) return;
        Reference<text::XTextRange> r = selection(P);
        Ui &u = P.ui();
        if (!r.is()) {
            u.setText(m_selected, S("Nothing selected: select some text in the document, or right-click it."));
        } else {
            const OUString t = r->getString();
            const int paras = 1 + std::max<int>(0, int(std::count(t.getStr(), t.getStr() + t.getLength(), sal_Unicode('\n'))) +
                                                       int(std::count(t.getStr(), t.getStr() + t.getLength(), sal_Unicode(0x2029))));
            u.setText(m_selected, S("Selected: ") + N(paras) + (paras == 1 ? S(" paragraph, ") : S(" paragraphs, ")) +
                                      grouped(countWords(t)) + S(" words"));
        }
        for (int b : m_buttons) u.setEnabled(b, r.is());
        u.setEnabled(m_translate, r.is());
        u.setEnabled(m_rewrite, r.is());
        P.relayout();
    }

    void command(const OUString &cmd) override
    {
        if (cmd == "fx:settings") {
            if (blocked(P.status()) == "unreachable") shown();
            else P.openSettings();
        } else if (cmd.startsWith(S("style:"))) {
            const OUString c = cmd.copy(6);
            for (const Style &s : kStyles)
                if (c.equalsAscii(s.cmd)) start(c, OUString(), S(s.done), false);
        } else if (cmd == "translate") {
            const int li = std::clamp(P.ui().selected(m_lang), 0, int(std::size(kLanguages)) - 1);
            start(S("translate"), S(kLanguages[li]), S("Translated into ") + S(kLanguages[li]), P.ui().selected(m_put) == 1);
        } else if (cmd == "custom") {
            const OUString how = P.ui().text(m_how).trim();
            if (how.isEmpty()) P.ui().focus(m_how);
            else start(S("custom"), how, S("Rewritten"), false);
        } else if (cmd == "stop") {
            if (m_answer) m_answer->stop();
        } else if (cmd == "keep") {
            acceptChanges(P.frame(), P.ctx(), whole());
            finish("kept");
        } else if (cmd == "undo") {
            rejectChanges(P.frame(), P.ctx(), whole());
            finish("undone");
        } else if (cmd == "again") {
            if (m_mode == Written) {
                rejectChanges(P.frame(), P.ctx(), whole());
                if (m_answer) m_answer->used("undone");
                m_answer.reset();
                // The original, selected again
                Reference<view::XSelectionSupplier> sel(P.controller(), UNO_QUERY);
                if (sel.is() && m_orig.is()) sel->select(Any(Reference<text::XTextRange>(m_orig, UNO_QUERY)));
            }
            start(m_style, m_extra, m_doneWord, m_below);
        } else if (cmd == "close") {
            finish(nullptr);
        }
    }

    // From the right-click menu: "rewrite:shorten", "rewrite:translate:French", "rewrite" (opens the panel)
    bool run(const OUString &action) override
    {
        if (!action.startsWith(S("rewrite"))) return false;
        const OUString rest = action.getLength() > 8 ? action.copy(8) : OUString();
        if (rest.isEmpty()) {
            P.ui().focus(m_how);
            return true;
        }
        if (rest.startsWith(S("translate:"))) {
            const OUString lang = rest.copy(10);
            start(S("translate"), lang, S("Translated into ") + lang, false);
            return true;
        }
        for (const Style &s : kStyles)
            if (rest.equalsAscii(s.cmd)) start(rest, OUString(), S(s.done), false);
        return true;
    }

    void closing() override
    {
        if (m_answer) m_answer->cancel();
        m_answer.reset();
    }

    void answerTokens(const OUString &t) override
    {
        m_text += t;
        P.ui().setText(m_cardTitle, S("✦ ") + (m_try > 0 ? S("Second try") : m_doneWord) + S("… ") + N(int(nowSeconds() - m_started)) + S(" s"));
        P.ui().setText(m_after, S("After: ") + cleanForDocument(m_text).replaceAll(S("\r"), S("\n")));
        P.relayout();
    }

    void answerDone(const Json &d) override
    {
        if (!d["text"].s.empty()) m_text = d["text"].str();
        const OUString cleaned = cleanForDocument(m_text);
        const OUString t = m_text.trim();
        bool declined = false;
        for (const char *p : {"I can't rewrite", "I can’t rewrite", "I cannot rewrite", "I can't help", "I can’t help", "I'm sorry, but", "I’m sorry, but"})
            if (t.startsWithIgnoreAsciiCase(S(p))) declined = true;
        if (cleaned.isEmpty() || declined) {
            refused(cleaned.isEmpty() ? S("Nothing came back.") : t);
            return;
        }
        // Checked before it goes in: a wrong answer is asked for once more,
        // saying what was wrong; a second wrong one goes in flagged
        const OUString problem = rewriteProblem(m_style, m_origText, cleaned.replaceAll(S("\r"), S("\n")), m_extra);
        if (!problem.isEmpty() && m_try == 0) {
            retry(problem);
            return;
        }
        try {
            Reference<frame::XModel> model = P.model();
            Reference<text::XText> text = m_orig->getText();
            Reference<document::XUndoManager> u = undoManager(model);
            u->enterUndoContext(S("Professor: rewrite"));
            {
                RecordOff rec(model);
                Reference<text::XTextCursor> at = text->createTextCursorByRange(m_orig->getEnd());
                if (m_below) {
                    // A translation below the original: a new paragraph, the original stays as it is
                    Reference<text::XTextCursor> w = writeMarked(text, at, S("\r") + cleaned);
                    m_new = w;
                } else {
                    markDeleted(Reference<text::XTextRange>(m_orig, UNO_QUERY));
                    m_new = writeMarked(text, at, cleaned);
                }
            }
            u->leaveUndoContext();
        } catch (const uno::Exception &e) {
            refused(S("It couldn't write into the document: ") + e.Message);
            return;
        }
        const OUString orig = m_origText;
        const int before = countWords(orig), after = countWords(cleaned);
        Ui &u = P.ui();
        u.setText(m_cardTitle, S("✦ ") + m_doneWord + S(": ") + N(before) + S(" → ") + N(after) + S(" words · ") +
                                   N(int(nowSeconds() - m_started + 0.5)) + S(" s") + (m_try > 0 ? S(" · second try") : OUString()));
        u.setText(m_before, S("Before: ") + clip(orig));
        u.setText(m_after, S("After: ") + clip(cleaned.replaceAll(S("\r"), S("\n"))));
        const FactCheck f = checkFacts(orig, cleaned, m_style != "translate");
        if (!problem.isEmpty())
            u.setText(m_facts, S("Check before you keep it: ") + problem + S(", on the second try too."));
        else
            u.setText(m_facts, m_style == "translate" ? S("Numbers checked: ") + (f.missing.empty() && f.added.empty() ? S("all kept") : f.summary())
                                                      : f.summary());
        u.setTone(m_card, f.clean() && problem.isEmpty() ? Ui::Ai : Ui::Warn);
        u.setText(m_cardNote, m_below ? S("Added below the original, as a change by “Professor (Zirah AI)”. The original stays as it was.")
                                      : S("In the document as a change by “Professor (Zirah AI)”: the old words struck through, the new ones underlined."));
        show(Written);
    }

    void answerFailed(const OUString &why) override { refused(why); }

private:
    enum Mode { Idle, Streaming, Written, Refused, TooLong, Blocked };

    static OUString clip(const OUString &s) { return s.getLength() > 320 ? s.copy(0, 320) + S("…") : s; }

    Reference<text::XTextRange> whole() const
    {
        if (!m_orig.is() || !m_new.is()) return nullptr;
        Reference<text::XTextCursor> r = m_orig->getText()->createTextCursorByRange(m_orig->getStart());
        r->gotoRange(m_new->getEnd(), true);
        return Reference<text::XTextRange>(r, UNO_QUERY);
    }

    void show(Mode m)
    {
        m_mode = m;
        Ui &u = P.ui();
        const bool form = m == Idle || m == Refused || m == TooLong;
        u.setVisible(m_selected, m != Blocked);
        for (int b : m_buttons) u.setVisible(b, form);
        u.setVisible(m_langLabel, m_rewrite, form);
        u.setVisible(m_long, m_longEnd, m == TooLong);
        u.setVisible(m_card, m_cardEnd, m == Streaming || m == Written || m == Refused);
        u.setVisible(m_before, m == Written || m == Streaming);
        u.setVisible(m_facts, m == Written && !u.text(m_facts).isEmpty());
        u.setVisible(m_cardNote, m == Written);
        u.setVisible(m_stop, m == Streaming);
        u.setVisible(m_keep, m == Written);
        u.setVisible(m_undo, m == Written);
        u.setVisible(m_again, m == Written);
        u.setVisible(m_close, m == Refused || m == TooLong);
        u.setVisible(m_checkNote, m == Written);
        if (m != Written && m != Refused) u.setTone(m_card, Ui::Ai);
        P.relayout();
    }

    void start(const OUString &style, const OUString &extra, const OUString &doneWord, bool below)
    {
        const Json &s = P.status(true);
        if (m_state.show(P.ui(), s, "rewrite")) {
            show(Blocked);
            return;
        }
        Reference<text::XTextRange> r = selection(P);
        if (!r.is() && m_mode == Written && m_orig.is()) r.set(m_orig, UNO_QUERY);
        if (!r.is()) {
            selectionChanged();
            return;
        }
        m_origText = r->getString();
        const int words = countWords(m_origText);
        if (words > kWordsAtOnce) {
            P.ui().setText(m_longBody, modelName(s) + S(" reads about ") + grouped(kWordsAtOnce) +
                                           S(" words at a time. Rewrite a few pages at a time, or use Ask about this document, which reads it in parts."));
            P.ui().setFraction(m_longBar, 1.0);
            P.ui().setText(m_longNote, S("Selected: ") + grouped(words) + S(" words, ") + S("over the limit ") +
                                           OUString::number(double(int(words * 10.0 / kWordsAtOnce)) / 10.0) + S(" times."));
            show(TooLong);
            return;
        }
        m_orig = r->getText()->createTextCursorByRange(r);
        m_style = style;
        m_extra = extra;
        m_doneWord = doneWord;
        m_below = below;
        m_text = OUString();
        m_new.clear();
        m_try = 0;
        m_started = nowSeconds();
        if (m_answer) m_answer->cancel();
        m_first = rewriteRequest(style, m_origText, extra);
        m_answer = Answer::ask(P.ctx(), askLine(task().c_str(), "office-rewrite", handed(), {{"user", m_first}}), this);
        P.ui().setText(m_cardTitle, S("✦ ") + doneWord + S("…"));
        P.ui().setText(m_before, S("Before: ") + clip(m_origText));
        P.ui().setText(m_after, S("After: …"));
        show(Streaming);
    }

    std::string task() const { return U8(S("rewrite:") + m_style); }
    std::vector<Handed> handed() const
    {
        return {{"text", "The selected text", sal_Int64(countWords(m_origText))}, {"choice", U8(m_doneWord), 0}};
    }

    // The second try: the first answer and what was wrong with it
    void retry(const OUString &problem)
    {
        m_try = 1;
        if (m_answer) m_answer->used("tried again");
        const std::vector<Message> msgs{{"user", m_first}, {"assistant", m_text}, {"user", rewriteRetry(m_style, m_origText, m_extra, problem)}};
        m_text = OUString();
        m_answer = Answer::ask(P.ctx(), askLine(task().c_str(), "office-rewrite", handed(), msgs, 1), this);
        P.ui().setText(m_cardTitle, S("✦ Trying again: ") + problem);
        P.ui().setText(m_after, S("After: …"));
        P.relayout();
    }

    void refused(const OUString &why)
    {
        Ui &u = P.ui();
        u.setText(m_cardTitle, S("✦ It didn't rewrite this"));
        u.setText(m_after, why + S("\nNothing in the document changed."));
        u.setTone(m_card, Ui::Bad);
        if (m_answer) m_answer->used("not written");
        m_answer.reset();
        show(Refused);
    }

    void finish(const char *used)
    {
        if (m_answer) {
            if (used) m_answer->used(used);
            else m_answer->cancel();
        }
        m_answer.reset();
        m_orig.clear();
        m_new.clear();
        show(Idle);
        selectionChanged();
    }

    StateCard m_state;
    int m_selected = -1, m_buttons[5] = {-1, -1, -1, -1, -1};
    int m_langLabel = -1, m_putLabel = -1, m_lang = -1, m_put = -1, m_translate = -1, m_howLabel = -1, m_how = -1, m_rewrite = -1;
    int m_long = -1, m_longTitle = -1, m_longBody = -1, m_longBar = -1, m_longNote = -1, m_longEnd = -1;
    int m_card = -1, m_cardTitle = -1, m_before = -1, m_after = -1, m_facts = -1, m_cardNote = -1, m_cardEnd = -1;
    int m_stop = -1, m_keep = -1, m_undo = -1, m_again = -1, m_close = -1, m_checkNote = -1;
    Mode m_mode = Idle;
    std::shared_ptr<Answer> m_answer;
    Reference<text::XTextCursor> m_orig, m_new;
    OUString m_origText, m_text, m_style, m_extra, m_doneWord, m_first;
    bool m_below = false;
    int m_try = 0;
    double m_started = 0;
};

// ===================================================================================
// Ask about this document
// ===================================================================================
struct Para
{
    OUString text;
    sal_Int16 page;
};

class DocumentSection : public Section
{
public:
    using Section::Section;

    void build() override
    {
        Ui &u = P.ui();
        m_state.build(u);
        // What would be handed
        m_offer = u.cardBegin(Ui::Ai);
        u.label(S("Hand the professor this whole document?"), Ui::CardTitle);
        u.label(S("Only its words go, tables included: not the pictures, comments, hidden text or the file's details."), Ui::CardBody);
        u.cardEnd();
        m_facts = u.label(OUString(), Ui::Body);
        m_reads = u.label(OUString(), Ui::Small);
        m_bar = u.bar(0);
        m_readsNote = u.label(OUString(), Ui::Small);
        m_thenLabel = u.label(S("Then"), Ui::Small);
        u.sameRow();
        m_lengthLabel = u.label(S("Length"), Ui::Small);
        m_then = u.list({S("Summarise it"), S("List the dates and numbers"), S("List what's still to do"), S("Answer my question below")}, 0);
        u.sameRow();
        m_length = u.list({S("Three points"), S("Five points"), S("Eight points")}, 1);
        m_hand = u.button(S("Hand it over"), S("hand"), true);
        u.sameRow(0);
        m_check = u.button(S("Check again"), S("check"));
        m_offerEnd = m_check;
        // The answer
        m_card = u.cardBegin(Ui::Ai);
        m_cardTitle = u.label(OUString(), Ui::CardTitle);
        m_partBar = u.bar(0);
        m_cardBody = u.label(OUString(), Ui::CardBody);
        m_cardModel = u.label(OUString(), Ui::CardSmall);
        u.cardEnd();
        m_cardEnd = u.count() - 1;
        m_stop = u.button(S("Stop"), S("stop"));
        m_insert = u.button(S("Insert at the cursor"), S("insert"), true);
        u.sameRow(0);
        m_copy = u.button(S("Copy"), S("copy"));
        u.sameRow(0);
        m_new = u.button(S("Start over"), S("new"));
        m_pages = u.label(S("Page numbers point to where each point came from."), Ui::Small);
        // Follow-ups
        m_qLabel = u.label(S("Ask about the document"), Ui::Heading);
        m_question = u.edit(2);
        m_ask = u.button(S("Ask"), S("ask"), true);
        m_qNote = u.label(S("Follow-ups use the copy it was handed. If you edit the document, it asks before handing the new one."), Ui::Small);
        show(Offer);
        m_state.show(u, P.status(), "document");
    }

    void shown() override
    {
        const bool b = m_state.show(P.ui(), P.status(true), "document");
        if (b) show(Blocked);
        else if (m_mode == Blocked || m_mode == Offer) {
            measure();
            show(Offer);
        }
    }

    void command(const OUString &cmd) override
    {
        if (cmd == "fx:settings") {
            if (blocked(P.status()) == "unreachable") shown();
            else P.openSettings();
        } else if (cmd == "check") {
            measure();
            show(Offer);
        } else if (cmd == "hand") {
            hand();
        } else if (cmd == "stop") {
            m_stopAll = true;
            if (m_answer) m_answer->stop();
        } else if (cmd == "insert") {
            insert();
        } else if (cmd == "copy") {
            copyText(P.ctx(), m_last);
            if (m_answer) m_answer->used("copied");
        } else if (cmd == "new") {
            if (m_answer) m_answer->cancel();
            m_answer.reset();
            m_history.clear();
            measure();
            show(Offer);
        } else if (cmd == "ask") {
            followUp();
        }
    }

    bool run(const OUString &action) override
    {
        if (action == "document") {
            measure();
            show(Offer);
            return true;
        }
        if (action.startsWith(S("ask:"))) {
            // "Ask about it…" from the right-click menu: the selection as the question's subject
            P.ui().setText(m_question, S("About “") + action.copy(4).copy(0, std::min<sal_Int32>(200, action.getLength() - 4)) + S("”: "));
            P.ui().focus(m_question);
            measure();
            show(Offer);
            return true;
        }
        return false;
    }

    void closing() override
    {
        if (m_answer) m_answer->cancel();
        m_answer.reset();
    }

    void answerTokens(const OUString &t) override
    {
        m_text += t;
        if (m_part < 0 || m_part == int(m_parts.size())) {
            P.ui().setText(m_cardBody, m_prefix + m_text.trim());
        }
        P.ui().setText(m_cardTitle, m_title + S(" · ") + N(int(nowSeconds() - m_started)) + S(" s"));
        P.relayout();
    }

    void answerDone(const Json &d) override
    {
        if (!d["text"].s.empty()) m_text = d["text"].str();
        m_modelName = d["modelName"].str();
        if (m_part >= 0 && m_part < int(m_parts.size())) {
            // One part read: its notes kept for the last step
            m_notes += S("Part ") + N(m_part + 1) + S(":\n") + m_text.trim() + S("\n\n");
            ++m_part;
            if (!m_stopAll && m_part < int(m_parts.size())) askPart();
            else if (!m_stopAll) askFinal();
            else stopped();
            return;
        }
        m_last = m_text.trim();
        m_history.push_back({"assistant", m_last});
        const int secs = int(nowSeconds() - m_started + 0.5);
        P.ui().setText(m_cardTitle, m_title);
        P.ui().setText(m_cardBody, m_prefix + m_last);
        P.ui().setText(m_cardModel, S("Read ") + grouped(m_words) + S(" words in ") +
                                        (secs < 90 ? N(secs) + S(" s") : N(secs / 60) + S(" min ") + N(secs % 60) + S(" s")) + S(" · ") + m_modelName);
        show(Answered);
    }

    void answerFailed(const OUString &why) override
    {
        P.ui().setText(m_cardTitle, S("✦ It couldn't answer"));
        P.ui().setText(m_cardBody, why);
        P.ui().setText(m_cardModel, OUString());
        P.ui().setTone(m_card, Ui::Bad);
        // Nothing to insert or copy, and the question that got no answer
        // doesn't stay in the conversation
        m_last = OUString();
        if (!m_history.empty() && m_history.back().role == "user") m_history.pop_back();
        m_answer.reset();
        show(Answered);
    }

private:
    enum Mode { Offer, Reading, Answered, Blocked };

    void show(Mode m)
    {
        m_mode = m;
        Ui &u = P.ui();
        u.setVisible(m_offer, m_offerEnd, m == Offer);
        u.setVisible(m_bar, m == Offer);
        u.setVisible(m_card, m_cardEnd, m == Reading || m == Answered);
        u.setVisible(m_partBar, m == Reading && !m_parts.empty());
        u.setVisible(m_cardModel, m == Answered);
        u.setVisible(m_stop, m == Reading);
        u.setVisible(m_insert, m == Answered && !m_last.isEmpty());
        u.setVisible(m_copy, m == Answered && !m_last.isEmpty());
        u.setVisible(m_new, m == Answered);
        u.setVisible(m_pages, m == Answered && !m_last.isEmpty());
        u.setVisible(m_qLabel, m_qNote, m == Answered || m == Offer);
        u.setVisible(m_qNote, m == Answered);
        if (m == Offer) u.setTone(m_card, Ui::Ai);
        P.relayout();
    }

    // The document's words, paragraph by paragraph, with the page each starts on
    std::vector<Para> read(int *pictures, int *comments)
    {
        std::vector<Para> out;
        Reference<frame::XModel> model = P.model();
        Reference<text::XTextDocument> doc(model, UNO_QUERY);
        if (!doc.is()) return out;
        Reference<text::XTextViewCursor> vc = viewCursor(P);
        Reference<text::XPageCursor> pc(vc, UNO_QUERY);
        Reference<text::XTextRange> back = vc.is() ? as<text::XTextRange>(vc->getText()->createTextCursorByRange(vc->getStart())) : nullptr;
        model->lockControllers();
        try {
            Reference<container::XEnumerationAccess> ea(doc->getText(), UNO_QUERY);
            Reference<container::XEnumeration> en = ea->createEnumeration();
            int n = 0;
            sal_Int16 page = 1;
            while (en->hasMoreElements()) {
                const Any element = en->nextElement();
                Reference<lang::XServiceInfo> si(element, UNO_QUERY);
                // A table: its rows, the cells separated by " | ", on the page it starts on
                if (si.is() && si->supportsService(S("com.sun.star.text.TextTable"))) {
                    Reference<text::XTextTable> tbl(element, UNO_QUERY);
                    Reference<table::XCellRange> cells(element, UNO_QUERY);
                    if (!tbl.is() || !cells.is()) continue;
                    // (from its first cell: the table's own anchor gives page 0)
                    if (pc.is()) {
                        try {
                            Reference<text::XText> first(cells->getCellByPosition(0, 0), UNO_QUERY);
                            if (first.is()) {
                                vc->gotoRange(first->getStart(), false);
                                if (pc->getPage() > 0) page = pc->getPage();
                            }
                        } catch (...) {
                        }
                    }
                    const sal_Int32 rows = tbl->getRows()->getCount(), cols = tbl->getColumns()->getCount();
                    for (sal_Int32 r = 0; r < rows && r < 500; ++r) {
                        OUStringBuffer line;
                        for (sal_Int32 c = 0; c < cols && c < 40; ++c) {
                            try {
                                Reference<text::XText> t(cells->getCellByPosition(c, r), UNO_QUERY);
                                if (c) line.append(S(" | "));
                                if (t.is()) line.append(t->getString().replace('\n', ' ').replace(sal_Unicode(0x2029), ' '));
                            } catch (...) {
                            }
                        }
                        const OUString row = line.makeStringAndClear();
                        if (!row.replaceAll(S("|"), OUString()).trim().isEmpty()) out.push_back({row, page});
                    }
                    ++n;
                    continue;
                }
                Reference<text::XTextRange> para(element, UNO_QUERY);
                if (!para.is()) continue;
                if (si.is() && !si->supportsService(S("com.sun.star.text.Paragraph"))) continue;
                const OUString t = para->getString();
                // The page: every paragraph's for short documents, every tenth's for long ones
                if (pc.is() && (n < 400 || n % 10 == 0)) {
                    try {
                        vc->gotoRange(para->getStart(), false);
                        if (pc->getPage() > 0) page = pc->getPage();
                    } catch (...) {
                    }
                }
                ++n;
                if (!t.trim().isEmpty()) out.push_back({t, page});
            }
        } catch (...) {
        }
        if (vc.is() && back.is()) {
            try {
                vc->gotoRange(back, false);
            } catch (...) {
            }
        }
        model->unlockControllers();
        // What stays out
        Reference<document::XDocumentPropertiesSupplier> dps(model, UNO_QUERY);
        if (pictures && dps.is()) {
            const Sequence<beans::NamedValue> st = dps->getDocumentProperties()->getDocumentStatistics();
            for (sal_Int32 i = 0; i < st.getLength(); ++i)
                if (st[i].Name == "ImageCount") st[i].Value >>= *pictures;
        }
        if (comments) {
            *comments = 0;
            Reference<text::XTextFieldsSupplier> fs(model, UNO_QUERY);
            if (fs.is()) {
                Reference<container::XEnumeration> fe = fs->getTextFields()->createEnumeration();
                while (fe->hasMoreElements()) {
                    Reference<lang::XServiceInfo> f(fe->nextElement(), UNO_QUERY);
                    if (f.is() && f->supportsService(S("com.sun.star.text.textfield.Annotation"))) ++*comments;
                }
            }
        }
        return out;
    }

    OUString title() const
    {
        Reference<frame::XTitle> t(P.model(), UNO_QUERY);
        return t.is() ? t->getTitle() : S("This document");
    }

    void measure()
    {
        int pictures = 0, comments = 0;
        m_paras = read(&pictures, &comments);
        m_words = 0;
        sal_Int64 bytes = 0;
        sal_Int16 pages = 1;
        for (const Para &p : m_paras) {
            m_words += countWords(p.text);
            bytes += sal_Int64(U8(p.text).size()) + 1;
            pages = std::max(pages, p.page);
        }
        sal_Int32 pageCount = 0;
        if (prop(P.controller(), "PageCount") >>= pageCount) pages = sal_Int16(std::max<sal_Int32>(pages, pageCount));
        m_bytes = bytes;
        OUString left;
        if (pictures) left += N(pictures) + (pictures == 1 ? S(" picture") : S(" pictures"));
        if (comments) left += (left.isEmpty() ? OUString() : S(", ")) + N(comments) + (comments == 1 ? S(" comment") : S(" comments"));
        Ui &u = P.ui();
        u.setText(m_facts, S("Document: ") + title() + S("\nPages: ") + N(pages) + S("\nWords: ") + grouped(m_words) +
                               S("\nSize of the text: ") + kb(bytes) + S("\nLeft out: ") + (left.isEmpty() ? S("nothing") : left));
        const Json &s = P.status();
        const int parts = std::max(1, (m_words + kWordsAtOnce - 1) / kWordsAtOnce);
        if (parts == 1) {
            u.setText(m_reads, S("Reads it in one go: ") + grouped(m_words) + S(" of ~") + grouped(kWordsAtOnce) + S(" words"));
            u.setFraction(m_bar, double(m_words) / kWordsAtOnce);
            u.setText(m_readsNote, modelName(s) + S(" reads about ") + grouped(kWordsAtOnce) + S(" words at a time."));
        } else {
            u.setText(m_reads, S("Too long for one go: ") + grouped(m_words) + S(" words; it reads it in ") + N(parts) + S(" parts"));
            u.setFraction(m_bar, 1.0);
            u.setText(m_readsNote, modelName(s) + S(" reads about ") + grouped(kWordsAtOnce) + S(" words at a time. It reads it in ") + N(parts) +
                                       S(" parts, sums up each, then puts them together. The first part shows how long the rest will take."));
        }
    }

    // [p. 3] markers before each paragraph whose page changes
    static OUString marked(const std::vector<Para> &paras, size_t from, size_t to)
    {
        OUStringBuffer b;
        sal_Int16 last = -1;
        for (size_t i = from; i < to && i < paras.size(); ++i) {
            if (paras[i].page != last) {
                b.append(S("[p. ") + N(paras[i].page) + S("] "));
                last = paras[i].page;
            }
            b.append(paras[i].text);
            b.append(sal_Unicode('\n'));
        }
        return b.makeStringAndClear();
    }

    OUString what() const
    {
        static const char *const asks[] = {"Summarise it: the most important facts", "List the dates and numbers in it", "List what's still to be done in it"};
        static const char *const lengths[] = {"in three points", "in five points", "in eight points"};
        const int t = P.ui().selected(m_then), l = std::clamp(P.ui().selected(m_length), 0, 2);
        if (t == 3) {
            const OUString q = P.ui().text(m_question).trim();
            return q.isEmpty() ? S("Summarise it in five points") : q;
        }
        return S(asks[std::clamp(t, 0, 2)]) + S(" ") + S(lengths[l]);
    }

    void hand()
    {
        const Json &s = P.status(true);
        if (m_state.show(P.ui(), s, "document")) {
            show(Blocked);
            return;
        }
        if (m_paras.empty()) measure();
        if (m_paras.empty()) return;
        m_request = what();
        m_history.clear();
        m_notes = OUString();
        m_stopAll = false;
        m_started = nowSeconds();
        m_title = S("✦ ") + (P.ui().selected(m_then) == 0 ? S("Summary") : S("Answer")) + S(" · ") + title();
        m_prefix = OUString();
        // Parts of about kWordsAtOnce words, cut between paragraphs
        m_parts.clear();
        size_t from = 0;
        int words = 0;
        for (size_t i = 0; i < m_paras.size(); ++i) {
            words += countWords(m_paras[i].text);
            if (words > kWordsAtOnce && i > from) {
                m_parts.push_back({from, i});
                from = i;
                words = countWords(m_paras[i].text);
            }
        }
        m_parts.push_back({from, m_paras.size()});
        if (m_parts.size() == 1) {
            m_parts.clear();
            m_part = -1;
            m_docText = marked(m_paras, 0, m_paras.size());
            m_history.push_back({"user", S("The document “") + title() + S("”, its paragraphs marked with their pages:\n") + between("document", m_docText) +
                                             S("\n\n") + m_request + (m_request.endsWith(S("?")) || m_request.endsWith(S(".")) ? OUString() : S("."))});
            ask("document", m_history, m_request);
            P.ui().setText(m_cardBody, S("Reading ") + grouped(m_words) + S(" words…"));
        } else {
            m_part = 0;
            askPart();
        }
        if (m_parts.empty()) P.ui().setText(m_cardTitle, m_title);
        P.ui().setTone(m_card, Ui::Ai);
        show(Reading);
    }

    void askPart()
    {
        const auto &range = m_parts[size_t(m_part)];
        m_text = OUString();
        const OUString partText = marked(m_paras, range.first, range.second);
        ask("document-part", {{"user", S("Part ") + N(m_part + 1) + S(" of ") + N(int(m_parts.size())) + S(" of the document “") + title() +
                                           S("”, its paragraphs marked with their pages:\n") + between("part", partText) +
                                           S("\n\nNote what in this part matters for this request: ") + m_request}},
            m_request, "office-parts");
        const int left = int(m_parts.size()) - m_part;
        OUString tl;
        if (m_part > 0) {
            // As long again for each part still to read, and one more for putting them together
            const int per = int((nowSeconds() - m_started) / m_part + 0.5);
            const int secs = per * left + per / 2;
            tl = secs < 60 ? S("about ") + N(std::max(1, secs)) + S(" s") : S("about ") + N(secs / 60) + S(" min ") + N(secs % 60) + S(" s");
        }
        P.ui().setText(m_cardTitle, S("✦ Reading in parts"));
        P.ui().setText(m_cardBody, S("Part ") + N(m_part + 1) + S(" of ") + N(int(m_parts.size())) + S(", pages ") + N(m_paras[range.first].page) +
                                       S("–") + N(m_paras[range.second - 1].page) + (tl.isEmpty() ? S(" · the first part shows how long the rest takes") : S(" · ") + tl + S(" left")) +
                                       S(". You can keep working in the document."));
        P.ui().setFraction(m_partBar, double(m_part) / double(m_parts.size()));
        P.relayout();
    }

    void askFinal()
    {
        m_part = int(m_parts.size());
        m_history.clear();
        m_docText = m_notes;
        m_history.push_back({"user", S("Notes from each part of the document “") + title() + S("”, each with its page:\n") + between("notes", m_notes) +
                                         S("\n\n") + m_request + (m_request.endsWith(S("?")) || m_request.endsWith(S(".")) ? OUString() : S(".")) +
                                         S(" From these notes only; keep each point's page as it is in the notes.")});
        ask("document", m_history, m_request);
        P.ui().setText(m_cardTitle, S("✦ Putting the parts together"));
        P.ui().setFraction(m_partBar, 1.0);
    }

    void stopped()
    {
        P.ui().setText(m_cardTitle, S("✦ Stopped"));
        P.ui().setText(m_cardBody, S("It stopped reading after part ") + N(m_part) + S("."));
        show(Answered);
    }

    void ask(const char *task, const std::vector<Message> &messages, const OUString &, const char *purpose = "office-document")
    {
        m_text = OUString();
        if (m_answer) m_answer->cancel();
        // (the log gets the option's name, never the person's own question)
        const bool own = P.ui().selected(m_then) == 3;
        m_answer = Answer::ask(P.ctx(),
                               askLine(task, purpose, {{"document", "The document's words", m_bytes},
                                                       own ? Handed{"request", "Your question", m_request.getLength()} : Handed{"choice", U8(m_request), 0}},
                                       messages),
                               this);
    }

    void followUp()
    {
        const OUString q = P.ui().text(m_question).trim();
        if (q.isEmpty()) {
            P.ui().focus(m_question);
            return;
        }
        if (m_history.empty()) {
            // Not handed yet: hand it with this question
            P.ui().select(m_then, 3);
            hand();
            return;
        }
        m_history.push_back({"user", q});
        m_prefix = S("You: ") + q + S("\n\n");
        P.ui().setTone(m_card, Ui::Ai);
        m_started = nowSeconds();
        m_part = -1;
        m_parts.clear();
        m_text = OUString();
        if (m_answer) m_answer->cancel();
        sal_Int64 qsize = 0;
        for (const Message &m : m_history) qsize += m.content.getLength();
        m_answer = Answer::ask(P.ctx(), askLine("document-followup", "office-document", {{"document", "The document's words (handed once)", m_bytes},
                                                                                           {"request", "Your question", q.getLength()}},
                                                m_history),
                               this);
        P.ui().setText(m_question, OUString());
        P.ui().setText(m_cardTitle, S("✦ Answer"));
        P.ui().setText(m_cardBody, m_prefix + S("…"));
        m_title = S("✦ Answer");
        show(Reading);
    }

    void insert()
    {
        try {
            Reference<frame::XModel> model = P.model();
            Reference<text::XTextViewCursor> vc = viewCursor(P);
            Reference<text::XText> text = vc->getText();
            Reference<document::XUndoManager> u = undoManager(model);
            u->enterUndoContext(S("Professor: insert"));
            {
                RecordOff rec(model);
                OUString lead, trail;
                joins(vc->getEnd(), false, lead, trail);
                writeMarked(text, text->createTextCursorByRange(vc->getEnd()), lead + cleanForDocument(m_last) + trail);
            }
            u->leaveUndoContext();
            if (m_answer) m_answer->used("inserted");
        } catch (...) {
        }
    }

    StateCard m_state;
    int m_offer = -1, m_facts = -1, m_reads = -1, m_bar = -1, m_readsNote = -1, m_thenLabel = -1, m_lengthLabel = -1, m_then = -1, m_length = -1;
    int m_hand = -1, m_check = -1, m_offerEnd = -1;
    int m_card = -1, m_cardTitle = -1, m_partBar = -1, m_cardBody = -1, m_cardModel = -1, m_cardEnd = -1;
    int m_stop = -1, m_insert = -1, m_copy = -1, m_new = -1, m_pages = -1, m_qLabel = -1, m_question = -1, m_ask = -1, m_qNote = -1;
    Mode m_mode = Offer;
    std::shared_ptr<Answer> m_answer;
    std::vector<Para> m_paras;
    std::vector<std::pair<size_t, size_t>> m_parts;
    std::vector<Message> m_history;
    int m_part = -1, m_words = 0;
    sal_Int64 m_bytes = 0;
    bool m_stopAll = false;
    OUString m_text, m_last, m_request, m_notes, m_docText, m_title, m_prefix, m_modelName;
    double m_started = 0;
};
}

std::unique_ptr<Section> makeWriteSection(Panel &p) { return std::unique_ptr<Section>(new WriteSection(p)); }
std::unique_ptr<Section> makeRewriteSection(Panel &p) { return std::unique_ptr<Section>(new RewriteSection(p)); }
std::unique_ptr<Section> makeDocumentSection(Panel &p) { return std::unique_ptr<Section>(new DocumentSection(p)); }
}
