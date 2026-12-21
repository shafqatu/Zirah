// Zirah AI's ways in besides the sidebar: its button on the Tabbed
// toolbar's Extension tab and its right-click submenu. Both are
// "vnd.zirah.ai:" commands (ProtocolHandler.xcu), handled here: the deck
// opens and the panel for the command takes it. The right-click items come
// from a context-menu interceptor each document window gets when its view is
// made (a job on OnViewCreated, Jobs.xcu). Nothing here is a macro.
#include "dispatch.hxx"
#include "direction.hxx"
#include "panel.hxx"

#include <com/sun/star/awt/MessageBoxButtons.hpp>
#include <com/sun/star/awt/Toolkit.hpp>
#include <com/sun/star/awt/XMessageBoxFactory.hpp>
#include <com/sun/star/beans/NamedValue.hpp>
#include <com/sun/star/container/XIndexAccess.hpp>
#include <com/sun/star/container/XIndexContainer.hpp>
#include <com/sun/star/frame/DispatchHelper.hpp>
#include <com/sun/star/frame/FeatureStateEvent.hpp>
#include <com/sun/star/frame/XController.hpp>
#include <com/sun/star/frame/XDispatch.hpp>
#include <com/sun/star/frame/XDispatchHelper.hpp>
#include <com/sun/star/frame/XDispatchProvider.hpp>
#include <com/sun/star/frame/XFrame.hpp>
#include <com/sun/star/frame/XModel.hpp>
#include <com/sun/star/frame/XStatusListener.hpp>
#include <com/sun/star/lang/XInitialization.hpp>
#include <com/sun/star/lang/XMultiServiceFactory.hpp>
#include <com/sun/star/lang/XServiceInfo.hpp>
#include <com/sun/star/task/XJob.hpp>
#include <com/sun/star/text/XTextRange.hpp>
#include <com/sun/star/ui/ActionTriggerSeparatorType.hpp>
#include <com/sun/star/ui/ContextMenuExecuteEvent.hpp>
#include <com/sun/star/ui/ContextMenuInterceptorAction.hpp>
#include <com/sun/star/ui/XContextMenuInterception.hpp>
#include <com/sun/star/ui/XContextMenuInterceptor.hpp>
#include <com/sun/star/util/URL.hpp>
#include <com/sun/star/view/XSelectionSupplier.hpp>
#include <cppuhelper/implbase1.hxx>
#include <cppuhelper/implbase3.hxx>
#include <cppuhelper/implbase4.hxx>
#include <cppuhelper/supportsservice.hxx>
#include <osl/file.hxx>
#include <osl/process.h>

#include <set>

using namespace ::com::sun::star;

namespace zirahai
{
namespace
{
const char *const kProtocol = "vnd.zirah.ai:";

void openDeck(const Reference<uno::XComponentContext> &ctx, const Reference<frame::XFrame> &frame)
{
    try {
        Reference<frame::XDispatchHelper> h = frame::DispatchHelper::create(ctx);
        Reference<frame::XDispatchProvider> p(frame, UNO_QUERY);
        if (p.is()) h->executeDispatch(p, S(".uno:SidebarDeck.ZirahAIDeck"), S(""), 0, Sequence<beans::PropertyValue>());
    } catch (...) {
    }
}

// "Older versions": Files shows this document's (src/versions). The editor can't
// start it from behind its walls: zirah-office-link asks zirah-open.
void showVersions(const Reference<uno::XComponentContext> &ctx, const Reference<frame::XFrame> &frame)
{
    try {
        Reference<frame::XController> c(frame.is() ? frame->getController() : nullptr);
        Reference<frame::XModel> doc(c.is() ? c->getModel() : nullptr);
        OUString path;
        if (doc.is() && doc->getURL().startsWith("file:") && osl::FileBase::getSystemPathFromFileURL(doc->getURL(), path) == osl::FileBase::E_None) {
            OUString program = S("file:///usr/libexec/zirah-office-link"), verb = S("--versions");
            rtl_uString *args[] = {verb.pData, path.pData};
            oslProcess process = nullptr;
            if (osl_executeProcess(program.pData, args, 2, osl_Process_DETACHED, nullptr, nullptr, nullptr, 0, &process) == osl_Process_E_None)
                osl_freeProcessHandle(process);
            return;
        }
        Reference<awt::XWindowPeer> parent(frame.is() ? frame->getContainerWindow() : nullptr, UNO_QUERY);
        Reference<awt::XMessageBoxFactory> boxes(awt::Toolkit::create(ctx), UNO_QUERY_THROW);
        Reference<awt::XMessageBox> box(boxes->createMessageBox(parent, awt::MessageBoxType_INFOBOX, awt::MessageBoxButtons::BUTTONS_OK, S("Older versions"),
                                                                S("This document hasn’t been saved yet. Once it has, each save keeps the one before it.")));
        box->execute();
    } catch (...) {
    }
}

// ---- The commands ---------------------------------------------------------------------

class Dispatch : public cppu::WeakImplHelper4<frame::XDispatchProvider, frame::XDispatch, lang::XInitialization, lang::XServiceInfo>
{
public:
    explicit Dispatch(const Reference<uno::XComponentContext> &ctx) : m_ctx(ctx) {}

    void SAL_CALL initialize(const Sequence<Any> &args) override
    {
        if (args.getLength() > 0) args[0] >>= m_frame;
    }

    Reference<frame::XDispatch> SAL_CALL queryDispatch(const util::URL &url, const OUString &, sal_Int32) override
    {
        return url.Complete.startsWith(S(kProtocol)) ? this : nullptr;
    }

    Sequence<Reference<frame::XDispatch>> SAL_CALL queryDispatches(const Sequence<frame::DispatchDescriptor> &d) override
    {
        Sequence<Reference<frame::XDispatch>> out(d.getLength());
        for (sal_Int32 i = 0; i < d.getLength(); ++i) out.getArray()[i] = queryDispatch(d[i].FeatureURL, d[i].FrameName, d[i].SearchFlags);
        return out;
    }

    void SAL_CALL dispatch(const util::URL &url, const Sequence<beans::PropertyValue> &) override
    {
        const OUString action = url.Complete.copy(rtl_str_getLength(kProtocol));
        if (action == "versions") return showVersions(m_ctx, m_frame);
        openDeck(m_ctx, m_frame);
        if (action != "open") Panel::runOn(m_frame, action);
    }

    void SAL_CALL addStatusListener(const Reference<frame::XStatusListener> &l, const util::URL &url) override
    {
        if (!l.is()) return;
        frame::FeatureStateEvent e;
        e.FeatureURL = url;
        e.IsEnabled = true;
        e.Requery = false;
        e.Source = static_cast<cppu::OWeakObject *>(this);
        l->statusChanged(e);
    }

    void SAL_CALL removeStatusListener(const Reference<frame::XStatusListener> &, const util::URL &) override {}

    OUString SAL_CALL getImplementationName() override { return Dispatch_name(); }
    sal_Bool SAL_CALL supportsService(const OUString &name) override { return cppu::supportsService(this, name); }
    Sequence<OUString> SAL_CALL getSupportedServiceNames() override { return Dispatch_services(); }

private:
    Reference<uno::XComponentContext> m_ctx;
    Reference<frame::XFrame> m_frame;
};

// ---- The right-click submenu ------------------------------------------------------------

class Menu : public cppu::WeakImplHelper1<ui::XContextMenuInterceptor>
{
public:
    explicit Menu(const Reference<frame::XController> &c) : m_controller(c) {}

    ui::ContextMenuInterceptorAction SAL_CALL notifyContextMenuExecute(const ui::ContextMenuExecuteEvent &ev) override
    {
        try {
            Reference<lang::XMultiServiceFactory> f(ev.ActionTriggerContainer, UNO_QUERY);
            Reference<container::XIndexContainer> menu(ev.ActionTriggerContainer, UNO_QUERY);
            if (!f.is() || !menu.is()) return ui::ContextMenuInterceptorAction_IGNORED;
            Reference<lang::XServiceInfo> doc(m_controller.is() ? m_controller->getModel() : nullptr, UNO_QUERY);
            if (!doc.is()) return ui::ContextMenuInterceptorAction_IGNORED;
            Reference<container::XIndexContainer> sub(f->createInstance(S("com.sun.star.ui.ActionTriggerContainer")), UNO_QUERY_THROW);
            auto item = [&](const Reference<container::XIndexContainer> &into, const char *text, const OUString &command) {
                Reference<beans::XPropertySet> t(f->createInstance(S("com.sun.star.ui.ActionTrigger")), UNO_QUERY_THROW);
                t->setPropertyValue(S("Text"), Any(S(text)));
                t->setPropertyValue(S("CommandURL"), Any(S(kProtocol) + command));
                into->insertByIndex(into->getCount(), Any(t));
                return t;
            };
            auto submenu = [&](const char *text) {
                Reference<container::XIndexContainer> s(f->createInstance(S("com.sun.star.ui.ActionTriggerContainer")), UNO_QUERY_THROW);
                Reference<beans::XPropertySet> t(f->createInstance(S("com.sun.star.ui.ActionTrigger")), UNO_QUERY_THROW);
                t->setPropertyValue(S("Text"), Any(S(text)));
                t->setPropertyValue(S("SubContainer"), Any(s));
                sub->insertByIndex(sub->getCount(), Any(t));
                return s;
            };
            if (doc->supportsService(S("com.sun.star.text.TextDocument"))) {
                OUString selected;
                Reference<container::XIndexAccess> ranges(ev.Selection.is() ? ev.Selection->getSelection() : Any(), UNO_QUERY);
                if (ranges.is() && ranges->getCount() > 0) {
                    Reference<text::XTextRange> r(ranges->getByIndex(0), UNO_QUERY);
                    if (r.is()) selected = r->getString();
                }
                if (!selected.isEmpty()) {
                    item(sub, "Rewrite…", S("rewrite"));
                    item(sub, "Shorten", S("rewrite:shorten"));
                    item(sub, "Fix spelling and grammar", S("rewrite:spelling"));
                    Reference<container::XIndexContainer> tone = submenu("Change the tone");
                    item(tone, "Plainer", S("rewrite:plainer"));
                    item(tone, "Friendlier", S("rewrite:friendlier"));
                    item(tone, "More formal", S("rewrite:formal"));
                    Reference<container::XIndexContainer> tr = submenu("Translate");
                    for (const char *l : {"Spanish", "French", "German", "Italian", "Portuguese", "Arabic", "Urdu", "Chinese", "Japanese", "English"})
                        item(tr, l, S("rewrite:translate:") + S(l));
                    item(sub, "Ask about it…", S("ask:") + selected.copy(0, std::min<sal_Int32>(selected.getLength(), 200)).replace('\n', ' '));
                } else {
                    item(sub, "Write here…", S("write"));
                    item(sub, "Ask about this document…", S("document"));
                }
            } else if (doc->supportsService(S("com.sun.star.sheet.SpreadsheetDocument"))) {
                item(sub, "Formula from words…", S("formula"));
                item(sub, "Explain this formula", S("explain"));
                item(sub, "Ask about this sheet…", S("sheet"));
            } else if (doc->supportsService(S("com.sun.star.presentation.PresentationDocument"))) {
                item(sub, "Slides from an outline…", S("slides"));
                item(sub, "Rewrite this box…", S("box"));
                item(sub, "Ask about this presentation…", S("presentation"));
            } else {
                return ui::ContextMenuInterceptorAction_IGNORED;
            }
            Reference<beans::XPropertySet> sep(f->createInstance(S("com.sun.star.ui.ActionTriggerSeparator")), UNO_QUERY_THROW);
            sep->setPropertyValue(S("SeparatorType"), Any(ui::ActionTriggerSeparatorType::LINE));
            menu->insertByIndex(menu->getCount(), Any(sep));
            Reference<beans::XPropertySet> top(f->createInstance(S("com.sun.star.ui.ActionTrigger")), UNO_QUERY_THROW);
            top->setPropertyValue(S("Text"), Any(S("Professor")));
            top->setPropertyValue(S("SubContainer"), Any(sub));
            menu->insertByIndex(menu->getCount(), Any(top));
            return ui::ContextMenuInterceptorAction_EXECUTE_MODIFIED;
        } catch (...) {
            return ui::ContextMenuInterceptorAction_IGNORED;
        }
    }

private:
    Reference<frame::XController> m_controller;
};

// Each document window's view, when it's made: its right-click menu gets Zirah AI's submenu
class Job : public cppu::WeakImplHelper3<task::XJob, lang::XServiceInfo, lang::XInitialization>
{
public:
    explicit Job(const Reference<uno::XComponentContext> &ctx) : m_ctx(ctx) {}

    void SAL_CALL initialize(const Sequence<Any> &) override {}

    Any SAL_CALL execute(const Sequence<beans::NamedValue> &args) override
    {
        Reference<frame::XModel> model;
        Reference<frame::XFrame> frame;
        for (sal_Int32 i = 0; i < args.getLength(); ++i) {
            if (args[i].Name != "Environment") continue;
            Sequence<beans::NamedValue> env;
            args[i].Value >>= env;
            for (sal_Int32 k = 0; k < env.getLength(); ++k) {
                if (env[k].Name == "Model") env[k].Value >>= model;
                else if (env[k].Name == "Frame") env[k].Value >>= frame;
            }
        }
        Reference<frame::XController> c = frame.is() ? frame->getController() : model.is() ? model->getCurrentController() : nullptr;
        Reference<ui::XContextMenuInterception> mi(c, UNO_QUERY);
        static std::set<frame::XController *> done;
        if (mi.is() && !done.count(c.get())) {
            done.insert(c.get());
            mi->registerContextMenuInterceptor(new Menu(c));
        }
        // Urdu and Pashto: a paragraph turns to the direction of its first letter (direction.cxx)
        if (model.is() || c.is()) watchDirection(m_ctx, model.is() ? model : c->getModel());
        return Any();
    }

    OUString SAL_CALL getImplementationName() override { return Job_name(); }
    sal_Bool SAL_CALL supportsService(const OUString &name) override { return cppu::supportsService(this, name); }
    Sequence<OUString> SAL_CALL getSupportedServiceNames() override { return Job_services(); }

private:
    Reference<uno::XComponentContext> m_ctx;
};
}

Reference<uno::XInterface> SAL_CALL Dispatch_create(const Reference<uno::XComponentContext> &ctx)
{
    return static_cast<cppu::OWeakObject *>(new Dispatch(ctx));
}
OUString SAL_CALL Dispatch_name() { return S("org.zirah.ai.Dispatch"); }
Sequence<OUString> SAL_CALL Dispatch_services()
{
    Sequence<OUString> s(1);
    s.getArray()[0] = S("com.sun.star.frame.ProtocolHandler");
    return s;
}

Reference<uno::XInterface> SAL_CALL Job_create(const Reference<uno::XComponentContext> &ctx)
{
    return static_cast<cppu::OWeakObject *>(new Job(ctx));
}
OUString SAL_CALL Job_name() { return S("org.zirah.ai.Job"); }
Sequence<OUString> SAL_CALL Job_services()
{
    Sequence<OUString> s(1);
    s.getArray()[0] = S("com.sun.star.task.Job");
    return s;
}
}
