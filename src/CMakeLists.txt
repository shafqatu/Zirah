cmake_minimum_required(VERSION 3.25)
project(ferrix VERSION 0.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(FERRIX_VERSION "${PROJECT_VERSION}" CACHE STRING "Version shown in the UI")

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick DBus Svg Concurrent)
# Qt6::QuickPrivate (used for whole-frame painting) comes with Qt6Quick in Qt 6.8;
# its headers with the qt6-declarative-private-dev package.
find_package(LayerShellQt REQUIRED)
qt_standard_project_setup(REQUIRES 6.8)
qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)
# All QML modules land under build/qml/<URI path>, where tooling expects them.
set(QT_QML_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml")

# FERRIX_ONLY=<folder>[;<folder>…] builds the shared QML and those programs
# (for working on some apps while others are half-written); empty builds them
# all. A folder not on the list yet (still being written) builds only this way.
set(FERRIX_ONLY "" CACHE STRING "Build only these program folders (and src/ui)")
# An image's build (mkosi.build.chroot): what a computer without some development package would
# leave out with a line is an error there, so nothing goes missing from an image by itself
option(FERRIX_WHOLE "Stop when a part can't be built" OFF)
set(FERRIX_PROGRAMS
                    # Older versions of people's files: the service (ferrix-versiond) and its
                    # client, before Files and Control Panel, which show them
                    versions
                    shell greeter lock decoration desktop-plugin a11y-plugin input-plugin files notes terminal controlpanel taskmanager console diskusage
                    calculator reader mail open admin keyring passwords passwords-firefox installer securityd netmonitor
                    # ferrix-seal: the walls Ferrix Reader, Mail and Pictures start behind (src/common/seal.h)
                    seal
                    # Typing: Ferrix's add-on inside Fcitx 5, the shell's private link to it
                    typing-fcitx
                    downloads downloads-firefox
                    # Ferrix Passwords and Downloads in Chrome-type browsers from the Ferrix Store:
                    # the extensions (from passwords-firefox and downloads-firefox), the shim, the socket
                    browser-helpers
                    # Backup: the hourly backups (ferrix-backup, restic) behind Control Panel › Backup
                    backup
                    # Screenshot: the capture plugin and its client library first, then the
                    # marks engine (Ferrix.Draw), the app and the portal backend that use them
                    capture draw screenshot portal
                    # Whiteboard: reuses Ferrix.Draw (shape detection), so after draw
                    whiteboard
                    # Paint: reuses Ferrix.Draw too (rough shapes that tidy themselves)
                    paint
                    # Install Ferrix: from the install stick onto a disk, and Repair
                    # (its root helper is admin's ferrix-install-helper)
                    install-ferrix
                    # Welcome: the first start, run by greetd until someone has an account
                    # (its root helpers are admin's ferrix-welcome-helper and ferrix-disk-helper)
                    welcome
                    # Updates: the system-bus service (ferrix-updated) behind Control Panel ›
                    # Updates & Recovery and the power button's "Restart to update" (sealed Ferrix)
                    updated
                    # Firmware updates (fwupd and the LVFS: ferrix-firmware-helper, its polkit
                    # rule and the daily look) and the disk watcher (ferrix-disk-health, with
                    # ferrix-health-notices in every session); Control Panel builds their headers in
                    firmware diskhealth
                    # Lockers: containers and Linux boxes (Podman, rootless); builds Ferrix
                    # Terminal's view in, so after terminal
                    lockers
                    # Ferrix Pictures: the picture viewer and editor; its mark-up
                    # reuses Ferrix.Draw, so after draw
                    pictures
                    # Ferrix Video: the video player (mpv's library)
                    video
                    # Cast: the screen, a window, videos and photos on a TV; its mirror is
                    # a capture program (capture's client library), so after capture
                    cast
                    # Get help from a friend: the windows, the line to the other computer (Go) and
                    # the sealed unpacking of its pictures; its VP8 writer is built into cast's mirror
                    friend
                    # Nearby Share: files, links and text with phones and computers nearby
                    # (LocalSend's protocol); its trust checks are capture's trust.cpp. Its
                    # Firefox add-on ("Send to a Nearby Device…") reuses the Downloads bridge's framing
                    nearby nearby-firefox
                    # Ferrix Phone: the phone link (Android over KDE Connect protocol 8, iPhones
                    # over Bluetooth): the window, its service (bridge) and its sealed engine
                    phone
                    # Ferrix Audio: the music player (mpv's library, as Ferrix Video),
                    # with its sealed tag and picture reader (ferrix-audio-scan); Ferrix
                    # Recorder: recordings from microphones and the computer's sound
                    audio recorder
                    # Ferrix Camera: photos, films, QR codes and a mirror, from the
                    # cameras PipeWire offers (sealed: spec "camera" in src/seal)
                    camera
                    # Web apps: Netflix, Teams, WhatsApp or any site as an app of its own
                    # (ferrix-site, the Make App add-on); reuses the Downloads bridge's framing
                    sites
                    # Ferrix Store: apps from Flathub on Flatpak (libflatpak), with its root
                    # helpers (ferrix-store-helper, ferrix-store-admin)
                    store
                    # Built-in AI: the AI service (ferrix-aid), the engine's wall check and
                    # the engine itself (Debian's llama-server, built from Debian's source);
                    # Ask Professor, the window people ask it in (ferrix-ask)
                    ai ask
                    # Ferrix Help (ferrix-help): the pages, "Show me on my screen" and the tour
                    help
                    # Live captions: whisper.cpp built from Debian's source on the same ggml as
                    # the AI's llama.cpp, its walled engine, the model download and the listener
                    captions
                    jobs
                    # Ferrix Workflows: diagrams of the apps' actions (Pictures' engine and
                    # PDF's safe reader, so after pictures and reader); "At set times" makes
                    # Ferrix Jobs' jobs with its own copy of Jobs' schedule code
                    workflows
                    # Calendar and Contacts: the per-person service (ferrix-pim, on libical) and
                    # its client library first, then Ferrix Calendar and Ferrix Contacts
                    pim calendar contacts
                    # Search everything: Ferrix's own index of each person's files
                    # (SQLite FTS5, ferrix-search) and its sealed reader (ferrix-search-read)
                    search
                    # Search by meaning: its tests (the code runs inside ferrix-search and ferrix-aid)
                    meaning
                    # Ferrix Weather: the app and its sealed fetcher (ferrix-weather-fetch, the only
                    # part that goes online); the shell builds its core in for the top bar
                    weather
                    # Ferrix Dictionary: the window, the shell's Look up card's reader
                    # (ferrix-dictionary-lookup) and its sealed Wiktionary fetcher
                    dictionary
                    # Ferrix Clocks: alarms, timers, the stopwatch, world clocks; the alarm keeper
                    # (ferrix-clocks-agent, sealed: spec "clocks") and the root wake helper
                    # (ferrix-wake-helper); the shell, lock screen and greeter build its client in
                    clocks
                    # Ferrix Office: the window, its sealed office reader (ferrix-office-peek, also
                    # used by Files and the file picker), the editor's door and exact pages
                    # (LibreOffice from the office add-on, behind ferrix-seal) and the Qt Widgets style
                    office
                    # Windows apps: ferrix-windows (install, keep, open, run, remove) and each
                    # app's walls (ferrix-windows-wall); the runtime is its own package (mkosi/wine)
                    windows
                    # Open it just this once: any file or link in a locker that's thrown away when
                    # it closes (ferrix-once, its walls, its windows)
                    once
                    # Check for viruses, when asked (ferrix-viruscheck, its service ferrix-virusd);
                    # the checker itself is ClamAV's, from the "viruscheck" add-on
                    viruscheck
                    # The professor's weekly report (ferrix-report, its counter ferrix-weekly)
                    report
                    # The locker diary: what every app in a locker did, and its locker put back to
                    # an earlier day (ferrix-diary, its service ferrix-diaryd)
                    diary
                    # Travel mode: what stays at home, sealed on a drive (ferrix-travel, its engine
                    # ferrix-travel-engine and the sweep of the empty space, root own part)
                    travel
                    # Ferrix for Mac: ferrix-mac, the link to the Mac app (mac/) in Apple's
                    # virtual machines; the shell's side is src/shell/maclink.cpp
                    mac)
add_subdirectory(ui)
# The language each of them speaks, and windows read from the right
add_subdirectory(language)
foreach(extra IN LISTS FERRIX_ONLY)
    if(NOT extra IN_LIST FERRIX_PROGRAMS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${extra}/CMakeLists.txt")
        list(APPEND FERRIX_EXTRA ${extra})
    endif()
endforeach()
foreach(program IN LISTS FERRIX_PROGRAMS FERRIX_EXTRA)
    if(FERRIX_ONLY AND NOT program IN_LIST FERRIX_ONLY)
        continue()
    endif()
    # Apps still being written appear once they have a build file.
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${program}/CMakeLists.txt")
        add_subdirectory(${program})
    endif()
endforeach()
# Programs without windows (services, agents, helpers) speak the person's
# language too, through src/language's loader without its window parts.
# (Programs with windows have it through ferrixuiplugin; one in both lists
# would fail to link, which is how a mix-up shows.)
set(FERRIX_WINDOWLESS ferrix-apps-box ferrix-backup ferrix-box-commands ferrix-clocks-agent ferrix-clouds ferrix-crontab ferrix-diary
                      ferrix-health-notices ferrix-job-run ferrix-jobs-agent ferrix-jobs-helper ferrix-keyring
                      ferrix-lockers-copy ferrix-nearby-bridge ferrix-office-ai ferrix-once ferrix-open ferrix-passwords-bridge
                      ferrix-phone-engine ferrix-pim ferrix-search ferrix-securityd ferrix-travel-engine ferrix-updated ferrix-virusd ferrix-vpn-run ferrix-weather-fetch
                      ferrix-windows ferrix-workflow-run ferrix-workflows-agent)
foreach(program IN LISTS FERRIX_WINDOWLESS)
    if(TARGET ${program})
        # (an object library: its objects go into the program, with language.h)
        target_link_libraries(${program} PRIVATE ferrixlanguagecore)
    endif()
endforeach()

# Branding shared by the shell and the greeter.
set(FERRIX_BRANDING_DIR "${CMAKE_SOURCE_DIR}/../branding" CACHE PATH "Folder with the logo SVGs")
install(FILES ${FERRIX_BRANDING_DIR}/ferrix-mark-metal.svg
              ${FERRIX_BRANDING_DIR}/ferrix-mark-steelgold.svg
              ${FERRIX_BRANDING_DIR}/ferrix-mark-flat.svg
        DESTINATION share/ferrix)
