// Urdu and Pashto in Writer (docs/design.md, "Urdu and Pashto": Zirah
// Office): a paragraph turns to the direction of the first letter typed in
// it. Start a paragraph with an Urdu or Pashto letter and it reads from the
// right (and its alignment turns with it); start one with a Latin letter in
// an Urdu document and it reads from the left. LibreOffice's own commands do
// it (Format › Right-to-Left, .uno:ParaRightToLeft), so it's one step to
// undo, and the person decides after that: a paragraph is looked at once,
// while its first few letters are typed, never again (an undone or a
// hand-set direction stays). Writer only; nothing else is read or written.
#include "direction.hxx"

#include <com/sun/star/awt/AsyncCallback.hpp>
#include <com/sun/star/awt/XCallback.hpp>
#include <com/sun/star/awt/XRequestCallback.hpp>
#include <com/sun/star/beans/PropertyValue.hpp>
#include <com/sun/star/container/XEnumeration.hpp>
#include <com/sun/star/container/XEnumerationAccess.hpp>
#include <com/sun/star/container/XNameAccess.hpp>
#include <com/sun/star/frame/DispatchHelper.hpp>
#include <com/sun/star/frame/XController.hpp>
#include <com/sun/star/frame/XDispatchHelper.hpp>
#include <com/sun/star/frame/XDispatchProvider.hpp>
#include <com/sun/star/frame/XFrame.hpp>
#include <com/sun/star/lang/EventObject.hpp>
#include <com/sun/star/lang/XServiceInfo.hpp>
#include <com/sun/star/style/XStyleFamiliesSupplier.hpp>
#include <com/sun/star/text/WritingMode2.hpp>
#include <com/sun/star/text/XParagraphCursor.hpp>
#include <com/sun/star/text/XText.hpp>
#include <com/sun/star/text/XTextViewCursor.hpp>
#include <com/sun/star/text/XTextViewCursorSupplier.hpp>
#include <com/sun/star/util/XModifyBroadcaster.hpp>
#include <com/sun/star/util/XModifyListener.hpp>
#include <cppuhelper/implbase2.hxx>
#include <cppuhelper/weakref.hxx>

#include <set>

using namespace ::com::sun::star;

namespace zirahai
{
namespace
{
// A letter's direction: 1 right to left (Urdu, Pashto, Arabic, Persian,
// Hebrew), -1 left to right, 0 neither (digits, spaces, signs, ، ؟ ۔)
int letterDirection(sal_Unicode c)
{
    if ((c >= 0x0590 && c <= 0x08FF) || (c >= 0xFB1D && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFC)) {
        if ((c >= 0x0660 && c <= 0x066C) || (c >= 0x06F0 && c <= 0x06F9)) return 0;   // digits and their signs
        if (c == 0x060C || c == 0x061B || c == 0x061F || c == 0x06D4 || c == 0x0640) return 0;   // ، ؛ ؟ ۔ ـ
        if ((c >= 0x064B && c <= 0x065F) || c == 0x0670) return 0;   // vowel marks
        return 1;
    }
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) return -1;
    if (c >= 0x00C0 && c < 0x0590 && c != 0x00D7 && c != 0x00F7) return -1;   // Latin, Greek, Cyrillic, Armenian
    if ((c >= 0x0900 && c < 0x2000) || (c >= 0x3040 && c < 0xD800) || (c >= 0xF900 && c < 0xFB1D)) return -1;   // Indic, CJK, …
    return 0;
}

std::set<frame::XModel *> &watched()
{
    static std::set<frame::XModel *> s;
    return s;
}

class Watch : public cppu::WeakImplHelper2<util::XModifyListener, awt::XCallback>
{
public:
    Watch(const Reference<uno::XComponentContext> &ctx, const Reference<frame::XModel> &model) : m_ctx(ctx), m_model(model), m_key(model.get()) {}

    // A change in the document: looked at once the keystroke is done
    void SAL_CALL modified(const lang::EventObject &) override
    {
        if (m_busy || m_pending) return;
        try {
            Reference<awt::XRequestCallback> later = awt::AsyncCallback::create(m_ctx);
            m_pending = true;
            later->addCallback(this, Any());
        } catch (...) {
            m_pending = false;
        }
    }
    void SAL_CALL disposing(const lang::EventObject &) override
    {
        watched().erase(m_key);
        m_decided.clear();
    }
    void SAL_CALL notify(const Any &) override
    {
        m_pending = false;
        try {
            check();
        } catch (...) {
        }
    }

private:
    void check()
    {
        Reference<frame::XModel> model(m_model.get(), UNO_QUERY);
        Reference<frame::XController> controller(model.is() ? model->getCurrentController() : nullptr);
        Reference<text::XTextViewCursorSupplier> views(controller, UNO_QUERY);
        Reference<text::XTextViewCursor> view(views.is() ? views->getViewCursor() : nullptr);
        if (!view.is() || !view->isCollapsed()) return;
        Reference<text::XText> text = view->getText();
        if (!text.is()) return;
        Reference<text::XParagraphCursor> para(text->createTextCursorByRange(view->getStart()), UNO_QUERY);
        if (!para.is()) return;
        para->gotoStartOfParagraph(false);
        para->gotoEndOfParagraph(true);
        const OUString words = para->getString();
        // Only while a paragraph's first few letters are typed
        if (words.isEmpty() || words.getLength() > 12) return;
        int want = 0;
        for (sal_Int32 i = 0; i < words.getLength() && !want; ++i) want = letterDirection(words[i]);
        if (!want) return;
        // The paragraph itself; each is looked at once
        Reference<container::XEnumerationAccess> parts(para, UNO_QUERY);
        Reference<container::XEnumeration> e(parts.is() ? parts->createEnumeration() : nullptr);
        Reference<uno::XInterface> paragraph;
        if (e.is() && e->hasMoreElements()) e->nextElement() >>= paragraph;
        if (!paragraph.is()) return;
        for (const Reference<uno::XInterface> &d : m_decided)
            if (d == paragraph) return;
        m_decided.push_back(paragraph);
        if (m_decided.size() > 64) m_decided.erase(m_decided.begin());
        // Which way it reads now: its own direction, or its page's
        Reference<beans::XPropertySet> props(paragraph, UNO_QUERY);
        if (!props.is()) return;
        sal_Int16 mode = text::WritingMode2::PAGE;
        props->getPropertyValue(S("WritingMode")) >>= mode;
        bool rightToLeft = mode == text::WritingMode2::RL_TB;
        if (mode == text::WritingMode2::PAGE || mode == text::WritingMode2::CONTEXT) rightToLeft = pageRightToLeft(model, props);
        if ((want == 1) == rightToLeft) return;
        // LibreOffice's own command: the alignment turns too, one step to undo
        Reference<frame::XDispatchProvider> target(controller->getFrame(), UNO_QUERY);
        if (!target.is()) return;
        m_busy = true;
        try {
            frame::DispatchHelper::create(m_ctx)->executeDispatch(target, want == 1 ? S(".uno:ParaRightToLeft") : S(".uno:ParaLeftToRight"),
                                                                  S(""), 0, Sequence<beans::PropertyValue>());
        } catch (...) {
        }
        m_busy = false;
    }

    static bool pageRightToLeft(const Reference<frame::XModel> &model, const Reference<beans::XPropertySet> &paragraph)
    {
        try {
            OUString pageStyle;
            paragraph->getPropertyValue(S("PageStyleName")) >>= pageStyle;
            Reference<style::XStyleFamiliesSupplier> families(model, UNO_QUERY);
            if (pageStyle.isEmpty() || !families.is()) return false;
            Reference<container::XNameAccess> pages(families->getStyleFamilies()->getByName(S("PageStyles")), UNO_QUERY);
            Reference<beans::XPropertySet> page(pages.is() ? pages->getByName(pageStyle) : Any(), UNO_QUERY);
            sal_Int16 mode = text::WritingMode2::LR_TB;
            if (page.is()) page->getPropertyValue(S("WritingMode")) >>= mode;
            return mode == text::WritingMode2::RL_TB;
        } catch (...) {
            return false;
        }
    }

    Reference<uno::XComponentContext> m_ctx;
    uno::WeakReference<frame::XModel> m_model;
    frame::XModel *m_key;
    std::vector<Reference<uno::XInterface>> m_decided;
    bool m_busy = false, m_pending = false;
};
}   // namespace

void watchDirection(const Reference<uno::XComponentContext> &ctx, const Reference<frame::XModel> &model)
{
    Reference<lang::XServiceInfo> info(model, UNO_QUERY);
    Reference<util::XModifyBroadcaster> changes(model, UNO_QUERY);
    if (!info.is() || !changes.is() || !info->supportsService(S("com.sun.star.text.TextDocument"))) return;
    if (watched().count(model.get())) return;
    watched().insert(model.get());
    changes->addModifyListener(new Watch(ctx, model));
}
}   // namespace zirahai
