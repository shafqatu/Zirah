import QtQuick

// The next events of the person's calendar, from the host (needs reads:
// ["calendar"]): list ([{ title, when ("Tomorrow, 10:30"), color }], the
// next five).
QtObject {
    readonly property var list: {
        const out = []
        const c = WidgetFeed.calendar
        if (c) for (let i = 0; i < c.length && out.length < 5; ++i) {
            const e = c[i] || {}
            out.push({ title: String(e.title || ""), when: String(e.when || ""), color: String(e.color || "") })
        }
        return out
    }
}
