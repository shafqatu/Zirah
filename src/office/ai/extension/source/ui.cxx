#include "ui.hxx"

#include <com/sun/star/awt/FontWeight.hpp>
#include <com/sun/star/awt/PosSize.hpp>
#include <com/sun/star/awt/Size.hpp>
#include <com/sun/star/awt/XButton.hpp>
#include <com/sun/star/awt/XCheckBox.hpp>
#include <com/sun/star/awt/XControlModel.hpp>
#include <com/sun/star/awt/XLayoutConstrains.hpp>
#include <com/sun/star/awt/XListBox.hpp>
#include <com/sun/star/awt/XTextComponent.hpp>
#include <com/sun/star/awt/XVclWindowPeer.hpp>
#include <com/sun/star/lang/XComponent.hpp>
#include <com/sun/star/lang/XMultiComponentFactory.hpp>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>

using namespace ::com::sun::star;

namespace zirahai
{
namespace
{
sal_Int32 blend(sal_Int32 a, sal_Int32 b, double t)
{
    auto ch = [&](int shift) {
        const int x = (a >> shift) & 0xFF, y = (b >> shift) & 0xFF;
        return int(x + (y - x) * t + 0.5) << shift;
    };
    return ch(16) | ch(8) | ch(0);
}
bool isDark(sal_Int32 c) { return ((c >> 16 & 0xFF) * 299 + (c >> 8 & 0xFF) * 587 + (c & 0xFF) * 114) / 1000 < 128; }
}

Palette Palette::forDesktop(const Reference<awt::XWindowPeer> &panelPeer)
{
    Palette p;
    // The look Zirah's shell keeps (zirah-office-edit reads it too)
    const char *home = std::getenv("HOME");
    std::string shell;
    if (home && *home == '/') {
        std::ifstream f(std::string(home) + "/.config/zirah/shell.json", std::ios::binary);
        shell.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        if (shell.size() > 256 * 1024) shell.clear();
    }
    const Json j = Json::parse(shell);
    p.theme = j["theme"].str();
    const std::string theme = j["theme"].s;
    // The sidebar's own background: what LibreOffice paints it with
    Reference<awt::XVclWindowPeer> vp(panelPeer, UNO_QUERY);
    sal_Int32 bg = -1;
    if (vp.is()) {
        try {
            vp->getProperty(S("BackgroundColor")) >>= bg;
        } catch (...) {
        }
    }
    p.dark = j["dark"].truthy() || theme == "Glass";
    if (bg >= 0) p.dark = isDark(bg);
    p.panel = bg >= 0 ? bg : p.dark ? 0x26272B : 0xF4F5F7;
    const sal_Int32 hue = 0x9333EA;
    if (theme == "Mono") {
        p.text = p.dark ? 0xFFFFFF : 0x000000;
        p.card = p.dark ? 0x000000 : 0xFFFFFF;
        p.line = p.ink = p.muted = p.text;
        p.warnCard = p.badCard = p.card;
        p.warnLine = p.badLine = p.warnInk = p.badInk = p.text;
        return p;
    }
    if (p.dark) {
        p.text = 0xECEDEF;
        p.muted = 0xA6A9B2;
        p.ink = 0xD8B4FE;
        p.card = blend(p.panel, 0xC084FC, 0.16);
        p.line = blend(p.panel, 0xC084FC, 0.45);
        p.warnCard = blend(p.panel, 0xF59E0B, 0.16);
        p.warnLine = blend(p.panel, 0xF59E0B, 0.45);
        p.warnInk = 0xFCD34D;
        p.badCard = blend(p.panel, 0xEF4444, 0.16);
        p.badLine = blend(p.panel, 0xEF4444, 0.45);
        p.badInk = 0xFCA5A5;
        return p;
    }
    if (theme == "Unix Classic" || theme == "UnixClassic") {
        p.ink = 0x5B21B6;
        p.card = blend(0xD3D6DE, hue, 0.2);
        p.line = 0x5E6373;
    } else if (theme == "Gray Classic" || theme == "GrayClassic") {
        p.ink = 0x5B1FA0;
        p.card = blend(p.panel, hue, 0.09);
        p.line = 0x888888;
    } else {
        p.ink = 0x7E22CE;
        p.card = blend(p.panel, hue, 0.09);
        p.line = blend(p.panel, hue, 0.35);
    }
    p.warnCard = blend(p.panel, 0xF59E0B, 0.12);
    p.warnLine = blend(p.panel, 0xF59E0B, 0.5);
    p.badCard = blend(p.panel, 0xEF4444, 0.10);
    p.badLine = blend(p.panel, 0xEF4444, 0.45);
    return p;
}

Ui::Ui(const Reference<uno::XComponentContext> &ctx, const Reference<awt::XToolkit> &toolkit, const Reference<awt::XWindowPeer> &peer,
       const Reference<awt::XActionListener> &listener)
    : m_ctx(ctx), m_toolkit(toolkit), m_peer(peer), m_listener(listener), m_pal(Palette::forDesktop(peer))
{
}

int Ui::add(Kind kind, const char *service, const std::vector<std::pair<const char *, Any>> &props, int height)
{
    Item it;
    it.kind = kind;
    it.newRow = !m_nextSameRow;
    it.width = m_nextSameRow ? m_nextWidth : -1;
    it.gapAbove = m_nextGap;
    it.height = height;
    it.card = m_cardStack.empty() ? -1 : m_cardStack.back();
    m_nextSameRow = false;
    m_nextWidth = -1;
    m_nextGap = 0;
    if (service) {
        Reference<lang::XMultiComponentFactory> smgr = m_ctx->getServiceManager();
        Reference<awt::XControlModel> model(smgr->createInstanceWithContext(S("com.sun.star.awt.UnoControl") + S(service) + S("Model"), m_ctx),
                                            UNO_QUERY_THROW);
        Reference<beans::XPropertySet> ps(model, UNO_QUERY_THROW);
        for (const auto &p : props) {
            try {
                ps->setPropertyValue(S(p.first), p.second);
            } catch (...) {
            }
        }
        it.ctl.set(smgr->createInstanceWithContext(S("com.sun.star.awt.UnoControl") + S(service), m_ctx), UNO_QUERY_THROW);
        it.ctl->setModel(model);
        it.ctl->createPeer(m_toolkit, m_peer);
        it.win.set(it.ctl, UNO_QUERY_THROW);
    }
    m_items.push_back(it);
    return int(m_items.size()) - 1;
}

int Ui::label(const OUString &text, Style style)
{
    std::vector<std::pair<const char *, Any>> props{{"Label", Any(text)}, {"MultiLine", Any(true)}, {"NoLabel", Any(true)}};
    const bool inCard = !m_cardStack.empty();
    if (inCard) props.push_back({"BackgroundColor", Any(m_pal.card)});
    if (style == Heading || style == CardTitle) props.push_back({"FontWeight", Any(float(awt::FontWeight::BOLD))});
    if (style == CardTitle) props.push_back({"TextColor", Any(m_pal.ink)});
    if (style == Muted || style == Small || style == CardSmall) props.push_back({"TextColor", Any(m_pal.muted)});
    if (style == Small || style == CardSmall) props.push_back({"FontHeight", Any(float(8))});
    const int id = add(KLabel, "FixedText", props, 0);
    m_items[id].style = style;
    return id;
}

int Ui::button(const OUString &text, const OUString &command, bool primary)
{
    std::vector<std::pair<const char *, Any>> props{{"Label", Any(text)}};
    if (primary) props.push_back({"DefaultButton", Any(true)});
    const int id = add(KButton, "Button", props, 28);
    Reference<awt::XButton> b(m_items[id].ctl, UNO_QUERY);
    if (b.is()) {
        b->setActionCommand(command);
        b->addActionListener(m_listener);
    }
    return id;
}

int Ui::edit(int lines, const OUString &text)
{
    std::vector<std::pair<const char *, Any>> props{{"MultiLine", Any(lines > 1)}, {"Text", Any(text)}};
    if (lines > 1) props.push_back({"VScroll", Any(true)});
    return add(KEdit, "Edit", props, lines > 1 ? 10 + 17 * lines : 26);
}

int Ui::list(const std::vector<OUString> &items, int selected)
{
    Sequence<OUString> seq(sal_Int32(items.size()));
    for (size_t i = 0; i < items.size(); ++i) seq.getArray()[i] = items[i];
    Sequence<sal_Int16> sel(1);
    sel.getArray()[0] = sal_Int16(selected);
    return add(KList, "ListBox", {{"Dropdown", Any(true)}, {"StringItemList", Any(seq)}, {"SelectedItems", Any(sel)}, {"LineCount", Any(sal_Int16(10))}}, 26);
}

int Ui::check(const OUString &text, bool on)
{
    std::vector<std::pair<const char *, Any>> props{{"Label", Any(text)}, {"State", Any(sal_Int16(on ? 1 : 0))}, {"MultiLine", Any(true)}};
    if (!m_cardStack.empty()) props.push_back({"BackgroundColor", Any(m_pal.card)});
    return add(KCheck, "CheckBox", props, 0);
}

int Ui::bar(double fraction)
{
    const int track = add(KBar, "FixedText", {{"Label", Any(OUString())}, {"BackgroundColor", Any(blend(m_pal.card, m_pal.dark ? 0xFFFFFF : 0x0F172A, 0.10))}}, 6);
    const int fill = add(KBarFill, "FixedText", {{"Label", Any(OUString())}, {"BackgroundColor", Any(m_pal.ink)}}, 6);
    m_items[fill].newRow = false;
    m_items[track].fraction = fraction;
    m_items[fill].fraction = fraction;
    return track;
}

int Ui::cardBegin(Tone tone)
{
    // The card's own box is made at cardEnd(), after what's in it: a window
    // made later lies under the ones made before it
    const int id = add(KCard, nullptr, {}, 0);
    m_items[id].tone = tone;
    m_items[id].card = id;
    m_cardStack.push_back(id);
    return id;
}

void Ui::cardEnd()
{
    const int card = m_cardStack.empty() ? -1 : m_cardStack.back();
    add(KCardEnd, nullptr, {}, 0);
    m_items.back().card = card;
    if (!m_cardStack.empty()) m_cardStack.pop_back();
    if (card < 0) return;
    Reference<lang::XMultiComponentFactory> smgr = m_ctx->getServiceManager();
    Reference<awt::XControlModel> model(smgr->createInstanceWithContext(S("com.sun.star.awt.UnoControlFixedTextModel"), m_ctx), UNO_QUERY_THROW);
    setProp(model, "Label", Any(OUString()));
    setProp(model, "Border", Any(sal_Int16(2)));
    Item &c = m_items[size_t(card)];
    c.ctl.set(smgr->createInstanceWithContext(S("com.sun.star.awt.UnoControlFixedText"), m_ctx), UNO_QUERY_THROW);
    c.ctl->setModel(model);
    c.ctl->createPeer(m_toolkit, m_peer);
    c.win.set(c.ctl, UNO_QUERY_THROW);
    c.win->setVisible(c.visible);
    applyTone(card);
}

void Ui::sameRow(int width)
{
    m_nextSameRow = true;
    m_nextWidth = width;
}

void Ui::gap(int px) { m_nextGap = px; }

void Ui::applyTone(int card)
{
    Item &c = m_items[size_t(card)];
    const sal_Int32 bg = c.tone == Warn ? m_pal.warnCard : c.tone == Bad ? m_pal.badCard : m_pal.card;
    const sal_Int32 line = c.tone == Warn ? m_pal.warnLine : c.tone == Bad ? m_pal.badLine : m_pal.line;
    const sal_Int32 ink = c.tone == Warn ? m_pal.warnInk : c.tone == Bad ? m_pal.badInk : m_pal.ink;
    auto set = [](const Item &it, const char *name, const Any &v) {
        if (it.ctl.is()) setProp(it.ctl->getModel(), name, v);
    };
    set(c, "BackgroundColor", Any(bg));
    set(c, "BorderColor", Any(line));
    for (const Item &it : m_items) {
        if (it.card != card || it.kind == KCard || it.kind == KCardEnd || it.kind == KBarFill) continue;
        if (it.kind == KLabel || it.kind == KCheck) set(it, "BackgroundColor", Any(bg));
        if (it.kind == KLabel && it.style == CardTitle) set(it, "TextColor", Any(ink));
    }
}

void Ui::setTone(int card, Tone tone)
{
    if (card < 0 || card >= count() || m_items[size_t(card)].kind != KCard) return;
    m_items[size_t(card)].tone = tone;
    applyTone(card);
}

void Ui::setText(int id, const OUString &text)
{
    if (id < 0 || id >= count() || !m_items[size_t(id)].ctl.is()) return;
    const Item &it = m_items[size_t(id)];
    if (it.kind == KEdit) {
        Reference<awt::XTextComponent> t(it.ctl, UNO_QUERY);
        if (t.is()) t->setText(text);
    } else {
        setProp(it.ctl->getModel(), "Label", Any(text));
    }
}

OUString Ui::text(int id) const
{
    if (id < 0 || id >= count()) return OUString();
    Reference<awt::XTextComponent> t(m_items[size_t(id)].ctl, UNO_QUERY);
    if (t.is()) return t->getText();
    OUString s;
    if (m_items[size_t(id)].ctl.is()) prop(m_items[size_t(id)].ctl->getModel(), "Label") >>= s;
    return s;
}

void Ui::setVisible(int id, bool on)
{
    if (id < 0 || id >= count()) return;
    Item &it = m_items[size_t(id)];
    it.visible = on;
    if (it.win.is()) it.win->setVisible(on);
    // A bar's fill goes with it
    if (it.kind == KBar && id + 1 < count()) {
        Item &fill = m_items[size_t(id) + 1];
        fill.visible = on;
        if (fill.win.is()) fill.win->setVisible(on);
    }
}

void Ui::setVisible(int from, int to, bool on)
{
    for (int i = from; i <= to && i < count(); ++i) setVisible(i, on);
}

void Ui::setEnabled(int id, bool on)
{
    if (id >= 0 && id < count() && m_items[size_t(id)].win.is()) m_items[size_t(id)].win->setEnable(on);
}

void Ui::setFraction(int barId, double fraction)
{
    if (barId < 0 || barId + 1 >= count()) return;
    m_items[size_t(barId)].fraction = m_items[size_t(barId) + 1].fraction = std::clamp(fraction, 0.0, 1.0);
}

int Ui::selected(int id) const
{
    Reference<awt::XListBox> l(id >= 0 && id < count() ? m_items[size_t(id)].ctl : Reference<awt::XControl>(), UNO_QUERY);
    return l.is() ? l->getSelectedItemPos() : -1;
}

void Ui::select(int id, int pos)
{
    Reference<awt::XListBox> l(id >= 0 && id < count() ? m_items[size_t(id)].ctl : Reference<awt::XControl>(), UNO_QUERY);
    if (l.is()) l->selectItemPos(sal_Int16(pos), true);
}

bool Ui::checked(int id) const
{
    Reference<awt::XCheckBox> c(id >= 0 && id < count() ? m_items[size_t(id)].ctl : Reference<awt::XControl>(), UNO_QUERY);
    return c.is() && c->getState() == 1;
}

void Ui::setChecked(int id, bool on)
{
    Reference<awt::XCheckBox> c(id >= 0 && id < count() ? m_items[size_t(id)].ctl : Reference<awt::XControl>(), UNO_QUERY);
    if (c.is()) c->setState(on ? 1 : 0);
}

void Ui::focus(int id)
{
    if (id >= 0 && id < count() && m_items[size_t(id)].win.is()) m_items[size_t(id)].win->setFocus();
}

int Ui::measure(const Item &it, int width) const
{
    if (it.height > 0) return it.height;
    Reference<awt::XLayoutConstrains> lc(it.ctl, UNO_QUERY);
    // LibreOffice measures a label's text as if its line breaks were spaces
    // (it draws them as breaks): each line between breaks is measured on its
    // own, an empty one as one line, and the heights added up (the label is
    // put back before anything is drawn)
    OUString text;
    if (it.kind == KLabel && it.ctl.is()) prop(it.ctl->getModel(), "Label") >>= text;
    if (lc.is() && text.indexOf('\n') >= 0) {
        try {
            Reference<beans::XPropertySet> m(it.ctl->getModel(), UNO_QUERY_THROW);
            const int w = std::max(20, width - 8);
            m->setPropertyValue(S("Label"), Any(S("Ag")));
            const int line = lc->calcAdjustedSize(awt::Size(w, 0)).Height;
            int total = 0;
            sal_Int32 i = 0;
            while (i <= text.getLength() && line > 0) {
                sal_Int32 nl = text.indexOf('\n', i);
                if (nl < 0) nl = text.getLength();
                const OUString piece = text.copy(i, nl - i);
                if (piece.trim().isEmpty()) {
                    total += line;
                } else {
                    m->setPropertyValue(S("Label"), Any(piece));
                    total += std::max(line, int(lc->calcAdjustedSize(awt::Size(w, 0)).Height));
                }
                i = nl + 1;
            }
            m->setPropertyValue(S("Label"), Any(text));
            if (total > 0) return total + 3;
        } catch (...) {
        }
    }
    if (lc.is()) {
        try {
            // (a little narrower than the box, so a font that wraps a word
            // differently never loses its last line)
            const awt::Size s = lc->calcAdjustedSize(awt::Size(std::max(20, width - 8), 0));
            if (s.Height > 0 && s.Height < 4000) return s.Height + (it.kind == KCheck ? 4 : 3);
        } catch (...) {
        }
    }
    return 18;
}

int Ui::layout(int width)
{
    const int margin = 10, pad = 9, rowGap = 6;
    int y = 8;
    int left = margin, right = std::max(width - margin, margin + 60);
    struct Open
    {
        int card, top;
    };
    std::vector<Open> open;
    size_t i = 0;
    while (i < m_items.size()) {
        Item &it = m_items[i];
        if (!it.visible && it.kind != KCardEnd) {
            ++i;
            continue;
        }
        if (it.kind == KCard) {
            y += it.gapAbove;
            open.push_back({int(i), y});
            y += pad;
            left += pad + 2;
            right -= pad + 2;
            ++i;
            continue;
        }
        if (it.kind == KCardEnd) {
            if (!open.empty() && open.back().card == it.card) {
                Item &c = m_items[size_t(it.card)];
                if (c.visible) {
                    y += pad - rowGap;
                    c.x = left - pad - 2;
                    c.y = open.back().top;
                    c.w = right - left + 2 * (pad + 2);
                    c.h = y - c.y;
                    if (c.win.is()) c.win->setPosSize(c.x, c.y, c.w, c.h, awt::PosSize::POSSIZE);
                    y += rowGap + 2;
                }
                left -= pad + 2;
                right += pad + 2;
                open.pop_back();
            }
            ++i;
            continue;
        }
        // One row: this control and the visible ones put beside it
        std::vector<size_t> row{i};
        size_t j = i + 1;
        while (j < m_items.size() && !m_items[j].newRow && m_items[j].kind != KCard && m_items[j].kind != KCardEnd) {
            if (m_items[j].visible) row.push_back(j);
            ++j;
        }
        y += it.gapAbove;
        const int avail = right - left;
        if (it.kind == KBar) {
            Item &fill = m_items[i + 1];
            it.x = left; it.y = y; it.w = avail; it.h = it.height;
            fill.x = left; fill.y = y; fill.w = std::max(2, int(avail * it.fraction)); fill.h = it.height;
            if (it.win.is()) it.win->setPosSize(it.x, it.y, it.w, it.h, awt::PosSize::POSSIZE);
            if (fill.win.is()) fill.win->setPosSize(fill.x, fill.y, fill.w, fill.h, awt::PosSize::POSSIZE);
            y += it.height + rowGap;
            i = j;
            continue;
        }
        // Widths: fixed, natural (buttons as wide as their words), then the rest shared
        const int spacing = 6;
        int fixed = spacing * int(row.size() - 1), flex = 0;
        std::vector<int> widths(row.size(), 0);
        for (size_t k = 0; k < row.size(); ++k) {
            const Item &r = m_items[row[k]];
            int w = r.width;
            if (k == 0 && row.size() > 1 && r.width < 0 && r.kind == KButton) w = 0;
            if (w == 0 || (r.kind == KButton && row.size() > 1 && r.width < 0)) {
                Reference<awt::XLayoutConstrains> lc(r.ctl, UNO_QUERY);
                w = lc.is() ? lc->getPreferredSize().Width + 8 : 80;
                w = std::max(w, 64);
            }
            if (w > 0) {
                widths[k] = w;
                fixed += w;
            } else {
                ++flex;
            }
        }
        const int share = flex ? std::max(40, (avail - fixed) / flex) : 0;
        int h = 0;
        for (size_t k = 0; k < row.size(); ++k) {
            if (widths[k] == 0) widths[k] = share;
            if (row.size() == 1 && m_items[row[k]].kind == KButton && m_items[row[k]].width < 0) {
                Reference<awt::XLayoutConstrains> lc(m_items[row[k]].ctl, UNO_QUERY);
                widths[k] = std::min(avail, std::max(80, (lc.is() ? lc->getPreferredSize().Width : 80) + 16));
            }
            widths[k] = std::min(widths[k], avail);
            h = std::max(h, measure(m_items[row[k]], widths[k]));
        }
        // Too wide together: the rest goes on the next line
        int x = left, lineH = 0;
        for (size_t k = 0; k < row.size(); ++k) {
            Item &r = m_items[row[k]];
            if (k > 0 && x + widths[k] > right + 1) {
                y += lineH + rowGap;
                x = left;
                lineH = 0;
            }
            r.x = x;
            r.y = y;
            r.w = widths[k];
            r.h = r.kind == KLabel ? measure(r, widths[k]) : std::max(h, measure(r, widths[k]));
            if (r.kind != KLabel) r.h = r.height > 0 ? r.height : measure(r, widths[k]);
            lineH = std::max(lineH, r.h);
            if (r.win.is()) r.win->setPosSize(r.x, r.y, r.w, r.h, awt::PosSize::POSSIZE);
            x += widths[k] + spacing;
        }
        (void)h;
        y += lineH + rowGap;
        i = j;
    }
    return y + 4;
}

void Ui::dispose()
{
    for (Item &it : m_items) {
        Reference<awt::XButton> b(it.ctl, UNO_QUERY);
        if (b.is() && m_listener.is()) b->removeActionListener(m_listener);
        Reference<lang::XComponent> c(it.ctl, UNO_QUERY);
        if (c.is()) {
            try {
                c->dispose();
            } catch (...) {
            }
        }
    }
    m_items.clear();
}
}
