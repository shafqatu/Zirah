// Zirah AI inside Zirah Office: writing into a document the way the
// boards decided. Every change by the assistant is a tracked change by
// "Zirah AI" (its own author, whatever the document's own change tracking)
// and one Undo step; Keep accepts it, Undo takes it out.
#pragma once

#include "common.hxx"

#include <com/sun/star/document/XUndoManager.hpp>
#include <com/sun/star/frame/XController.hpp>
#include <com/sun/star/frame/XModel.hpp>
#include <com/sun/star/text/XText.hpp>
#include <com/sun/star/text/XTextCursor.hpp>
#include <com/sun/star/text/XTextRange.hpp>

namespace zirahai
{
extern const char *const kAuthor;   // "Zirah AI"

Reference<css::document::XUndoManager> undoManager(const Reference<css::frame::XModel> &model);

// The document's own change tracking off while the assistant writes
class RecordOff
{
public:
    explicit RecordOff(const Reference<css::frame::XModel> &model);
    ~RecordOff();

private:
    Reference<css::beans::XPropertySet> m_doc;
    Reference<css::frame::XModel> m_model;
    bool m_was = false;
};

// No Undo steps for what happens while it's held (the words streaming in)
class UndoLock
{
public:
    explicit UndoLock(const Reference<css::frame::XModel> &model);
    ~UndoLock();

private:
    Reference<css::document::XUndoManager> m_undo;
};

// The assistant's words, ready for a document: no Markdown, no quotes around
// it all, paragraphs separated by one break ('\r', Writer's paragraph break)
OUString cleanForDocument(const OUString &answer);

// Writes TEXT at the collapsed range AT (which moves behind it) and marks it
// as inserted by "Zirah AI"; returns a cursor over what was written
Reference<css::text::XTextCursor> writeMarked(const Reference<css::text::XText> &text, const Reference<css::text::XTextRange> &at,
                                              const OUString &cleaned);
inline Reference<css::text::XTextCursor> writeMarked(const Reference<css::text::XText> &text, const Reference<css::text::XTextCursor> &at,
                                                     const OUString &cleaned)
{
    return writeMarked(text, as<css::text::XTextRange>(at), cleaned);
}
// Marks RANGE as deleted by "Zirah AI" (it stays, struck through, until Keep)
void markDeleted(const Reference<css::text::XTextRange> &range);

// Keep: the tracked changes in RANGE accepted; Undo: rejected. (Never Writer's
// own Undo step: the marks are made through the API, which Writer can't undo,
// so an undone step leaves an empty "Zirah AI" change, or struck-through words)
void acceptChanges(const Reference<css::frame::XFrame> &frame, const Reference<css::uno::XComponentContext> &ctx,
                   const Reference<css::text::XTextRange> &range);
void rejectChanges(const Reference<css::frame::XFrame> &frame, const Reference<css::uno::XComponentContext> &ctx,
                   const Reference<css::text::XTextRange> &range);

// Names, numbers and dates of the original that the new text changed or
// dropped, and numbers it added: "" when all are kept
struct FactCheck
{
    std::vector<OUString> kept, missing, added;
    OUString summary() const;   // "Numbers kept: 4,200 · 5,000" or "Check: …"
    bool clean() const { return missing.empty() && added.empty(); }
};
FactCheck checkFacts(const OUString &original, const OUString &rewritten, bool namesToo);

// ---- Rewrites (Writer's selection, Impress's box): what to ask, and whether
// the answer is right. STYLE: shorten, plainer, friendlier, formal, spelling,
// translate (EXTRA: the language) or custom (EXTRA: the person's own words).

// The instruction, with numbers where they help ("about 26 words (it has 39)")
OUString rewriteInstruction(const OUString &style, const OUString &original, const OUString &extra);
// The whole request: the instruction, then the text between <text> markers
OUString rewriteRequest(const OUString &style, const OUString &original, const OUString &extra);
// What's wrong with RESULT, in a few words ("it isn't shorter: 39 → 39 words",
// "a number changed: “three” became “two”"), or "" when it looks right
OUString rewriteProblem(const OUString &style, const OUString &original, const OUString &result, const OUString &extra);
// The second try's request: what was wrong, then the instruction again
OUString rewriteRetry(const OUString &style, const OUString &original, const OUString &extra, const OUString &problem);

// Puts text on the clipboard
void copyText(const Reference<css::uno::XComponentContext> &ctx, const OUString &text);
}
