cmake_minimum_required(VERSION 3.25)
project(zirah VERSION 0.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(ZIRAH_VERSION "${PROJECT_VERSION}" CACHE STRING "Version shown in the UI")

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick DBus Svg Concurrent)
# Qt6::QuickPrivate (used for whole-frame painting) comes with Qt6Quick in Qt 6.8;
# its headers with the qt6-declarative-private-dev package.
find_package(LayerShellQt REQUIRED)
qt_standard_project_setup(REQUIRES 6.8)
qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)
# All QML modules land under build/qml/<URI path>, where tooling expects them.
set(QT_QML_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml")

# Hardening (0.9.8): what Debian's own packages get from dpkg-buildflags, for
# Zirah's code too. A memory fault then stops the program instead of being
# usable: stack canaries, checked string and memory calls, no stack clash,
# branch protection (BTI/PAC on ARM, CET on Intel), and full RELRO (the
# symbol table read-only after start). mkosi.build.chroot refuses an image
# whose compile or link steps go without these, and scripts/release-check.sh
# checks every program the image has of Zirah's. Off only for sanitizer and
# fuzz builds (scripts/fuzz.sh, dev.sh's tests-asan), where ASan checks more.
# compile_commands.json in the build folder, for static analysis (clang-tidy)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
option(ZIRAH_HARDEN "Build with the hardening flags" ON)
if(ZIRAH_HARDEN AND CMAKE_CXX_FLAGS MATCHES "-fsanitize=")
    # A sanitizer build (scripts/asan-check.sh passes its flags as CXXFLAGS):
    # fortified calls would go round ASan's own checks, which see more
    set(ZIRAH_HARDEN OFF)
endif()
# ZIRAH_HARDEN_C_FLAGS / ZIRAH_HARDEN_LINK_FLAGS: the same flags as one string,
# for what is built as a project of its own (ExternalProject: llama.cpp in
# src/ai, whisper.cpp in src/captions), which add_compile_options doesn't reach;
# empty when hardening is off
set(ZIRAH_HARDEN_C_FLAGS "")
set(ZIRAH_HARDEN_LINK_FLAGS "")
if(ZIRAH_HARDEN)
    set(ZIRAH_HARDEN_C_FLAGS "-U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=3 -fstack-protector-strong -fstack-clash-protection -Wformat -Werror=format-security")
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
        string(APPEND ZIRAH_HARDEN_C_FLAGS " -mbranch-protection=standard")
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
        string(APPEND ZIRAH_HARDEN_C_FLAGS " -fcf-protection=full")
    endif()
    set(ZIRAH_HARDEN_LINK_FLAGS "-Wl,-z,relro -Wl,-z,now")
    separate_arguments(_harden_c UNIX_COMMAND "${ZIRAH_HARDEN_C_FLAGS}")
    separate_arguments(_harden_link UNIX_COMMAND "${ZIRAH_HARDEN_LINK_FLAGS}")
    add_compile_options(${_harden_c})
    add_link_options(${_harden_link})
endif()
# zirah_static_pie(TARGET): a program linked static but position-independent,
# for sandboxes without Zirah's libraries (a browser's, a box's): its place in
# memory differs each run. It must carry no library search path. Qt's
# qt_standard_project_setup() gives every program one ($ORIGIN:…), and glibc
# stops a static-pie program that has one before anything else runs: an
# assertion in its start-up code, which then dies with SIGSEGV because the
# program isn't set up yet. All three such helpers did so on every start from
# 0.9.8 to 0.9.10 (problem reports R-G40ZH, R-4FZAA). mkosi.build.chroot
# refuses an image with such a program.
function(zirah_static_pie target)
    target_link_options(${target} PRIVATE -static-pie)
    set_target_properties(${target} PROPERTIES SKIP_BUILD_RPATH ON BUILD_WITH_INSTALL_RPATH OFF INSTALL_RPATH "")
endfunction()

# ZIRAH_ONLY=<folder>[;<folder>…] builds the shared QML and those programs
# (for working on some apps while others are half-written); empty builds them
# all. A folder not on the list yet (still being written) builds only this way.
set(ZIRAH_ONLY "" CACHE STRING "Build only these program folders (and src/ui)")
# An image's build (mkosi.build.chroot): what a computer without some development package would
# leave out with a line is an error there, so nothing goes missing from an image by itself
option(ZIRAH_WHOLE "Stop when a part can't be built" OFF)
set(ZIRAH_PROGRAMS
                    # Older versions of people's files: the service (zirah-versiond) and its
                    # client, before Files and Control Panel, which show them
                    versions
                    # Spell check everywhere: the spelling service (zirah-spelld) every
                    # app with a writing field asks (src/ui's SpellCheck), before them
                    spell
                    shell greeter lock decoration desktop-plugin a11y-plugin input-plugin files notes terminal controlpanel taskmanager console diskusage
                    calculator reader mail open admin keyring passwords passwords-firefox installer securityd netmonitor
                    # Zirah Scan: scanners and phones (after reader: it makes PDFs with Reader's safe reader)
                    scan
                    # zirah-seal: the walls Zirah Reader, Mail and Pictures start behind (src/common/seal.h)
                    seal
                    # Typing: Zirah's add-on inside Fcitx 5, the shell's private link to it
                    typing-fcitx
                    downloads downloads-firefox
                    # Zirah Passwords and Downloads in Chrome-type browsers from the Zirah Store:
                    # the extensions (from passwords-firefox and downloads-firefox), the shim, the socket
                    browser-helpers
                    # Backup: the hourly backups (zirah-backup, restic) behind Control Panel › Backup
                    backup
                    # Screenshot: the capture plugin and its client library first, then the
                    # marks engine (Zirah.Draw), the app and the portal backend that use them
                    capture draw screenshot portal
                    # Whiteboard: reuses Zirah.Draw (shape detection), so after draw
                    whiteboard
                    # Paint: reuses Zirah.Draw too (rough shapes that tidy themselves)
                    paint
                    # Install Zirah: from the install stick onto a disk, and Repair
                    # (its root helper is admin's zirah-install-helper)
                    install-zirah
                    # Welcome: the first start, run by greetd until someone has an account
                    # (its root helpers are admin's zirah-welcome-helper and zirah-disk-helper)
                    welcome
                    # Updates: the system-bus service (zirah-updated) behind Control Panel ›
                    # Updates & Recovery and the power button's "Restart to update" (sealed Zirah)
                    updated
                    # Firmware updates (fwupd and the LVFS: zirah-firmware-helper, its polkit
                    # rule and the daily look) and the disk watcher (zirah-disk-health, with
                    # zirah-health-notices in every session); Control Panel builds their headers in
                    firmware diskhealth
                    # Lockers: containers and Linux boxes (Podman, rootless); builds Zirah
                    # Terminal's view in, so after terminal
                    lockers
                    # The printer box: makers' own printer and scanner drivers in one walled Debian
                    # box of the computer's, with its own CUPS (reuses Lockers' nsbind, so after it)
                    printbox
                    # Zirah Pictures: the picture viewer and editor; its mark-up
                    # reuses Zirah.Draw, so after draw
                    pictures
                    # Zirah Video: the video player (mpv's library)
                    video
                    # Cast: the screen, a window, videos and photos on a TV; its mirror is
                    # a capture program (capture's client library), so after capture
                    cast
                    # Zirah Remote: Zirah's own remote desktop for the Zirah Remote app (the
                    # door on UDP in Rust, src/remote/line, and the screen's walled program)
                    remotedesktop
                    # Get help from a friend: the windows, the line to the other computer (Go) and
                    # the sealed unpacking of its pictures; its VP8 writer is built into cast's mirror
                    friend
                    # Nearby Share: files, links and text with phones and computers nearby
                    # (LocalSend's protocol); its trust checks are capture's trust.cpp. Its
                    # Firefox add-on ("Send to a Nearby Device…") reuses the Downloads bridge's framing
                    nearby nearby-firefox
                    # Zirah Phone: the phone link (Android over KDE Connect protocol 8, iPhones
                    # over Bluetooth): the window, its service (bridge) and its sealed engine
                    phone
                    # Earbuds: AirPods, Galaxy Buds and other Bluetooth headphones (zirah-earbuds
                    # and its microphone); the page is in Control Panel, the cards in the shell
                    earbuds
                    # Zirah Audio: the music player (mpv's library, as Zirah Video),
                    # with its sealed tag and picture reader (zirah-audio-scan); Zirah
                    # Recorder: recordings from microphones and the computer's sound
                    audio recorder
                    # Zirah Camera: photos, films, QR codes and a mirror, from the
                    # cameras PipeWire offers (sealed: spec "camera" in src/seal)
                    camera
                    # Web apps: Netflix, Teams, WhatsApp or any site as an app of its own
                    # (zirah-site, the Make App add-on); reuses the Downloads bridge's framing
                    sites
                    # Zirah Store: apps from Flathub on Flatpak (libflatpak), with its root
                    # helpers (zirah-store-helper, zirah-store-admin)
                    store
                    # Built-in AI: the AI service (zirah-aid), the engine's wall check and
                    # the engine itself (Debian's llama-server, built from Debian's source);
                    # Ask Professor, the window people ask it in (zirah-ask)
                    ai ask
                    # Zirah Help (zirah-help): the pages, "Show me on my screen" and the tour
                    help
                    # Live captions: whisper.cpp built from Debian's source on the same ggml as
                    # the AI's llama.cpp, its walled engine, the model download and the listener
                    captions
                    # Read aloud: libpiper (a copy of piper1-gpl's, on Debian's ONNX Runtime
                    # and eSpeak NG), its walled engine, the voice download and the player
                    readaloud
                    jobs
                    # Zirah Workflows: diagrams of the apps' actions (Pictures' engine and
                    # PDF's safe reader, so after pictures and reader); "At set times" makes
                    # Zirah Jobs' jobs with its own copy of Jobs' schedule code
                    workflows
                    # Calendar and Contacts: the per-person service (zirah-pim, on libical) and
                    # its client library first, then Zirah Calendar and Zirah Contacts
                    pim calendar contacts
                    # Search everything: Zirah's own index of each person's files
                    # (SQLite FTS5, zirah-search) and its sealed reader (zirah-search-read)
                    search
                    # Search by meaning: its tests (the code runs inside zirah-search and zirah-aid)
                    meaning
                    # Zirah Weather: the app and its sealed fetcher (zirah-weather-fetch, the only
                    # part that goes online); the shell builds its core in for the top bar
                    weather
                    # Zirah Chat: the window (sealed, no network), its service and Delta Chat's
                    # core, which is built apart (scripts/build-deltachat.sh)
                    chat
                    # Zirah Dictionary: the window, the shell's Look up card's reader
                    # (zirah-dictionary-lookup) and its sealed Wiktionary fetcher
                    dictionary
                    # Zirah Clocks: alarms, timers, the stopwatch, world clocks; the alarm keeper
                    # (zirah-clocks-agent, sealed: spec "clocks") and the root wake helper
                    # (zirah-wake-helper); the shell, lock screen and greeter build its client in
                    clocks
                    # Zirah Office: the window, its sealed office reader (zirah-office-peek, also
                    # used by Files and the file picker), the editor's door and exact pages
                    # (LibreOffice from the office add-on, behind zirah-seal) and the Qt Widgets style
                    office
                    # Windows apps: zirah-windows (install, keep, open, run, remove) and each
                    # app's walls (zirah-windows-wall); the runtime is its own package (mkosi/wine)
                    windows
                    # Open it just this once: any file or link in a locker that's thrown away when
                    # it closes (zirah-once, its walls, its windows)
                    once
                    # Check for viruses, when asked (zirah-viruscheck, its service zirah-virusd);
                    # the checker itself is ClamAV's, from the "viruscheck" add-on
                    viruscheck
                    # The professor's weekly report (zirah-report, its counter zirah-weekly)
                    report
                    # Problem reports: a crash's or a problem's report, read first and cleaned here,
                    # sent only to Zirah's own report server with a yes (zirah-problems, its agent
                    # zirah-problems-agent and the sealed zirah-problems-send); off without a receiver
                    problems
                    # The locker diary: what every app in a locker did, and its locker put back to
                    # an earlier day (zirah-diary, its service zirah-diaryd)
                    diary
                    # Travel mode: what stays at home, sealed on a drive (zirah-travel, its engine
                    # zirah-travel-engine and the sweep of the empty space, root own part)
                    travel
                    # Zirah for Mac: zirah-mac, the link to the Mac app (mac/) in Apple's
                    # virtual machines; the shell's side is src/shell/maclink.cpp
                    mac
                    # Widgets and plugins (0.9.6): the widget host zirah-widgets, the walled
                    # zirah-widget-walled and the Widgets kit (src/widgets/CONTRACT.md); after
                    # weather, pim and clocks, whose libraries feed Zirah's own widgets
                    widgets
                    # Zirah Doctor (0.9.7): a check-up that fixes what it can (zirah-doctor, its
                    # pkexec helper zirah-doctor-helper and the monthly check-up's timer); a front
                    # door to Virus check, Disks, Disk health, Task Manager, Updates and Backup
                    doctor
                    # Lend it safely (0.9.7): zirah-lendd, root, hands the computer to someone
                    # else on a walled desktop of their own and takes it back (src/lend/CONTRACT.md);
                    # the faces are the shell's, the lock's, the greeter's, Control Panel's
                    lend
                    # Games (0.9.11, the Gaming board): zirah-games (game mode's word, controllers,
                    # Will it play?), zirah-xscreen (an X screen of one game's own), Valve's
                    # controller rules; Steam itself comes from the Store
                    games
                    # Ludo (0.9.11): the board game, at one computer or with people on the same
                    # network (Zirah computers by themselves, phones by a page the host serves);
                    # its door, port 8150, is securityd's isLudoDoor
                    ludo)
add_subdirectory(ui)
# The language each of them speaks, and windows read from the right
add_subdirectory(language)
foreach(extra IN LISTS ZIRAH_ONLY)
    if(NOT extra IN_LIST ZIRAH_PROGRAMS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${extra}/CMakeLists.txt")
        list(APPEND ZIRAH_EXTRA ${extra})
    endif()
endforeach()
foreach(program IN LISTS ZIRAH_PROGRAMS ZIRAH_EXTRA)
    if(ZIRAH_ONLY AND NOT program IN_LIST ZIRAH_ONLY)
        continue()
    endif()
    # Apps still being written appear once they have a build file.
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${program}/CMakeLists.txt")
        add_subdirectory(${program})
    endif()
endforeach()
# Programs without windows (services, agents, helpers) speak the person's
# language too, through src/language's loader without its window parts.
# (Programs with windows have it through zirahuiplugin; one in both lists
# would fail to link, which is how a mix-up shows.)
set(ZIRAH_WINDOWLESS zirah-apps-box zirah-backup zirah-box-commands zirah-box-doors zirah-chatd zirah-clocks-agent zirah-clouds zirah-crontab zirah-diary
                      zirah-health-notices zirah-job-run zirah-jobs-agent zirah-jobs-helper zirah-keyring
                      zirah-lockers-copy zirah-nearby-bridge zirah-office-ai zirah-once zirah-open zirah-passwords-bridge
                      zirah-phone-engine zirah-pim zirah-search zirah-securityd zirah-travel-engine zirah-updated zirah-virusd zirah-vpn-run zirah-weather-fetch
                      zirah-windows zirah-workflow zirah-workflow-run zirah-workflow-web zirah-workflows-agent)
foreach(program IN LISTS ZIRAH_WINDOWLESS)
    if(TARGET ${program})
        # (an object library: its objects go into the program, with language.h)
        target_link_libraries(${program} PRIVATE zirahlanguagecore)
    endif()
endforeach()

# Branding shared by the shell and the greeter.
set(ZIRAH_BRANDING_DIR "${CMAKE_SOURCE_DIR}/../branding" CACHE PATH "Folder with the logo SVGs")
# (branding/mark.py makes them: E, the shield; E for 16-39 px; E flat; F, the
# crest, and F in two layers for its shine)
install(FILES ${ZIRAH_BRANDING_DIR}/zirah-mark-metal.svg
              ${ZIRAH_BRANDING_DIR}/zirah-mark-small.svg
              ${ZIRAH_BRANDING_DIR}/zirah-mark-flat.svg
              ${ZIRAH_BRANDING_DIR}/zirah-crest.svg
              ${ZIRAH_BRANDING_DIR}/zirah-crest-under.svg
              ${ZIRAH_BRANDING_DIR}/zirah-crest-over.svg
        DESTINATION share/zirah)
