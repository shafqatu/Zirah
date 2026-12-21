#include "panel.hxx"

#include <com/sun/star/accessibility/XAccessible.hpp>
#include <com/sun/star/awt/Rectangle.hpp>
#include <com/sun/star/awt/Toolkit.hpp>
#include <com/sun/star/awt/VclWindowPeerAttribute.hpp>
#include <com/sun/star/awt/WindowAttribute.hpp>
#include <com/sun/star/awt/WindowDescriptor.hpp>
#include <com/sun/star/frame/DispatchHelper.hpp>
#include <com/sun/star/frame/XDispatchHelper.hpp>
#include <com/sun/star/frame/XDispatchProvider.hpp>
#include <com/sun/star/lang/IllegalArgumentException.hpp>
#include <com/sun/star/ui/UIElementType.hpp>
#include <cppuhelper/supportsservice.hxx>
#include <osl/interlck.h>

#include <algorithm>
#include <cmath>
#include <map>

using namespace ::com::sun::star;

namespace zirahai
{
namespace
{
// The panels of each window, and actions asked before its deck was open
std::map<frame::XFrame *, std::vector<Panel *>> &panels()
{
    static std::map<frame::XFrame *, std::vector<Panel *>> all;
    return all;
}
std::map<frame::XFrame *, OUString> &pending()
{
    static std::map<frame::XFrame *, OUString> all;
    return all;
}
}

// ---- The factory ------------------------------------------------------------------

Reference<uno::XInterface> SAL_CALL PanelFactory_create(const Reference<uno::XComponentContext> &ctx)
{
    return static_cast<cppu::OWeakObject *>(new PanelFactory(ctx));
}

OUString SAL_CALL PanelFactory_name() { return S("org.zirah.ai.PanelFactory"); }

Sequence<OUString> SAL_CALL PanelFactory_services()
{
    Sequence<OUString> s(1);
    s.getArray()[0] = S("org.zirah.ai.PanelFactory");
    return s;
}

sal_Bool SAL_CALL PanelFactory::supportsService(const OUString &name) { return cppu::supportsService(this, name); }

Reference<ui::XUIElement> SAL_CALL PanelFactory::createUIElement(const OUString &url, const Sequence<beans::PropertyValue> &args)
{
    Reference<frame::XFrame> frame;
    Reference<awt::XWindow> parent;
    Reference<ui::XSidebar> sidebar;
    for (sal_Int32 i = 0; i < args.getLength(); ++i) {
        const beans::PropertyValue &a = args[i];
        if (a.Name == "Frame") a.Value >>= frame;
        else if (a.Name == "ParentWindow") a.Value >>= parent;
        else if (a.Name == "Sidebar") a.Value >>= sidebar;
    }
    if (!parent.is()) throw lang::IllegalArgumentException(S("Professor: no parent window"), nullptr, 1);
    return new Panel(m_ctx, url, frame, parent, sidebar);
}

// ---- The panel --------------------------------------------------------------------

Panel::Panel(const Reference<uno::XComponentContext> &ctx, const OUString &url, const Reference<frame::XFrame> &frame,
             const Reference<awt::XWindow> &parent, const Reference<ui::XSidebar> &sidebar)
    : m_ctx(ctx), m_url(url), m_frame(frame), m_sidebar(sidebar)
{
    // (listeners hold this panel while it's being made)
    osl_atomic_increment(&m_refCount);
    m_toolkit.set(awt::Toolkit::create(ctx), UNO_QUERY_THROW);
    awt::WindowDescriptor d;
    d.Type = awt::WindowClass_CONTAINER;
    d.WindowServiceName = OUString();
    d.Parent.set(parent, UNO_QUERY_THROW);
    d.ParentIndex = -1;
    d.Bounds = awt::Rectangle(0, 0, 300, 200);
    d.WindowAttributes = awt::WindowAttribute::SHOW | awt::VclWindowPeerAttribute::CLIPCHILDREN;
    m_peer = m_toolkit->createWindow(d);
    m_window.set(m_peer, UNO_QUERY_THROW);
    m_ui.reset(new Ui(ctx, m_toolkit, m_peer, this));

    const OUString kind = url.copy(url.lastIndexOf('/') + 1);
    if (kind == "Write") m_section = makeWriteSection(*this);
    else if (kind == "Rewrite") m_section = makeRewriteSection(*this);
    else if (kind == "Document") m_section = makeDocumentSection(*this);
    else if (kind == "Formula") m_section = makeFormulaSection(*this);
    else if (kind == "Explain") m_section = makeExplainSection(*this);
    else if (kind == "Slides") m_section = makeSlidesSection(*this);
    else if (kind == "Sheet") m_section = makeSheetSection(*this);
    else if (kind == "Box") m_section = makeBoxSection(*this);
    else if (kind == "Presentation") m_section = makePresentationSection(*this);
    if (m_section) m_section->build();

    m_window->addWindowListener(this);
    Reference<frame::XController> c = controller();
    m_selection.set(c, UNO_QUERY);
    if (m_selection.is()) m_selection->addSelectionChangeListener(this);
    const awt::Rectangle r = m_window->getPosSize();
    m_width = r.Width > 40 ? r.Width : 260;
    m_height = m_ui->layout(m_width);
    if (m_frame.is()) {
        panels()[m_frame.get()].push_back(this);
        auto it = pending().find(m_frame.get());
        if (it != pending().end() && m_section && m_section->run(it->second)) pending().erase(it);
    }
    osl_atomic_decrement(&m_refCount);
}

Panel::~Panel() = default;

Reference<frame::XController> Panel::controller() const { return m_frame.is() ? m_frame->getController() : nullptr; }

Reference<frame::XModel> Panel::model() const
{
    Reference<frame::XController> c = controller();
    return c.is() ? c->getModel() : nullptr;
}

void Panel::relayout()
{
    if (m_disposed) return;
    m_height = m_ui->layout(m_width);
    if (m_sidebar.is()) {
        try {
            m_sidebar->requestLayout();
        } catch (...) {
        }
    }
}

const Json &Panel::status(bool fresh)
{
    if (fresh || !m_haveStatus) {
        m_status = zirahai::status();
        m_haveStatus = true;
    }
    return m_status;
}

void Panel::openSettings() { request("{\"op\":\"settings\"}\n", 8000); }

void Panel::dispatch(const char *command, const Sequence<beans::PropertyValue> &args)
{
    try {
        Reference<frame::XDispatchHelper> h = frame::DispatchHelper::create(m_ctx);
        Reference<frame::XDispatchProvider> p(m_frame, UNO_QUERY);
        if (p.is()) h->executeDispatch(p, S(command), S(""), 0, args);
    } catch (...) {
    }
}

bool Panel::runOn(const Reference<frame::XFrame> &frame, const OUString &action)
{
    auto it = panels().find(frame.get());
    if (it != panels().end())
        for (Panel *p : it->second)
            if (p->m_section && p->m_section->run(action)) return true;
    // The deck isn't open yet: the panel that's made for it takes the action
    pending()[frame.get()] = action;
    return false;
}

sal_Int16 SAL_CALL Panel::getType() { return ui::UIElementType::TOOLPANEL; }

Reference<uno::XInterface> SAL_CALL Panel::getRealInterface() { return static_cast<ui::XToolPanel *>(this); }

Reference<accessibility::XAccessible> SAL_CALL Panel::createAccessible(const Reference<accessibility::XAccessible> &)
{
    return Reference<accessibility::XAccessible>(m_window, UNO_QUERY);
}

ui::LayoutSize SAL_CALL Panel::getHeightForWidth(sal_Int32 width)
{
    if (width > 40 && width != m_width) {
        m_width = width;
        m_height = m_ui->layout(m_width);
    }
    return ui::LayoutSize(m_height, m_height, m_height);
}

void SAL_CALL Panel::windowResized(const awt::WindowEvent &e)
{
    if (e.Width > 40 && e.Width != m_width) {
        m_width = e.Width;
        const int h = m_ui->layout(m_width);
        if (h != m_height) {
            m_height = h;
            if (m_sidebar.is()) m_sidebar->requestLayout();
        }
    }
}

void SAL_CALL Panel::windowShown(const lang::EventObject &)
{
    if (m_section) m_section->shown();
}

void SAL_CALL Panel::actionPerformed(const awt::ActionEvent &e)
{
    // "Try again" when the door couldn't be reached: every panel of this window looks again
    if (e.ActionCommand == "fx:settings" && blocked(status()) == "unreachable" && m_frame.is()) {
        auto it = panels().find(m_frame.get());
        const std::vector<Panel *> all = it != panels().end() ? it->second : std::vector<Panel *>{this};
        for (Panel *p : all)
            if (p->m_section) p->m_section->shown();
        return;
    }
    if (m_section) m_section->command(e.ActionCommand);
}

void SAL_CALL Panel::selectionChanged(const lang::EventObject &)
{
    if (m_section) m_section->selectionChanged();
}

void SAL_CALL Panel::dispose()
{
    if (m_disposed) return;
    m_disposed = true;
    Reference<uno::XInterface> keep(static_cast<cppu::OWeakObject *>(this));
    if (m_section) m_section->closing();
    if (m_frame.is()) {
        auto it = panels().find(m_frame.get());
        if (it != panels().end()) {
            it->second.erase(std::remove(it->second.begin(), it->second.end(), this), it->second.end());
            if (it->second.empty()) panels().erase(it);
        }
    }
    if (m_selection.is()) {
        try {
            m_selection->removeSelectionChangeListener(this);
        } catch (...) {
        }
    }
    m_section.reset();
    if (m_ui) m_ui->dispose();
    if (m_window.is()) {
        m_window->removeWindowListener(this);
        Reference<lang::XComponent>(m_window, UNO_QUERY_THROW)->dispose();
    }
    m_window.clear();
    m_peer.clear();
    m_selection.clear();
}

// ---- The assistant's state ----------------------------------------------------------

OUString blocked(const Json &s)
{
    if (s["ev"].s == "failed" || !s["present"].truthy()) return S("unreachable");
    if (!s["on"].truthy()) return S("off");
    if (s["office"]["needsAdmin"].truthy()) return S("admin");
    if (s.has("office") && !s["office"]["on"].truthy()) return S("officeoff");
    if (s["state"].s == "nomodel" || s["model"]["id"].s.empty()) return S("nomodel");
    if (s["state"].s == "paused") return S("paused");
    return OUString();
}

OUString modelName(const Json &s)
{
    const OUString n = s["model"]["name"].str();
    return n.isEmpty() ? S("the assistant") : n;
}

OUString timeLeft(const Json &s, int words)
{
    const double wps = s["speed"]["wps"].num();
    if (wps <= 0.05 || words <= 0) return OUString();
    const int secs = int(std::lround(words / wps));
    if (secs < 60) return S("about ") + N(std::max(1, secs)) + S(" s");
    return S("about ") + N(secs / 60) + S(" min ") + N(secs % 60) + S(" s");
}

void StateCard::build(Ui &ui)
{
    card = ui.cardBegin(Ui::Warn);
    title = ui.label(OUString(), Ui::CardTitle);
    body = ui.label(OUString(), Ui::CardBody);
    ui.cardEnd();
    button = ui.button(S("Open the professor’s settings"), S("fx:settings"), true);
    end = button;
    ui.setVisible(card, end, false);
}

bool StateCard::show(Ui &ui, const Json &s, const char *what)
{
    const OUString b = blocked(s);
    ui.setVisible(card, end, !b.isEmpty());
    if (b.isEmpty()) return false;
    OUString t, w;
    OUString btn = S("Open the professor’s settings");
    if (b == "unreachable") {
        t = S("The professor can't be reached");
        w = s["why"].str().isEmpty() ? S("The AI service didn't answer from Zirah Office.") : s["why"].str();
        btn = S("Try again");
    } else if (b == "off") {
        t = S("The professor is off");
        w = S("It stays off until someone at this computer turns it on in Control Panel › Professor. It can also be turned off "
              "for Zirah Office alone.");
    } else if (b == "admin") {
        t = S("Waiting for an administrator");
        w = S("At the Strict level, the professor works in Zirah Office only after an administrator turns it on in Control Panel › "
              "Professor (In Zirah Office).");
    } else if (b == "officeoff") {
        t = S("Off for Zirah Office");
        w = S("The professor is on, but switched off for Zirah Office in Control Panel › Professor.");
    } else if (b == "nomodel") {
        t = S("No model yet");
        const Json &rec = s["recommended"];
        w = S("The assistant is on, but no model is downloaded.");
        if (!rec["name"].s.empty())
            w += S(" For this computer Control Panel suggests ") + rec["name"].str() + S(" (") + kb(sal_Int64(rec["bytes"].num())) + S(").");
        btn = S("Choose a model");
    } else {
        t = S("The assistant is paused");
        w = S("It answers again when it's resumed in Control Panel › Professor or the top bar.");
    }
    // The deck's first panel says it all; the panels below it say it in a line
    const bool first = what && (std::string(what) == "write" || std::string(what) == "formula" || std::string(what) == "slides");
    if (!first) {
        w = OUString();
        t += S(" (see above)");
    }
    ui.setVisible(body, first);
    ui.setVisible(button, first || b == "unreachable");
    ui.setText(title, t);
    ui.setText(body, w);
    ui.setText(button, btn);
    ui.setTone(card, b == "unreachable" ? Ui::Bad : Ui::Warn);
    return true;
}
}
