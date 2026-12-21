// Zirah AI's sidebar panels: the factory LibreOffice's sidebar asks for each
// panel (Sidebar.xcu, Factories.xcu) and the panel, a window of LibreOffice's
// own controls (ui.hxx) inside the sidebar's frame. What a panel does is its
// Section: Write, Rewrite and Ask about this document in Writer; Formula from
// words and Explain this formula in Calc; Slides from an outline in Impress.
#pragma once

#include "common.hxx"
#include "link.hxx"
#include "ui.hxx"

#include <com/sun/star/awt/XActionListener.hpp>
#include <com/sun/star/awt/XToolkit.hpp>
#include <com/sun/star/awt/XWindow.hpp>
#include <com/sun/star/awt/XWindowListener.hpp>
#include <com/sun/star/awt/XWindowPeer.hpp>
#include <com/sun/star/frame/XController.hpp>
#include <com/sun/star/frame/XFrame.hpp>
#include <com/sun/star/frame/XModel.hpp>
#include <com/sun/star/lang/XComponent.hpp>
#include <com/sun/star/lang/XServiceInfo.hpp>
#include <com/sun/star/ui/LayoutSize.hpp>
#include <com/sun/star/ui/XSidebar.hpp>
#include <com/sun/star/ui/XSidebarPanel.hpp>
#include <com/sun/star/ui/XToolPanel.hpp>
#include <com/sun/star/ui/XUIElement.hpp>
#include <com/sun/star/ui/XUIElementFactory.hpp>
#include <com/sun/star/view/XSelectionChangeListener.hpp>
#include <com/sun/star/view/XSelectionSupplier.hpp>
#include <cppuhelper/implbase2.hxx>
#include <cppuhelper/implbase7.hxx>

#include <memory>

namespace zirahai
{
Reference<css::uno::XInterface> SAL_CALL PanelFactory_create(const Reference<css::uno::XComponentContext> &ctx);
OUString SAL_CALL PanelFactory_name();
Sequence<OUString> SAL_CALL PanelFactory_services();

class PanelFactory : public cppu::WeakImplHelper2<css::ui::XUIElementFactory, css::lang::XServiceInfo>
{
public:
    explicit PanelFactory(const Reference<css::uno::XComponentContext> &ctx) : m_ctx(ctx) {}
    Reference<css::ui::XUIElement> SAL_CALL createUIElement(const OUString &url, const Sequence<css::beans::PropertyValue> &args) override;
    OUString SAL_CALL getImplementationName() override { return PanelFactory_name(); }
    sal_Bool SAL_CALL supportsService(const OUString &name) override;
    Sequence<OUString> SAL_CALL getSupportedServiceNames() override { return PanelFactory_services(); }

private:
    Reference<css::uno::XComponentContext> m_ctx;
};

class Panel;

// What one panel does
class Section : public AnswerListener
{
public:
    explicit Section(Panel &panel) : P(panel) {}
    ~Section() override = default;
    virtual void build() = 0;
    virtual void command(const OUString &cmd) = 0;
    virtual void selectionChanged() {}
    virtual void shown() {}
    // An action from the toolbar or the right-click menu (dispatch.cxx)
    virtual bool run(const OUString &) { return false; }
    virtual void closing() {}
    void answerTokens(const OUString &) override {}
    void answerDone(const Json &) override {}
    void answerFailed(const OUString &) override {}

protected:
    Panel &P;
};

class Panel : public cppu::WeakImplHelper7<css::ui::XUIElement, css::ui::XToolPanel, css::ui::XSidebarPanel, css::lang::XComponent,
                                           css::awt::XWindowListener, css::awt::XActionListener, css::view::XSelectionChangeListener>
{
public:
    Panel(const Reference<css::uno::XComponentContext> &ctx, const OUString &url, const Reference<css::frame::XFrame> &frame,
          const Reference<css::awt::XWindow> &parent, const Reference<css::ui::XSidebar> &sidebar);
    ~Panel() override;

    // XUIElement
    Reference<css::frame::XFrame> SAL_CALL getFrame() override { return m_frame; }
    OUString SAL_CALL getResourceURL() override { return m_url; }
    sal_Int16 SAL_CALL getType() override;
    Reference<css::uno::XInterface> SAL_CALL getRealInterface() override;
    // XToolPanel
    Reference<css::awt::XWindow> SAL_CALL getWindow() override { return m_window; }
    Reference<css::accessibility::XAccessible> SAL_CALL createAccessible(const Reference<css::accessibility::XAccessible> &) override;
    // XSidebarPanel
    css::ui::LayoutSize SAL_CALL getHeightForWidth(sal_Int32 width) override;
    sal_Int32 SAL_CALL getMinimalWidth() override { return 200; }
    // XComponent
    void SAL_CALL dispose() override;
    void SAL_CALL addEventListener(const Reference<css::lang::XEventListener> &) override {}
    void SAL_CALL removeEventListener(const Reference<css::lang::XEventListener> &) override {}
    // XWindowListener
    void SAL_CALL windowResized(const css::awt::WindowEvent &e) override;
    void SAL_CALL windowMoved(const css::awt::WindowEvent &) override {}
    void SAL_CALL windowShown(const css::lang::EventObject &) override;
    void SAL_CALL windowHidden(const css::lang::EventObject &) override {}
    // XActionListener
    void SAL_CALL actionPerformed(const css::awt::ActionEvent &e) override;
    // XSelectionChangeListener
    void SAL_CALL selectionChanged(const css::lang::EventObject &) override;
    void SAL_CALL disposing(const css::lang::EventObject &) override {}

    // For the sections
    Ui &ui() { return *m_ui; }
    const Reference<css::uno::XComponentContext> &ctx() const { return m_ctx; }
    Reference<css::frame::XController> controller() const;
    Reference<css::frame::XModel> model() const;
    const Reference<css::frame::XFrame> &frame() const { return m_frame; }
    void relayout();               // after a section shows or hides controls
    const Json &status(bool fresh = false);
    void openSettings();
    // Runs a .uno: command on this window (accept and reject tracked changes,
    // open the deck)
    void dispatch(const char *command, const Sequence<css::beans::PropertyValue> &args = Sequence<css::beans::PropertyValue>());
    // An action asked of this window's Zirah AI deck (the toolbar, the
    // right-click menu); a panel made later picks it up
    static bool runOn(const Reference<css::frame::XFrame> &frame, const OUString &action);

private:
    Reference<css::uno::XComponentContext> m_ctx;
    OUString m_url;
    Reference<css::frame::XFrame> m_frame;
    Reference<css::ui::XSidebar> m_sidebar;
    Reference<css::awt::XToolkit> m_toolkit;
    Reference<css::awt::XWindow> m_window;
    Reference<css::awt::XWindowPeer> m_peer;
    Reference<css::view::XSelectionSupplier> m_selection;
    std::unique_ptr<Ui> m_ui;
    std::unique_ptr<Section> m_section;
    Json m_status;
    bool m_haveStatus = false;
    bool m_disposed = false;
    int m_width = 260;
    int m_height = 120;
};

// The sections (writer.cxx, calc.cxx, impress.cxx)
std::unique_ptr<Section> makeWriteSection(Panel &p);
std::unique_ptr<Section> makeRewriteSection(Panel &p);
std::unique_ptr<Section> makeDocumentSection(Panel &p);
std::unique_ptr<Section> makeFormulaSection(Panel &p);
std::unique_ptr<Section> makeExplainSection(Panel &p);
std::unique_ptr<Section> makeSlidesSection(Panel &p);
std::unique_ptr<Section> makeSheetSection(Panel &p);
std::unique_ptr<Section> makeBoxSection(Panel &p);
std::unique_ptr<Section> makePresentationSection(Panel &p);

// The assistant's state as the panels show it (states.cxx): "" when it may
// work, else a short code: unreachable, off, admin, officeoff, nomodel, paused
OUString blocked(const Json &status);
// A card with the state, its words and a button (Open AI Assistant settings…);
// returns the card's first and last control numbers
struct StateCard
{
    int card = -1, title = -1, body = -1, button = -1, end = -1;
    void build(Ui &ui);
    bool show(Ui &ui, const Json &status, const char *what);   // false: nothing in the way
};
OUString modelName(const Json &status);
// "about 25 s" from words still to come and this computer's own speed
OUString timeLeft(const Json &status, int words);
}
