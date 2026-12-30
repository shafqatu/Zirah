// zirah-office-edit: starts the editor behind Zirah Office, Debian's
// LibreOffice (the "office" add-on), behind zirah-seal's walls (spec
// "office": no network, no session bus, its own /tmp) and AppArmor's
// zirah.office (only the person's visible folders, its own settings
// folder). Zirah Office, Files and Open with start documents through here;
// LibreOffice is never started any other way.
//
//   zirah-office-edit FILE…                    open these documents
//   zirah-office-edit --new writer|calc|impress|draw
//   zirah-office-edit --template FILE          a new document from a template
//
// What it sets: the Qt 6 window plugin (SAL_USE_VCLPLUGIN=qt6) drawn in
// Zirah's style (QT_STYLE_OVERRIDE=zirah, src/office/style), the title bar
// left to Zirah (server-side decorations), the settings folder
// ~/.local/share/zirah/office/profile, LibreOffice's icons for the theme,
// "xdg-open" on its PATH meaning Zirah's link question, and for those who
// read Urdu or Pashto, LibreOffice's right-to-left tools and documents. Its copies share one
// /tmp (zirah-seal's spec "office"), where LibreOffice keeps the pipe a second
// start hands its documents to the first through. The settings Zirah locks
// (macros never run, nothing fetched) come with the add-on
// (share/registry/zirah.xcd). Exit 3: no editor yet.
#include "nvidiaout.h"
#include "seal.h"

#include <cerrno>
#include <dirent.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace
{
const char *kSoffice = "/usr/lib/libreoffice/program/soffice";

std::string home()
{
    const char *h = std::getenv("HOME");
    return h && *h == '/' ? h : "";
}

bool exists(const std::string &p)
{
    struct stat st{};
    return ::stat(p.c_str(), &st) == 0;
}

void mkdirs(const std::string &path)
{
    std::string at;
    std::stringstream ss(path);
    std::string part;
    while (std::getline(ss, part, '/')) {
        if (part.empty()) continue;
        at += '/' + part;
        ::mkdir(at.c_str(), 0700);
    }
}

std::string readFile(const std::string &p, size_t cap = 256 * 1024)
{
    std::ifstream f(p, std::ios::binary);
    std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return s.size() > cap ? s.substr(0, cap) : s;
}

// The theme in the shell's settings ("theme":"Glass", "dark":true)
std::string jsonString(const std::string &json, const std::string &key)
{
    const size_t k = json.find("\"" + key + "\"");
    if (k == std::string::npos) return "";
    size_t q = json.find('"', json.find(':', k) + 1);
    if (q == std::string::npos) return "";
    const size_t e = json.find('"', q + 1);
    return e == std::string::npos ? "" : json.substr(q + 1, e - q - 1);
}
bool jsonTrue(const std::string &json, const std::string &key)
{
    const size_t k = json.find("\"" + key + "\"");
    if (k == std::string::npos) return false;
    const size_t c = json.find(':', k);
    const size_t v = c == std::string::npos ? c : json.find_first_not_of(" \t", c + 1);
    return v != std::string::npos && json.compare(v, 4, "true") == 0;
}

const char *const kApps[] = {"Writer", "Calc", "Impress", "Draw"};
// In the profile once setCompactOnce has looked at it
const char *const kCompactMark = "zirah-tabbed-compact";

// One app's toolbar mode in the person's settings: Tabbed Compact, the mode's
// command and the layout it opens (zirah.xcd's ToolbarMode)
std::string modeItem(const std::string &app, const std::string &mode)
{
    return "<item oor:path=\"/org.openoffice.Office.UI.ToolbarMode/Applications/org.openoffice.Office.UI.ToolbarMode:Application['"
           + app + "']\"><prop oor:name=\"Active\" oor:op=\"fuse\"><value>" + mode + "</value></prop></item>";
}
std::string compactItems(const std::string &app)
{
    return modeItem(app, "notebookbar_compact.ui") + "\n<item oor:path=\"/org.openoffice.Office.UI.ToolbarMode\"><prop oor:name=\"Active"
           + app + "\" oor:op=\"fuse\"><value>notebookbar_compact.ui</value></prop></item>\n";
}

// LibreOffice's icons for the theme: Colibre (light), Colibre Dark (Glass and
// the dark versions), Sifr (Mono, one bit), written into the person's own
// settings before LibreOffice starts (Tools › Options can still change them).
// Their drawn (SVG) sets: LibreOffice enlarges the pictures of the others
// pixel by pixel on a screen at more than 100 %, so at 150 % or 200 % every
// icon came out blocky. The very first start also picks the Tabbed Compact
// toolbar for Writer, Calc, Impress and Draw (compactItems), as if the person
// had (View › User Interface switches)
void setIcons(const std::string &profile)
{
    const std::string shell = readFile(home() + "/.config/zirah/shell.json");
    const std::string theme = jsonString(shell, "theme");
    const bool dark = jsonTrue(shell, "dark") || theme == "Glass";
    const std::string style = theme == "Mono" ? (dark ? "sifr_dark_svg" : "sifr_svg") : (dark ? "colibre_dark_svg" : "colibre_svg");
    const std::string path = profile + "/user/registrymodifications.xcu";
    struct stat st{};
    if (::stat(path.c_str(), &st) == 0 && st.st_size > 8 * 1024 * 1024) return;   // (never write back a part of it)
    std::string xcu = readFile(path, 8 * 1024 * 1024);
    const std::string item = "<item oor:path=\"/org.openoffice.Office.Common/Misc\"><prop oor:name=\"SymbolStyle\" oor:op=\"fuse\"><value>" + style
                             + "</value></prop></item>";
    if (xcu.empty()) {
        mkdirs(profile + "/user");
        std::string compact;
        for (const char *app : kApps) compact += compactItems(app);
        xcu = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<oor:items xmlns:oor=\"http://openoffice.org/2001/registry\" "
              "xmlns:xs=\"http://www.w3.org/2001/XMLSchema\" xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\">\n"
            + item + "\n" + compact + "</oor:items>\n";
        // (a new profile has nothing to move: setCompactOnce)
        std::ofstream(profile + "/user/" + kCompactMark);
    } else {
        const std::string marker = "<item oor:path=\"/org.openoffice.Office.Common/Misc\"><prop oor:name=\"SymbolStyle\"";
        const size_t at = xcu.find(marker);
        if (at != std::string::npos) {
            const size_t end = xcu.find("</item>", at);
            if (end == std::string::npos) return;
            xcu.replace(at, end + 7 - at, item);
        } else {
            const size_t close = xcu.rfind("</oor:items>");
            if (close == std::string::npos) return;
            xcu.insert(close, item + "\n");
        }
    }
    const std::string tmp = path + ".zirah";
    {
        std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
        if (!o) return;
        o << xcu;
    }
    ::rename(tmp.c_str(), path.c_str());
}

// From Tabbed to Tabbed Compact (the user's pick, 31 Dec 2026), once: a
// profile made before then got the Tabbed toolbar at its first start
// (setIcons wrote notebookbar.ui for each app), which outranks zirah.xcd's new
// choice. An app still at that moves to Tabbed Compact; one the person set to
// something else stays, and so does whatever they pick in View › User
// Interface after this (the mark: it's done only once).
void setCompactOnce(const std::string &profile)
{
    const std::string mark = profile + "/user/" + kCompactMark;
    const std::string path = profile + "/user/registrymodifications.xcu";
    struct stat st{};
    if (::stat(mark.c_str(), &st) == 0) return;
    if (::stat(path.c_str(), &st) != 0 || st.st_size > 8 * 1024 * 1024) return;   // (setIcons made it)
    std::string xcu = readFile(path, 8 * 1024 * 1024);
    for (const char *app : kApps) {
        const std::string tabbed = modeItem(app, "notebookbar.ui");
        if (xcu.find(tabbed) == std::string::npos) continue;
        // (the layout it opens too, should LibreOffice have written one:
        // compactItems has its own)
        const std::string layout = std::string("<item oor:path=\"/org.openoffice.Office.UI.ToolbarMode\"><prop oor:name=\"Active") + app + "\"";
        for (size_t l; (l = xcu.find(layout)) != std::string::npos;) {
            const size_t end = xcu.find("</item>", l);
            if (end == std::string::npos) return;   // (not one to write back)
            xcu.erase(l, end + 7 - l + (end + 7 < xcu.size() && xcu[end + 7] == '\n'));
        }
        std::string compact = compactItems(app);
        compact.pop_back();   // (the line's end is there already)
        xcu.replace(xcu.find(tabbed), tabbed.size(), compact);
    }
    const std::string tmp = path + ".zirah";
    {
        std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
        if (!o) return;
        o << xcu;
    }
    if (::rename(tmp.c_str(), path.c_str()) == 0) std::ofstream{mark};
}

// Urdu and Pashto (docs/design.md, "Urdu and Pashto"): for someone who reads
// either (LANGUAGE, as the shell sets it), LibreOffice shows its right-to-left
// tools (Format › Right-to-Left, the toolbar's direction buttons, the fonts'
// "Complex" tab) and a new document's right-to-left text is Urdu or Pashto, in
// Nastaliq or Naskh (zirah.xcd). Written once: what the person changes in
// Tools › Options stays.
void setLanguages(const std::string &profile)
{
    std::string ctl;
    std::string langs = std::getenv("LANGUAGE") ? std::getenv("LANGUAGE") : "";
    if (const char *lang = std::getenv("LANG")) langs += std::string(":") + lang;
    std::stringstream list(langs);
    for (std::string l; ctl.empty() && std::getline(list, l, ':');) {
        // Arabic and Hindi too (14 Dec 2026): LibreOffice lays both out as
        // "complex" text
        for (const auto &[code, locale] : {std::pair{"ur", "ur-PK"}, {"ps", "ps-AF"}, {"ar", "ar-EG"}, {"hi", "hi-IN"}})
            if (ctl.empty() && l.rfind(code, 0) == 0 && (l.size() == 2 || l[2] == '_' || l[2] == '.')) ctl = locale;
    }
    if (ctl.empty()) return;
    const std::string path = profile + "/user/registrymodifications.xcu";
    struct stat st{};
    if (::stat(path.c_str(), &st) != 0 || st.st_size > 8 * 1024 * 1024) return;   // (setIcons made it)
    std::string xcu = readFile(path, 8 * 1024 * 1024);
    const std::pair<std::string, std::string> items[] = {
        {"<item oor:path=\"/org.openoffice.Office.Common/I18N/CTL\"><prop oor:name=\"CTLFont\"", "<value>true</value>"},
        {"<item oor:path=\"/org.openoffice.Office.Linguistic/General\"><prop oor:name=\"DefaultLocale_CTL\"", "<value>" + ctl + "</value>"},
    };
    bool changed = false;
    for (const auto &[head, value] : items) {
        if (xcu.find(head) != std::string::npos) continue;   // there already, maybe the person's own
        const size_t close = xcu.rfind("</oor:items>");
        if (close == std::string::npos) return;
        xcu.insert(close, head + " oor:op=\"fuse\">" + value + "</prop></item>\n");
        changed = true;
    }
    if (!changed) return;
    const std::string tmp = path + ".zirah";
    {
        std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
        if (!o) return;
        o << xcu;
    }
    ::rename(tmp.c_str(), path.c_str());
}

int usage()
{
    std::fprintf(stderr, "usage: zirah-office-edit FILE… | --new writer|calc|impress|draw | --template FILE\n");
    return 2;
}
}

int main(int argc, char **argv)
{
    zirah::seal("office", argc, argv);
    if (!exists(kSoffice)) {
        std::fprintf(stderr, "zirah-office-edit: the editor (LibreOffice) isn't here yet: Zirah Office gets it the first time someone edits\n");
        return 3;
    }
    const std::string h = home();
    if (h.empty()) return 1;

    std::vector<std::string> args{kSoffice, "--nologo", "--nofirststartwizard"};
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--new" && i + 1 < argc) {
            const std::string k = argv[++i];
            if (k != "writer" && k != "calc" && k != "impress" && k != "draw") return usage();
            args.push_back("--" + k);
        } else if (a == "--template" && i + 1 < argc) {
            args.push_back("-n");
            args.push_back(argv[++i]);
        } else if (!a.empty() && a[0] == '-') {
            return usage();   // no other LibreOffice switches from outside (no -env:, no macros on the command line)
        } else {
            args.push_back(a.rfind("file:", 0) == 0 || a[0] == '/' ? a : std::string(argv[i]));
        }
    }

    const std::string profile = h + "/.local/share/zirah/office/profile";
    mkdirs(profile);
    // Its settings and icons; only when it isn't running (a second start
    // hands the documents to the first and ends)
    // (LibreOffice's pipe between its copies is in /tmp, which they share)
    bool running = false;
    if (DIR *d = ::opendir("/tmp")) {
        while (dirent *e = ::readdir(d))
            if (std::strncmp(e->d_name, "OSL_PIPE_", 9) == 0) running = true;
        ::closedir(d);
    }
    if (!running) {
        setIcons(profile);
        setCompactOnce(profile);
        setLanguages(profile);
    }
    args.push_back("-env:UserInstallation=file://" + profile);

    ::setenv("SAL_USE_VCLPLUGIN", "qt6", 1);
    ::setenv("QT_QPA_PLATFORM", "wayland", 1);
    ::setenv("QT_STYLE_OVERRIDE", "zirah", 1);
    ::setenv("QT_WAYLAND_DISABLE_WINDOWDECORATION", "1", 1);   // Zirah draws the title bar
    // LibreOffice opens links with "xdg-open" found on the PATH: Zirah's
    // stand-in comes first (zirah-office-link's question, then zirah-open)
    ::setenv("PATH", "/usr/lib/zirah/office:/usr/bin:/bin", 1);
    ::unsetenv("QT_PLUGIN_PATH");
    ::unsetenv("SAL_ENABLE_JAVA");
    ::unsetenv("LD_PRELOAD");
    ::unsetenv("LD_LIBRARY_PATH");
    // NVIDIA's card isn't LibreOffice's here: its drivers stay out (nvidiaout.h)
    zirah::keepNvidiaOut();
    std::vector<char *> argvOut;
    for (std::string &a : args) argvOut.push_back(a.data());
    argvOut.push_back(nullptr);
    ::execv(kSoffice, argvOut.data());
    std::fprintf(stderr, "zirah-office-edit: can't start LibreOffice: %s\n", std::strerror(errno));
    return 70;
}
