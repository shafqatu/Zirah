// Zirah AI inside Zirah Office: a panel's controls. They're LibreOffice's
// own (AWT: labels, buttons, fields, list boxes, check boxes), drawn by its Qt
// window plugin in Zirah's style; only the answer card's tint is the
// extension's (a flat box behind its lines). Laid out top to bottom, a few to
// a row, again whenever the sidebar changes the width.
#pragma once

#include "common.hxx"

#include <com/sun/star/awt/XActionListener.hpp>
#include <com/sun/star/awt/XControl.hpp>
#include <com/sun/star/awt/XToolkit.hpp>
#include <com/sun/star/awt/XWindow.hpp>
#include <com/sun/star/awt/XWindowPeer.hpp>

#include <vector>

namespace zirahai
{
// The colours of the answer card and its words for the desktop's look
// (~/.config/zirah/shell.json: the theme, dark or not), as the AI boards
// draw them (src/shell/AiLook.qml)
struct Palette
{
    sal_Int32 panel = 0xF4F5F7;   // the sidebar's own background
    sal_Int32 card = 0xF6EEFD;    // the assistant's soft wash on it
    sal_Int32 line = 0xD9BFF4;    // the card's edge
    sal_Int32 ink = 0x7E22CE;     // its titles
    sal_Int32 text = 0x1F2328;
    sal_Int32 muted = 0x667085;
    sal_Int32 warnCard = 0xFFF4E0, warnLine = 0xF5C26B, warnInk = 0xB45309;
    sal_Int32 badCard = 0xFDECEC, badLine = 0xF2A7A7, badInk = 0xB42318;
    bool dark = false;
    OUString theme;
    static Palette forDesktop(const Reference<css::awt::XWindowPeer> &panelPeer);
};

class Ui
{
public:
    enum Style { Body, Muted, Small, Heading, CardTitle, CardBody, CardSmall };
    enum Tone { Ai, Warn, Bad };

    Ui(const Reference<css::uno::XComponentContext> &ctx, const Reference<css::awt::XToolkit> &toolkit,
       const Reference<css::awt::XWindowPeer> &peer, const Reference<css::awt::XActionListener> &listener);

    // Each returns the control's number; sameRow() puts the next one beside the last
    int label(const OUString &text, Style style = Body);
    int button(const OUString &text, const OUString &command, bool primary = false);
    int edit(int lines, const OUString &text = OUString());
    int list(const std::vector<OUString> &items, int selected = 0);
    int check(const OUString &text, bool checked);
    int bar(double fraction);   // a thin progress bar (in a card)
    int cardBegin(Tone tone = Ai);
    void cardEnd();
    void sameRow(int width = -1);   // -1: share the rest of the row; 0: as wide as it wants; >0 pixels
    void gap(int px);               // space above the next control

    void setText(int id, const OUString &text);
    OUString text(int id) const;
    void setVisible(int id, bool on);
    void setVisible(int from, int to, bool on);   // a range of numbers, both included
    void setEnabled(int id, bool on);
    void setTone(int card, Tone tone);
    void setFraction(int bar, double fraction);
    int selected(int id) const;
    void select(int id, int pos);
    bool checked(int id) const;
    void setChecked(int id, bool on);
    void focus(int id);
    int count() const { return int(m_items.size()); }

    int layout(int width);   // returns the height it needs
    const Palette &palette() const { return m_pal; }
    void dispose();

private:
    enum Kind { KLabel, KButton, KEdit, KList, KCheck, KCard, KCardEnd, KBar, KBarFill };
    struct Item
    {
        Kind kind;
        Reference<css::awt::XWindow> win;
        Reference<css::awt::XControl> ctl;
        bool visible = true;
        bool newRow = true;
        int width = -1;
        int height = 0;      // fixed height (0: measured)
        int gapAbove = 0;
        int card = -1;       // the card it's in
        Style style = Body;
        Tone tone = Ai;
        double fraction = 0;
        int x = 0, y = 0, w = 0, h = 0;
    };
    int add(Kind kind, const char *service, const std::vector<std::pair<const char *, Any>> &props, int height);
    void applyTone(int card);
    int measure(const Item &it, int width) const;

    Reference<css::uno::XComponentContext> m_ctx;
    Reference<css::awt::XToolkit> m_toolkit;
    Reference<css::awt::XWindowPeer> m_peer;
    Reference<css::awt::XActionListener> m_listener;
    Palette m_pal;
    std::vector<Item> m_items;
    std::vector<int> m_cardStack;
    bool m_nextSameRow = false;
    int m_nextWidth = -1;
    int m_nextGap = 0;
};
}
