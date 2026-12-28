#pragma once
// Printer makers, as people know them, and where each keeps its drivers for
// Linux: for "Use Canon’s driver…" (Control Panel) and the Installer's card.
// Only the makers' own support sites, never a third party's copy. Header only.
#include <QString>

namespace printbox
{
struct Maker
{
    const char *name;    // as shown ("Canon")
    const char *words;   // what it's called in device IDs, package names and maintainers, | between
    const char *page;    // its support site (drivers for Linux are found there)
};
inline const Maker kMakers[] = {
    {"Canon", "canon|cnijfilter|cndrvcups|cnrdrvcups|cque", "https://global.canon/en/support/"},
    {"Brother", "brother|brscan|brlaser", "https://support.brother.com/"},
    {"Epson", "epson|seiko epson|escpr|epsonscan", "https://support.epson.net/"},
    {"HP", "hp|hewlett-packard|hewlett packard|hplip", "https://support.hp.com/"},
    {"Samsung", "samsung|uld", "https://support.hp.com/"},
    {"Kyocera", "kyocera", "https://www.kyoceradocumentsolutions.com/"},
    {"Ricoh", "ricoh", "https://www.ricoh.com/support/"},
    {"Xerox", "xerox|fuji xerox|fujifilm", "https://www.support.xerox.com/"},
    {"Lexmark", "lexmark", "https://support.lexmark.com/"},
    {"OKI", "oki|okidata", "https://www.oki.com/"},
    {"Konica Minolta", "konica|minolta", "https://www.konicaminolta.com/"},
    {"Sharp", "sharp", "https://global.sharp/"},
    {"Pantum", "pantum", "https://global.pantum.com/"},
    {"Dell", "dell", "https://www.dell.com/support/"},
    {"Toshiba", "toshiba", "https://www.toshibatec.com/"},
    {"Panasonic", "panasonic", "https://panasonic.net/"},
    {"Zebra", "zebra", "https://www.zebra.com/support/"},
};

/** The maker named in some words (a device ID's MFG, a package's name or
 *  maintainer); nullptr when none is */
inline const Maker *makerIn(const QString &text)
{
    const QString t = text.toLower();
    for (const Maker &m : kMakers) {
        for (const QString &w : QString::fromLatin1(m.words).split(u'|')) {
            const qsizetype at = t.indexOf(w);
            if (at < 0) continue;
            // a whole word ("hp", not "php"; "oki", not "cookie")
            const bool startOk = at == 0 || !t.at(at - 1).isLetterOrNumber();
            const bool endOk = at + w.size() >= t.size() || !t.at(at + w.size()).isLetter();
            if (startOk && endOk) return &m;
        }
    }
    return nullptr;
}
}
