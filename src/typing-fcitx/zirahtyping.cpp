// Zirah's add-on inside Fcitx 5 ("zirah", docs/design.md "Typing"): the
// one door between Fcitx and the Zirah shell.
//
// The shell starts Fcitx itself (src/shell/typing.cpp) with one end of a
// socket pair (SOCK_SEQPACKET) on the file descriptor named by
// ZIRAH_TYPING_FD. This add-on talks on it and on nothing else: no D-Bus
// name, no socket in the file system, so no other program can type through
// Fcitx or watch what it shows. (Fcitx is started with --disable=all and a
// fixed list of add-ons: its D-Bus, kimpanel, clipboard and virtual-keyboard
// doors are never loaded.) When the shell goes away, Fcitx quits: a new shell
// starts a new one.
//
// Each packet is one message, fields separated by tabs; text the shell sends
// to be typed is the rest of the packet after the first tab.
//
//   shell -> here
//     commit<TAB>TEXT          type TEXT into the text box that has the focus
//                              (answer: committed<TAB>1|0); voice typing's
//                              words being said go first
//     words<TAB>TEXT           as commit, but never into a password box (the
//                              box's own word, here, as it is now)
//     spaced<TAB>TEXT          voice typing's first words of a round: as
//                              commit, with a space in front when the box says
//                              the cursor is just after a letter, a digit or a
//                              mark that ends a sentence (answer:
//                              committed<TAB>1|0<TAB>1 when a space went in)
//     preedit<TAB>TEXT         voice typing: the words being said, shown in the
//                              text box underlined and not yet typed ("" takes
//                              them away); never in a password box
//     delete<TAB>TEXT          voice typing's Undo: take TEXT out from just
//                              before the cursor, only if it is there (answer:
//                              deleted<TAB>1|0; 0 when the box doesn't say what
//                              it holds, or holds something else there)
//     key<TAB>KEY              the on-screen keyboard: a key ("a", "Return",
//                              "Control+a") through the input method, pressed
//                              and let go, as a real keyboard's would be
//     switch<TAB>ID            use this input method
//     next                     the next one (as Ctrl+Space)
//     methods<TAB>ID<TAB>ID…   the list (Language & Region › Typing); the first
//                              keyboard layout in it is the default layout
//     list                     every input method installed (answer: available)
//     pick<TAB>N               candidate N on the page shown
//     page<TAB>1|-1            the candidates' next or previous page
//     osk<TAB>1|0              the on-screen keyboard is shown: send panels
//     reload<TAB>ADDON|all     read settings again (the shell wrote them)
//   here -> shell
//     hello<TAB>1
//     methods<TAB>CURRENT<TAB>ENTRY<TAB>ENTRY…   ENTRY = id \x1f name \x1f native
//                              name \x1f label \x1f language
//     available<TAB>ENTRY<TAB>…                  (the same, all installed)
//     current<TAB>ID
//     focus<TAB>1|0<TAB>PURPOSE<TAB>PROGRAM<TAB>CAN   a text box has the focus
//                              or not; CAN: what it can do, "preedit" and
//                              "surrounding" with commas between
//     panel<TAB>PREEDIT<TAB>PREV<TAB>NEXT<TAB>CANDIDATE<TAB>…   (osk only)
//     committed<TAB>1|0[<TAB>1: spaced put a space in front]
//     deleted<TAB>1|0
#include <cctype>
#include <fcitx-utils/capabilityflags.h>
#include <fcitx-utils/event.h>
#include <fcitx-utils/handlertable.h>
#include <fcitx-utils/key.h>
#include <fcitx-utils/log.h>
#include <fcitx-utils/textformatflags.h>
#include <fcitx-utils/utf8.h>
#include <fcitx-utils/trackableobject.h>
#include <fcitx/addonfactory.h>
#include <fcitx/addoninstance.h>
#include <fcitx/addonmanager.h>
#include <fcitx/candidatelist.h>
#include <fcitx/event.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputcontextmanager.h>
#include <fcitx/inputmethodentry.h>
#include <fcitx/inputmethodgroup.h>
#include <fcitx/inputmethodmanager.h>
#include <fcitx/inputpanel.h>
#include <fcitx/instance.h>
#include <fcitx/surroundingtext.h>
#include <fcitx/text.h>
#include <fcitx/userinterface.h>

#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <memory>
#include <string>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

namespace {

constexpr size_t kMaxPacket = 256 * 1024;

std::vector<std::string> splitTabs(const std::string &s, size_t max = 0)
{
    std::vector<std::string> out;
    size_t start = 0;
    while (true) {
        if (max && out.size() + 1 == max) {
            out.push_back(s.substr(start));
            break;
        }
        const size_t tab = s.find('\t', start);
        if (tab == std::string::npos) {
            out.push_back(s.substr(start));
            break;
        }
        out.push_back(s.substr(start, tab - start));
        start = tab + 1;
    }
    return out;
}

// Fields we send must not hold our separators
std::string clean(std::string s)
{
    for (char &c : s)
        if (c == '\t' || c == '\x1f' || c == '\n') c = ' ';
    return s;
}

const char *purposeOf(fcitx::CapabilityFlags caps)
{
    using fcitx::CapabilityFlag;
    if (caps.test(CapabilityFlag::Password) || caps.test(CapabilityFlag::Sensitive)) return "password";
    if (caps.test(CapabilityFlag::Terminal)) return "terminal";
    if (caps.test(CapabilityFlag::Url)) return "url";
    if (caps.test(CapabilityFlag::Email)) return "email";
    if (caps.test(CapabilityFlag::Dialable)) return "phone";
    if (caps.test(CapabilityFlag::Number) || caps.test(CapabilityFlag::Digit)) return "number";
    if (caps.test(CapabilityFlag::Name)) return "name";
    if (caps.test(CapabilityFlag::Date)) return "date";
    if (caps.test(CapabilityFlag::Time)) return "time";
    return "normal";
}

class ZirahTyping : public fcitx::AddonInstance
{
public:
    explicit ZirahTyping(fcitx::Instance *instance) : instance_(instance)
    {
        const char *fdText = getenv("ZIRAH_TYPING_FD");
        if (fdText) {
            char *end = nullptr;
            const long fd = strtol(fdText, &end, 10);
            int type = 0;
            socklen_t len = sizeof(type);
            if (end && !*end && fd > 2 && getsockopt(int(fd), SOL_SOCKET, SO_TYPE, &type, &len) == 0
                && type == SOCK_SEQPACKET) {
                fd_ = int(fd);
                // Never handed on to what Fcitx starts (Mozc's server)
                fcntl(fd_, F_SETFD, FD_CLOEXEC);
            }
            unsetenv("ZIRAH_TYPING_FD");
        }
        if (fd_ < 0) {
            FCITX_WARN() << "zirah: no link to the Zirah shell; doing nothing";
            return;
        }
        io_ = instance_->eventLoop().addIOEvent(
            fd_, fcitx::IOEventFlag::In, [this](fcitx::EventSourceIO *, int, fcitx::IOEventFlags flags) {
                if (flags.test(fcitx::IOEventFlag::Hup) || flags.test(fcitx::IOEventFlag::Err)) {
                    gone();
                    return true;
                }
                readLink();
                return true;
            });
        watch();
        send("hello\t1");
        // After the other add-ons have loaded their input methods
        defer_ = instance_->eventLoop().addDeferEvent([this](fcitx::EventSource *) {
            sendMethods();
            return true;
        });
    }

    ~ZirahTyping() override
    {
        if (fd_ >= 0) close(fd_);
    }

private:
    void watch()
    {
        using fcitx::EventType;
        using fcitx::EventWatcherPhase;
        handlers_.emplace_back(instance_->watchEvent(EventType::InputContextFocusIn, EventWatcherPhase::Default,
                                                     [this](fcitx::Event &e) {
                                                         auto &ice = static_cast<fcitx::InputContextEvent &>(e);
                                                         focused_ = ice.inputContext()->watch();
                                                         sendFocus(ice.inputContext(), true);
                                                     }));
        handlers_.emplace_back(instance_->watchEvent(EventType::InputContextFocusOut, EventWatcherPhase::Default,
                                                     [this](fcitx::Event &e) {
                                                         auto &ice = static_cast<fcitx::InputContextEvent &>(e);
                                                         if (spoken_.get() == ice.inputContext()) spoken_.unwatch();
                                                         if (focused_.get() == ice.inputContext()) {
                                                             focused_.unwatch();
                                                             sendFocus(ice.inputContext(), false);
                                                         }
                                                     }));
        handlers_.emplace_back(instance_->watchEvent(EventType::InputContextCapabilityChanged,
                                                     EventWatcherPhase::Default, [this](fcitx::Event &e) {
                                                         auto &ice = static_cast<fcitx::InputContextEvent &>(e);
                                                         if (focused_.get() == ice.inputContext())
                                                             sendFocus(ice.inputContext(), true);
                                                     }));
        for (auto type : {EventType::InputContextSwitchInputMethod, EventType::InputContextInputMethodActivated}) {
            handlers_.emplace_back(instance_->watchEvent(type, EventWatcherPhase::PostInputMethod,
                                                         [this](fcitx::Event &) { sendCurrent(); }));
        }
        handlers_.emplace_back(instance_->watchEvent(EventType::InputMethodGroupChanged, EventWatcherPhase::Default,
                                                     [this](fcitx::Event &) { sendMethods(); }));
        handlers_.emplace_back(instance_->watchEvent(EventType::InputContextUpdateUI, EventWatcherPhase::Default,
                                                     [this](fcitx::Event &e) {
                                                         auto &ue = static_cast<fcitx::InputContextUpdateUIEvent &>(e);
                                                         if (osk_ && ue.component() == fcitx::UserInterfaceComponent::InputPanel)
                                                             sendPanel(ue.inputContext());
                                                     }));
    }

    void gone()
    {
        // The shell went away: so does Fcitx (the next shell starts its own)
        FCITX_INFO() << "zirah: the Zirah shell went away; quitting";
        io_.reset();
        instance_->exit();
    }

    void send(const std::string &message)
    {
        if (fd_ < 0) return;
        if (::send(fd_, message.data(), message.size(), MSG_NOSIGNAL | MSG_DONTWAIT) < 0 && errno == EPIPE) gone();
    }

    void readLink()
    {
        std::string buffer(kMaxPacket, '\0');
        while (true) {
            const ssize_t n = recv(fd_, buffer.data(), buffer.size(), MSG_DONTWAIT);
            if (n == 0) {
                gone();
                return;
            }
            if (n < 0) {
                if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) gone();
                return;
            }
            heard(buffer.substr(0, size_t(n)));
        }
    }

    // Whether TEXT, typed at the cursor, needs a space in front: the box says
    // what's just before the cursor, and it's a letter, a digit or a mark
    // that ends a sentence or a clause, and TEXT starts with a letter or digit
    static bool needsSpace(fcitx::InputContext *ic, const std::string &text)
    {
        if (!ic->capabilityFlags().test(fcitx::CapabilityFlag::SurroundingText)) return false;
        const fcitx::SurroundingText &around = ic->surroundingText();
        if (!around.isValid() || around.cursor() == 0) return false;
        const std::string &all = around.text();
        const size_t at = fcitx::utf8::ncharByteLength(all.begin(), around.cursor());
        if (at == 0 || at > all.size()) return false;
        size_t start = at - 1;
        while (start > 0 && (static_cast<unsigned char>(all[start]) & 0xC0) == 0x80) --start;
        const uint32_t before = fcitx::utf8::getChar(all.substr(start, at - start));
        const uint32_t first = fcitx::utf8::getChar(text);
        if (before == fcitx::utf8::INVALID_CHAR || first == fcitx::utf8::INVALID_CHAR) return false;
        // (letters of scripts written with spaces: Chinese never gets one)
        auto wordy = [](uint32_t c) { return c < 0x80 ? std::isalnum(int(c)) != 0 : c >= 0xC0 && c < 0x2000; };
        if (!wordy(first)) return false;
        if (wordy(before)) return true;
        switch (before) {
        case '.': case ',': case '!': case '?': case ';': case ':': case ')': case ']': case '"':
        case 0x2019: case 0x201D: case 0x060C: case 0x061F: case 0x06D4: case 0x0964:
            return true;
        default:
            return false;
        }
    }

    fcitx::InputContext *target()
    {
        fcitx::InputContext *ic = focused_.get();
        if (ic && ic->hasFocus()) return ic;
        ic = instance_->mostRecentInputContext();
        return ic && ic->hasFocus() ? ic : nullptr;
    }

    void heard(const std::string &packet)
    {
        const size_t tab = packet.find('\t');
        const std::string what = packet.substr(0, tab);
        const std::string rest = tab == std::string::npos ? std::string() : packet.substr(tab + 1);
        if (what == "commit" || what == "words") {
            fcitx::InputContext *ic = target();
            if (ic && what == "words" && std::string(purposeOf(ic->capabilityFlags())) == "password") { send("committed\t0"); return; }
            if (ic) unsay(ic);
            if (ic && !rest.empty()) ic->commitString(rest);
            send(ic ? "committed\t1" : "committed\t0");
        } else if (what == "spaced") {
            fcitx::InputContext *ic = target();
            if (ic) unsay(ic);
            if (!ic || rest.empty()) { send("committed\t0"); return; }
            if (std::string(purposeOf(ic->capabilityFlags())) == "password") { send("committed\t0"); return; }
            const bool space = needsSpace(ic, rest);
            ic->commitString(space ? " " + rest : rest);
            send(space ? "committed\t1\t1" : "committed\t1");
        } else if (what == "preedit") {
            fcitx::InputContext *ic = target();
            if (!ic) return;
            // Never in a password box, and never over an input method's own
            // words being put together
            if (std::string(purposeOf(ic->capabilityFlags())) == "password") { unsay(ic); return; }
            if (spoken_.get() != ic && !ic->inputPanel().clientPreedit().empty()) return;
            if (rest.empty()) { unsay(ic); return; }
            fcitx::Text text;
            text.append(rest, fcitx::TextFormatFlags(fcitx::TextFormatFlag::Underline) | fcitx::TextFormatFlag::DontCommit);
            text.setCursor(int(rest.size()));
            ic->inputPanel().setClientPreedit(text);
            ic->updatePreedit();
            spoken_ = ic->watch();
        } else if (what == "delete") {
            fcitx::InputContext *ic = target();
            bool done = false;
            if (ic && !rest.empty() && ic->capabilityFlags().test(fcitx::CapabilityFlag::SurroundingText)) {
                const fcitx::SurroundingText &around = ic->surroundingText();
                const std::string &all = around.text();
                const unsigned cursor = around.cursor();
                const size_t chars = fcitx::utf8::lengthValidated(rest);
                if (around.isValid() && chars != fcitx::utf8::INVALID_LENGTH && cursor >= chars) {
                    // The characters just before the cursor, as bytes
                    const size_t endByte = fcitx::utf8::ncharByteLength(all.begin(), cursor);
                    const size_t startByte = fcitx::utf8::ncharByteLength(all.begin(), cursor - unsigned(chars));
                    if (endByte <= all.size() && all.compare(startByte, endByte - startByte, rest) == 0) {
                        ic->deleteSurroundingText(-int(chars), unsigned(chars));
                        done = true;
                    }
                }
            }
            send(done ? "deleted\t1" : "deleted\t0");
        } else if (what == "key") {
            fcitx::InputContext *ic = target();
            if (!ic) return;
            const fcitx::Key key(rest);
            if (!key.isValid()) return;
            for (bool release : {false, true}) {
                fcitx::KeyEvent event(ic, key, release);
                if (!ic->keyEvent(event)) ic->forwardKey(key, release);
            }
        } else if (what == "switch") {
            if (instance_->inputMethodManager().entry(rest)) instance_->setCurrentInputMethod(rest);
            sendCurrent();
        } else if (what == "next") {
            instance_->enumerate(true);
            sendCurrent();
        } else if (what == "methods") {
            setMethods(splitTabs(rest));
        } else if (what == "list") {
            sendAvailable();
        } else if (what == "pick") {
            fcitx::InputContext *ic = target();
            auto list = ic ? ic->inputPanel().candidateList() : nullptr;
            const int i = atoi(rest.c_str());
            if (list && i >= 0 && i < list->size()) list->candidate(i).select(ic);
        } else if (what == "page") {
            fcitx::InputContext *ic = target();
            auto list = ic ? ic->inputPanel().candidateList() : nullptr;
            auto pageable = list ? list->toPageable() : nullptr;
            if (!pageable) return;
            if (atoi(rest.c_str()) > 0 && pageable->hasNext()) pageable->next();
            else if (atoi(rest.c_str()) < 0 && pageable->hasPrev()) pageable->prev();
            ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
        } else if (what == "osk") {
            osk_ = rest == "1";
            if (osk_) sendPanel(target());
        } else if (what == "reload") {
            if (rest == "all" || rest.empty()) instance_->reloadConfig();
            else instance_->reloadAddonConfig(rest);
        }
    }

    std::string entryText(const fcitx::InputMethodEntry &e)
    {
        return clean(e.uniqueName()) + '\x1f' + clean(e.name()) + '\x1f' + clean(e.nativeName()) + '\x1f'
               + clean(e.label()) + '\x1f' + clean(e.languageCode());
    }

    void sendMethods()
    {
        auto &manager = instance_->inputMethodManager();
        std::string message = "methods\t" + clean(instance_->currentInputMethod());
        for (const auto &item : manager.currentGroup().inputMethodList()) {
            if (const auto *entry = manager.entry(item.name())) message += '\t' + entryText(*entry);
        }
        send(message);
    }

    void sendAvailable()
    {
        std::string message = "available";
        instance_->inputMethodManager().foreachEntries([&](const fcitx::InputMethodEntry &entry) {
            // Keyboard layouts are Keyboard & Mouse's; only the language ones here
            if (entry.uniqueName().rfind("keyboard-", 0) != 0) message += '\t' + entryText(entry);
            return true;
        });
        send(message);
    }

    void sendCurrent() { send("current\t" + clean(instance_->currentInputMethod())); }

    void sendFocus(fcitx::InputContext *ic, bool in)
    {
        const fcitx::CapabilityFlags caps = ic->capabilityFlags();
        std::string can;
        if (caps.test(fcitx::CapabilityFlag::Preedit)) can = "preedit";
        if (caps.test(fcitx::CapabilityFlag::SurroundingText)) can += can.empty() ? "surrounding" : ",surrounding";
        // A box that turned into a password box loses the words being said at once
        if (std::string(purposeOf(caps)) == "password") unsay(ic);
        send(std::string("focus\t") + (in ? "1" : "0") + '\t' + purposeOf(caps) + '\t' + clean(ic->program()) + '\t' + can);
    }

    // Voice typing's words being said, taken away again
    void unsay(fcitx::InputContext *ic)
    {
        if (!ic || spoken_.get() != ic) return;
        spoken_.unwatch();
        ic->inputPanel().setClientPreedit(fcitx::Text());
        ic->updatePreedit();
    }

    void sendPanel(fcitx::InputContext *ic)
    {
        std::string message = "panel\t";
        bool prev = false, next = false;
        std::string cands;
        if (ic) {
            const auto &panel = ic->inputPanel();
            std::string pre = panel.clientPreedit().toString();
            if (pre.empty()) pre = panel.preedit().toString();
            message += clean(pre);
            if (auto list = panel.candidateList()) {
                if (auto pageable = list->toPageable()) {
                    prev = pageable->hasPrev();
                    next = pageable->hasNext();
                }
                for (int i = 0; i < list->size(); ++i) cands += '\t' + clean(list->candidate(i).text().toString());
            }
        }
        message += std::string("\t") + (prev ? "1" : "0") + '\t' + (next ? "1" : "0") + cands;
        send(message);
    }

    void setMethods(const std::vector<std::string> &ids)
    {
        auto &manager = instance_->inputMethodManager();
        fcitx::InputMethodGroup group(manager.currentGroup().name());
        std::string layout, firstOther;
        for (const auto &id : ids) {
            if (id.empty() || !manager.entry(id)) continue;
            group.inputMethodList().emplace_back(id);
            if (id.rfind("keyboard-", 0) == 0) {
                if (layout.empty()) layout = id.substr(9);
            } else if (firstOther.empty()) {
                firstOther = id;
            }
        }
        if (group.inputMethodList().empty()) return;
        if (layout.empty()) layout = manager.currentGroup().defaultLayout();
        group.setDefaultLayout(layout);
        group.setDefaultInputMethod(firstOther);
        manager.setGroup(std::move(group));
        manager.save();
        sendMethods();
    }

    fcitx::Instance *instance_;
    int fd_ = -1;
    bool osk_ = false;
    std::unique_ptr<fcitx::EventSourceIO> io_;
    std::unique_ptr<fcitx::EventSource> defer_;
    std::vector<std::unique_ptr<fcitx::HandlerTableEntry<fcitx::EventHandler>>> handlers_;
    fcitx::TrackableObjectReference<fcitx::InputContext> focused_;
    fcitx::TrackableObjectReference<fcitx::InputContext> spoken_;   // shows voice typing's words being said
};

class ZirahTypingFactory : public fcitx::AddonFactory
{
    fcitx::AddonInstance *create(fcitx::AddonManager *manager) override
    {
        return new ZirahTyping(manager->instance());
    }
};

}   // namespace

FCITX_ADDON_FACTORY(ZirahTypingFactory)
