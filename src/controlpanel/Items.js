.pragma library

// Everything the Control Panel lists, in the design's groups and order.
// page: a page in this window; app: a tool that opens in its own window;
// plan: a page that is designed but not built yet (what it will hold).
// Icons are 24-unit line drawings; bg and fg are the Frosted tile's colours,
// from which the other themes paint their own tiles.

var groups = ["Personal", "Hardware", "System", "Security & Privacy"]

var items = [
    { id: "appearance", group: "Personal", label: "Appearance", desc: "Theme, top bar, effects", long: "How Zirah looks: theme, the top bar, accent, effects and motion.", bg: "#FCE7F3", fg: "#BE185D", page: true, d: "M12 3a9 9 0 1 0 0 18c1.1 0 2-.9 2-2 0-.5-.2-1-.5-1.3-.3-.4-.5-.8-.5-1.3 0-1.1.9-2 2-2h2.3c2.6 0 4.7-2.1 4.7-4.7C22 6.2 17.5 3 12 3z M7.5 11.5h.01 M10.5 7.5h.01 M15 7.5h.01" },
    { id: "wallpaper", group: "Personal", label: "Wallpaper", desc: "Pictures and colours", long: "The picture behind your windows, for each theme.", bg: "#E0F2FE", fg: "#0369A1", page: true, d: "M4 5h16v14H4z M4 16l5-5 4 4 3-3 4 4 M15.5 8.5h.01" },
    { id: "fonts", group: "Personal", label: "Fonts", desc: "Install and choose fonts", long: "Install fonts and choose the ones Zirah uses.", bg: "#FEF3C7", fg: "#B45309", page: true, d: "M4 20L10 4h1l6 16 M6.5 14h8 M17 20h4" },
    { id: "desktop", group: "Personal", label: "Desktop & Dock", desc: "Dock, desktop icons", long: "The dock, the desktop's icons and hot corners.", bg: "#E0E7FF", fg: "#4338CA", page: true, d: "M3 5h18v10H3z M6 18h12a1 1 0 0 1 1 1v1H5v-1a1 1 0 0 1 1-1z" },
    { id: "widgets", group: "Personal", label: "Widgets & plugins", desc: "Desktop widgets, bar plugins, scripts", long: "What you added, what each reads and where it may go online. Each runs walled off from Zirah’s shell.", bg: "#EDE9FE", fg: "#6D28D9", page: true, isNew: true, d: "M4 4h7v7H4z M13 4h7v7h-7z M4 13h7v7H4z M16.5 13v7 M13 16.5h7" },
    { id: "notifications", group: "Personal", label: "Notifications", desc: "Alerts, Do Not Disturb", long: "Which apps may notify you, and when to keep quiet.", bg: "#FFE4E6", fg: "#BE123C", page: true, d: "M6 16V11a6 6 0 0 1 12 0v5l2 2H4z M10 20a2 2 0 0 0 4 0" },
    { id: "search", group: "Personal", label: "Search", desc: "Apps, settings, files and what's in them", long: "One box for apps, settings, files and what’s in them. On this computer only.", bg: "#DBEAFE", fg: "#1D4ED8", page: true, d: "M14 3H6v18h5 M14 3l4 4v3 M14 3v4h4 M16 12a4 4 0 1 0 0 8a4 4 0 1 0 0-8z M19 19l2.5 2.5" },
    { id: "browser", group: "Personal", label: "Browser", desc: "Where links and web apps open", long: "The browser links open in, and your web apps too: Firefox, built in, or another one from Flathub.", bg: "#DBEAFE", fg: "#1D4ED8", page: true, isNew: true, d: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3.6 9h16.8 M3.6 15h16.8 M12 3c2.3 2.4 3.5 5.4 3.5 9s-1.2 6.6-3.5 9 M12 3c-2.3 2.4-3.5 5.4-3.5 9s1.2 6.6 3.5 9" },
    { id: "webapps", group: "Personal", label: "Web Apps", desc: "Netflix, Teams and any site as apps", long: "Streaming services, work and chat sites, and any site you choose, as apps of their own: own window, own sign-in, own wall.", bg: "#FAE8FF", fg: "#A21CAF", page: true, d: "M3 5h18v14H3z M3 9h18 M6 7h.01 M8.5 7h.01 M11 7h.01" },
    { id: "language", group: "Personal", label: "Language & Region", desc: "Language, formats, time", long: "Your languages, how dates, numbers and money look, the time zone and the clock.", bg: "#DCFCE7", fg: "#15803D", page: true, d: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.5 3.5 5.5 3.5 9s-1 6.5-3.5 9 M12 3c-2.5 2.5-3.5 5.5-3.5 9s1 6.5 3.5 9" },
    { id: "voice", group: "Personal", label: "Voice typing & reading", desc: "Type by talking, hear text read", long: "Type by talking (Ctrl twice) and have text read aloud (Super+R). Worked out on this computer; nothing is sent or saved.", bg: "#DBEAFE", fg: "#1D4ED8", page: true, isNew: true, d: "M9 3a3 3 0 0 1 3 3v5a3 3 0 0 1-6 0V6a3 3 0 0 1 3-3z M3.5 10a5.5 5.5 0 0 0 11 0 M9 15.5V19 M17 8.5a4 4 0 0 1 0 6 M19.5 6a7.5 7.5 0 0 1 0 11" },
    { id: "accessibility", group: "Personal", label: "Accessibility", desc: "Vision, hearing, motion", long: "Make Zirah easier to see, hear and use.", bg: "#DBEAFE", fg: "#1D4ED8", page: true, d: "M12 4a1.5 1.5 0 1 0 0 3a1.5 1.5 0 1 0 0-3z M5 9l7 1 7-1 M12 10v4 M9 21l3-7 3 7" },
    { id: "users", group: "Personal", label: "Users", desc: "Accounts and sign-in", long: "People who use this computer, and how they sign in.", bg: "#F3E8FF", fg: "#7E22CE", d: "M9 11a4 4 0 1 0 0-8a4 4 0 1 0 0 8z M2 21c0-3.9 3.1-7 7-7s7 3.1 7 7 M17 4a3 3 0 0 1 0 6 M19 14c1.8.7 3 2.5 3 4.6", plan: ["Add and remove people; standard or administrator", "Password, PIN and fingerprint sign-in", "Picture and name", "Automatic login (off in Strict)"] },
    { id: "accounts", group: "Personal", label: "Accounts", desc: "Mail, calendars, contacts and cloud drives", long: "Mail, calendars and contacts, shared by Mail, Calendar and Contacts, and cloud drives in Files.", bg: "#E0F2FE", fg: "#0369A1", page: true, isNew: true, d: "M4 6h16v12H4z M4 7l8 6 8-6 M16 15a3 3 0 1 0 0-.01 M14 20c.4-1.6 1.6-2.4 3-2.4s2.6.8 3 2.4" },

    { id: "displays", group: "Hardware", label: "Displays", desc: "Resolution, scale, night light", long: "Your screens: arrangement, resolution, scale and night light.", bg: "#DBEAFE", fg: "#1E40AF", page: true, d: "M3 4h18v12H3z M8 20h8 M12 16v4" },
    { id: "screenshot", group: "Hardware", label: "Screenshot & Recording", desc: "Pictures, recordings, shortcuts", long: "Where pictures go, how recordings are made, the shortcuts, and which apps may see your screen.", bg: "#FEE2E2", fg: "#B91C1C", page: true, d: "M4 8V4h4 M16 4h4v4 M20 16v4h-4 M8 20H4v-4 M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z" },
    { id: "sound", group: "Hardware", label: "Sound", desc: "Speakers, microphones", long: "What plays sound, what listens, and how loud.", bg: "#FCE7F3", fg: "#9D174D", d: "M4 10v4h4l5 4V6L8 10z M16 9a4 4 0 0 1 0 6 M19 6a8 8 0 0 1 0 12", plan: ["Output and input devices, with a level meter", "Volume per app", "Alert sound and sound theme", "Balance and mono audio"] },
    { id: "network", group: "Hardware", label: "Network", desc: "Wi-Fi, wired, VPN", long: "Wi-Fi, wired networks, VPNs and proxies.", bg: "#CFFAFE", fg: "#0E7490", d: "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01", plan: ["Wi-Fi networks nearby, with signal and security", "Wired connections", "WireGuard and other VPNs", "Hotspot, metered networks, private addresses"] },
    { id: "bluetooth", group: "Hardware", label: "Bluetooth", desc: "Pair devices", long: "Headphones, keyboards, mice and other Bluetooth devices.", bg: "#E0E7FF", fg: "#3730A3", d: "M7 7l10 10-5 4V3l5 4L7 17", plan: ["Turn Bluetooth on or off", "Pair a new device; battery level of paired ones", "Who can see this computer"] },
    { id: "games", group: "Hardware", label: "Games", desc: "Controllers, game mode", long: "Your game controllers and their batteries, game mode while you play, and which games play online here.", bg: "#FEE2E2", fg: "#B91C1C", page: true, isNew: true, d: "M7 9h10a4 4 0 0 1 4 4 3 3 0 0 1-5 2.2L14.5 14h-5L8 15.2A3 3 0 0 1 3 13a4 4 0 0 1 4-4z M8 11v3 M6.5 12.5h3 M15.5 12h.01 M17.5 13.5h.01" },
    { id: "phones", group: "Hardware", label: "Phones", desc: "Texts, notifications, battery", long: "Your phones on this computer: their texts and notifications, battery and ring. Android over Wi-Fi with KDE Connect, iPhone over Bluetooth.", bg: "#CCFBF1", fg: "#0F766E", page: true, d: "M8 2.5h8a2 2 0 0 1 2 2v15a2 2 0 0 1-2 2H8a2 2 0 0 1-2-2v-15a2 2 0 0 1 2-2z M11 18.5h2" },
    { id: "input", group: "Hardware", label: "Keyboard & Mouse", desc: "Layouts, shortcuts, touchpad", long: "Keyboard layouts, shortcuts, the mouse and touchpad.", bg: "#F1F5F9", fg: "#334155", d: "M3 7h18v10H3z M6 10h.01 M9 10h.01 M12 10h.01 M15 10h.01 M18 10h.01 M7 14h10", plan: ["Keyboard layouts and switching between them", "All keyboard shortcuts, searchable and changeable", "Pointer speed, natural scrolling, tap to click", "Touchpad gestures"] },
    { id: "printers", group: "Hardware", label: "Printers & Scanners", desc: "Add and manage", long: "Printers and scanners on this computer and the network.", bg: "#F5F5F4", fg: "#44403C", page: true, d: "M7 8V3h10v5 M5 8h14a2 2 0 0 1 2 2v6h-4 M3 16v-6a2 2 0 0 1 2-2 M7 14h10v7H7z" },
    { id: "power", group: "Hardware", label: "Power & Battery", desc: "Sleep, battery health", long: "Sleep, the lid, power modes and battery health.", bg: "#DCFCE7", fg: "#166534", d: "M7 6h11a1 1 0 0 1 1 1v10a1 1 0 0 1-1 1H7a1 1 0 0 1-1-1V7a1 1 0 0 1 1-1z M21 10v4 M10 9l-2 3h4l-2 3", plan: ["Power mode: saver, balanced, performance", "When to dim, lock and sleep", "Battery health and a charge limit to make it last", "What the lid and the power button do"] },
    { id: "hardware", group: "Hardware", label: "Hardware", desc: "Every part, and its driver", long: "Every part of this computer, and the driver each one uses.", bg: "#E2E8F0", fg: "#1E293B", page: true, d: "M8 8h8v8H8z M5 5h14v14H5z M9 2v3 M15 2v3 M9 19v3 M15 19v3 M2 9h3 M2 15h3 M19 9h3 M19 15h3" },
    { id: "drivers", group: "Hardware", label: "Drivers", desc: "Free and non-free", long: "Drivers that make some hardware work better, free and non-free.", bg: "#FFEDD5", fg: "#C2410C", page: true, d: "M14.7 6.3a4 4 0 0 0-5.4 5.4L3 18v3h3l6.3-6.3a4 4 0 0 0 5.4-5.4l-2.6 2.6-2.4-.6-.6-2.4z" },
    { id: "remote", group: "Hardware", label: "Remote access", desc: "Remote login and remote desktop", long: "Let other computers reach this one: log in from a terminal, or see and use this screen with the Zirah Remote app. Help from a friend is here too.", bg: "#CCFBF1", fg: "#0F766E", page: true, d: "M4 5h16v14H4z M7.5 9.5l3 2.5-3 2.5 M12.5 15h4" },
    { id: "casting", group: "Hardware", label: "Casting", desc: "Show this screen on a TV", long: "Your screen, one window, a video or photos on a TV or screen nearby, with Google Cast or Miracast.", bg: "#FCE7F3", fg: "#BE185D", page: true, d: "M3 5h18v12H3z M8 21h8 M12 17v4 M10 8.5l5 2.5-5 2.5z" },
    { id: "nearby", group: "Hardware", label: "Nearby Share", desc: "Send files to phones nearby", long: "", bg: "#CCFBF1", fg: "#0F766E", app: "org.zirah.Nearby", d: "M4 9h13 M14 5.5L17.5 9 14 12.5 M20 15H7 M10 11.5L6.5 15l3.5 3.5" },

    { id: "doctor", group: "System", label: "Zirah Doctor", desc: "Check-up and repair", long: "", bg: "#CCFBF1", fg: "#0F766E", app: "org.zirah.Doctor", d: "M6 3v5a4 4 0 0 0 8 0V3 M10 12v3a5 5 0 0 0 10 0v-2.5 M20 8.5a2 2 0 1 0 0.01 0" },
    { id: "tasks", group: "System", label: "Task Manager", desc: "Apps, CPU and memory", long: "", bg: "#DCFCE7", fg: "#15803D", app: "org.zirah.TaskManager", d: "M3 12h4l3-8 4 16 3-8h4" },
    { id: "console", group: "System", label: "Console", desc: "Logs and crash reports", long: "", bg: "#1E293B", fg: "#E2E8F0", app: "org.zirah.Console", d: "M4 5h16v14H4z M7 10l3 2-3 2 M12 15h5" },
    { id: "disks", group: "System", label: "Disks", desc: "What fills your disks, and their parts", long: "", bg: "#FEF9C3", fg: "#A16207", app: "org.zirah.DiskUsage", d: "M12 3a9 9 0 1 0 9 9h-9z M14 3.2A9 9 0 0 1 20.8 10H14z" },
    { id: "env", group: "System", label: "Environment & Aliases", desc: "Variables and shortcuts", long: "Environment variables for your programs, and short names for Terminal commands.", bg: "#EDE9FE", fg: "#6D28D9", page: true, d: "M8 4H6a2 2 0 0 0-2 2v4l-2 2 2 2v4a2 2 0 0 0 2 2h2 M16 4h2a2 2 0 0 1 2 2v4l2 2-2 2v4a2 2 0 0 1-2 2h-2" },
    { id: "software", group: "System", label: "Software", desc: "Apps, boxes, add-ons", long: "Everything installed on this computer, wherever it lives.", bg: "#DBEAFE", fg: "#1D4ED8", page: true, d: "M5 8h14l-1 12H6z M9 8V6a3 3 0 0 1 6 0v2" },
    { id: "updates", group: "System", label: "Updates & Recovery", desc: "Version, recovery", long: "System updates that can be undone, and ways to recover.", bg: "#D1FAE5", fg: "#047857", page: true, d: "M20 12a8 8 0 1 1-2.3-5.6 M20 4v4h-4" },
    { id: "backup", group: "System", label: "Backup", desc: "Copies of your files", long: "Encrypted copies of your files, on a drive or a server.", bg: "#E0F2FE", fg: "#075985", page: true, d: "M12 3c4.4 0 8 1.3 8 3s-3.6 3-8 3-8-1.3-8-3 3.6-3 8-3z M4 6v6c0 1.7 3.6 3 8 3s8-1.3 8-3V6 M4 12v6c0 1.7 3.6 3 8 3s8-1.3 8-3v-6" },
    { id: "about", group: "System", label: "About", desc: "This computer, Zirah", long: "Zirah version, this computer, and the licences.", bg: "#F1F5F9", fg: "#334155", page: true, d: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 11v6 M12 7.5h.01" },

    { id: "security", group: "Security & Privacy", label: "Security Center", desc: "Firewall, encryption, USB", long: "Everything that keeps this computer safe, and what is not set up yet.", bg: "#DCFCE7", fg: "#166534", page: true, d: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M9 12l2 2 4-4" },
    { id: "netmonitor", group: "Security & Privacy", label: "Network Monitor", desc: "Where apps connect", long: "", bg: "#CFFAFE", fg: "#155E75", app: "org.zirah.NetworkMonitor", d: "M5 14.5a2.5 2.5 0 1 0 0 5a2.5 2.5 0 1 0 0-5z M19 4a2 2 0 1 0 0 4a2 2 0 1 0 0-4z M20 14a2 2 0 1 0 0 4a2 2 0 1 0 0-4z M6.3 14.9C7.8 9.6 11.8 6.4 17 6 M7.5 16.3c3.2-1.9 6.8-2 10.5-.6" },
    { id: "certificates", group: "Security & Privacy", label: "Certificates", desc: "Sign and encrypt mail", long: "Prove who you are in email and documents, read mail encrypted to you, and choose which authorities this account trusts.", bg: "#E0E7FF", fg: "#3730A3", page: true, d: "M4 4h16v11H4z M8 8h8 M8 11h5 M15 15l-1.5 6 2.5-1.5 2.5 1.5-1.5-6" },
    { id: "travel", group: "Security & Privacy", label: "Travel", desc: "What stays home on a trip", long: "Leave at home what a trip doesn’t need, sealed, and lock this computer tighter until you’re back.", words: "travel trip journey holiday vacation border customs airport search seized stolen lost suitcase pack unpack away abroad leave behind home stricter", bg: "#F3E7DB", fg: "#8A4F24", page: true, d: "M4 8h16v12H4z M9 8V5h6v3 M8 8v12 M16 8v12" },
    { id: "privacy", group: "Security & Privacy", label: "Privacy", desc: "Camera, mic, location", long: "The camera, the microphone, your screen and your history, and which apps used them.", bg: "#FEF3C7", fg: "#92400E", page: true, d: "M2 12s3.6-7 10-7 10 7 10 7-3.6 7-10 7S2 12 2 12z M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z" },
    { id: "ai", group: "Security & Privacy", label: "Professor", desc: "The AI on this computer, no internet", long: "The professor: Zirah Help and an AI that runs on this computer, with no internet. He answers, and does what you ask with an Undo.", bg: "#F3E8FF", fg: "#7E22CE", page: true, d: "M12 3l1.8 5.2L19 10l-5.2 1.8L12 17l-1.8-5.2L5 10l5.2-1.8z M19 16l.8 2.2L22 19l-2.2.8L19 22l-.8-2.2L16 19l2.2-.8z" }
]

// Pages inside a page that searching finds by themselves (words: what people
// may type for them); the grid and the sidebar show only the page they're in
var parts = [
    { id: "notifications/weekly", group: "Personal", label: "The professor’s weekly report", desc: "Last week in four lines", long: "A short note about last week. Made on this computer, for you only.", words: "weekly week report monday mondays summary digest review last week professor what my apps did traffic trackers stopped camera microphone backups", bg: "#FFE4E6", fg: "#BE123C", page: true, d: "M6 3h12v18H6z M9 8h6 M9 12h6 M9 16h3" },
    { id: "security/viruses", group: "Security & Privacy", label: "Viruses", desc: "Check for viruses, when you ask", long: "Compares files, folders and USB sticks with a list of known viruses, only when you ask.", words: "antivirus anti-virus anti virus virus viruses malware trojan worm ransomware spyware scan scanner clamav defender infected locked away quarantine usb stick", bg: "#E0E7FF", fg: "#4338CA", page: true, d: "M12 8a5 5 0 0 1 5 5v2a5 5 0 0 1-10 0v-2a5 5 0 0 1 5-5z M9 8.5a3 3 0 0 1 6 0 M12 11v9 M7 12l-3.5-2 M7 15H3 M7.5 18L4.5 20.5 M17 12l3.5-2 M17 15h4 M16.5 18l3 2.5 M10 5.5L8.5 3.5 M14 5.5l1.5-2" },
    { id: "security/diary", group: "Security & Privacy", label: "Diary", desc: "What every app did in its locker", long: "Files it opened, sites it reached, the camera, the microphone. And its whole locker put back to a day before.", words: "diary history log activity what did it do record app locker rewind put back go back undo update broken broke older version restore roll back rollback downgrade yesterday before snapshot spy spying files opened sites reached", bg: "#DBEAFE", fg: "#1D4ED8", page: true, d: "M5 4h11a3 3 0 0 1 3 3v13H8a3 3 0 0 1-3-3z M5 17a3 3 0 0 1 3-3h11 M9 8h6" },
    { id: "travel/locks", group: "Security & Privacy", label: "Stricter while away", desc: "Six locks for the road", long: "A PIN at start, no fingerprint, new USB devices wait, locked when the lid closes, VPN first on open Wi-Fi, and not seen by others.", words: "travel trip strict stricter locks pin fingerprint usb lid vpn open wi-fi wifi hidden nearby bluetooth remote border", bg: "#F3E7DB", fg: "#8A4F24", page: true, d: "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3" },
    { id: "security/visits", group: "Security & Privacy", label: "Help from a friend", desc: "Who helped, and what they did", long: "The visits of the last 30 days: what was opened, changed and sent, and the way back.", words: "friend help helped visits visit support remote assistance screen sharing who was here what did they do history record change back", bg: "#CCFBF1", fg: "#0F766E", page: true, d: "M8 5a3 3 0 1 0 0 6a3 3 0 1 0 0-6z M2.5 19c0-3.3 2.4-5.5 5.5-5.5 1.2 0 2.3.3 3.2.9 M13 8l8 3.2-3.6 1.2L16.2 16z" },
    { id: "remote/help", group: "Hardware", label: "Help between two homes", desc: "Where a friend’s computer finds yours", long: "The switch, the meeting point and the name your friend reads.", words: "friend help remote support assistance teamviewer anydesk quick assist meeting point finder wormhole stun address homes apart", bg: "#CCFBF1", fg: "#0F766E", page: true, d: "M8 5a3 3 0 1 0 0 6a3 3 0 1 0 0-6z M2.5 19c0-3.3 2.4-5.5 5.5-5.5 1.2 0 2.3.3 3.2.9 M13 8l8 3.2-3.6 1.2L16.2 16z" },
    { id: "users/lend", group: "Personal", label: "Lend this computer", desc: "To someone else, for a while", long: "A friend, a child, a partner or a repair shop uses it in an account of its own, walled off from your things.", words: "lend lent lending borrow borrower guest account friend partner child kid repair shop someone else use my computer laptop", bg: "#F5E6C8", fg: "#8A5A12", owner: true, d: "M15 3.5a5.5 5.5 0 1 0 0.01 0 M11.2 12.8L3.5 20.5 M5.5 18.5l2.2 2.2 M8 16l2.2 2.2 M15 7.2h.01" },
    { id: "security/lending", group: "Security & Privacy", label: "Lending", desc: "Every time this computer was lent", long: "Who borrowed it, when and for how long, and what happened. Kept for a year, on your disk only.", words: "lend lent lending borrow borrowed borrower guest account friend partner child kid repair shop someone else use my computer who used it history note kept desktop", bg: "#F5E6C8", fg: "#8A5A12", page: true, owner: true, d: "M15 3.5a5.5 5.5 0 1 0 0.01 0 M11.2 12.8L3.5 20.5 M5.5 18.5l2.2 2.2 M8 16l2.2 2.2 M15 7.2h.01" },
    { id: "security/once", group: "Security & Privacy", label: "Just this once", desc: "Open files in a throwaway locker", long: "Anything opened just this once runs in a locker that sees only it, and is thrown away when it closes.", words: "open it just this once throwaway throw away disposable temporary sandbox sandboxed isolate isolated container macro macros suspicious suspect untrusted unknown unsafe risky attachment attachments exe installer virus malware quarantine test try", bg: "#DBEAFE", fg: "#1D4ED8", page: true, d: "M7 3h10 M7 21h10 M8 3c0 4.5 8 4.5 8 9s-8 4.5-8 9 M16 3c0 4.5-8 4.5-8 9s8 4.5 8 9" }
]

// Everyday words that should find an item ("ram" finds Task Manager)
var keywords = {
    tasks: "processes ram memory cpu monitor performance kill services", console: "logs journal crash errors events",
    disks: "storage space full drive cleanup", env: "path variables alias shell zsh bash export", drivers: "nvidia firmware gpu graphics card",
    browser: "browser web browser default browser links firefox chrome google chrome edge microsoft edge brave chromium internet",
    webapps: "web app webapp pwa site streaming netflix youtube prime video amazon hulu hbo max disney teams microsoft outlook office 365 word excel powerpoint gmail google docs slack whatsapp discord telegram zoom make app",
    hardware: "devices specs system information lspci usb pci",
    remote: "sharing remote login ssh terminal remote desktop zirah remote rdp vnc teamviewer anydesk screen sharing pair relay friend help",
    casting: "sharing cast casting chromecast google tv miracast airplay tv television projector mirror mirroring show on tv screen sharing",
    nearby: "sharing airdrop localsend send files receive files phone",
    software: "install uninstall apps store programs startup autostart default", security: "firewall antivirus usb encryption secure boot apparmor",
    screenshot: "screenshot screen shot print screen prtsc snip capture grab record recording recorder video screencast screen share sharing colour color picker ocr text clipboard",
    fonts: "typeface font text size", displays: "monitor resolution screen scale refresh night light brightness bright brighter dim dimmer darker backlight", network: "internet ethernet vpn anyconnect cisco globalprotect palo alto fortigate fortinet ikev2 ipsec l2tp sstp wireguard openvpn tailscale nordvpn proton mullvad surfshark expressvpn tunnel kill switch start boot wifi wi-fi wireless wlan hidden ssid router dns address trust trusted",
    games: "game gaming gamer play playing controller controllers gamepad gamepads joystick joypad pad xbox playstation dualsense dualshock switch pro joy-con joycon steam proton heroic lutris anti-cheat anticheat online battery rumble buzz test buttons game mode performance full speed will it play",
    phones: "phone android iphone sms text messages kde connect kdeconnect link notifications battery ring clipboard", bluetooth: "pair pairing headphones earbuds airpods galaxy buds headset noise cancellation transparency adaptive keyboard mouse speaker battery wireless", sound: "audio volume speakers microphone mic headphones output input balance test",
    appearance: "theme dark colours colors look accent dock motion effects top bar panel status icons activity meters cpu gpu memory swap see-through transparency transparent blur glass frosted windows solid", wallpaper: "background picture desktop image photo", updates: "upgrade rollback restore reset recovery rescue repair version", users: "account password login", desktop: "dock hot corners corner icons desktop magnify hide autohide see-through transparency transparent opacity top bar panel all apps grid launcher", notifications: "alerts banners do not disturb dnd quiet focus professor helper character warnings animation", voice: "dictation dictate speech to text talk talking microphone mic whisper ctrl twice super+y read aloud reading text to speech tts speak voices piper espeak narrate super+r listen",
    language: "locale region formats date time clock 24-hour timezone time zone ntp currency week number weeks calendar iso typing input method fcitx chinese japanese korean pinyin hangul mozc cangjie wubi cjk fonts ctrl+space", accessibility: "a11y zoom magnifier contrast invert colours colors pointer cursor big text size motion transparency screen reader orca speech voice blind braille narrator on-screen onscreen keyboard osk touch tablet sticky keys slow keys bounce keys typing help shift modifiers captions subtitles live captions deaf hard of hearing visual alerts flash bell beep mono sound balance whisper",
    power: "battery sleep suspend on battery unplugged charger power saver saver performance balanced dim darker brightness 60 hz blur backups wait lasts longer lid", input: "keyboard mouse touchpad shortcuts shortcut sheet hold super cheat sheet hotkeys typing clipboard history paste copies pin emoji kaomoji symbols skin tone", backup: "backup restore older versions previous version history restic time machine snapshot copy drive encrypted", printers: "printer print scanner scan cups ipp airprint toner ink queue paper", privacy: "camera microphone mic location permissions webcam history recent files telemetry tracking", certificates: "certificate smime s/mime encrypt sign signature p12 pfx pem csr authority ca trust key",
    accounts: "account google microsoft outlook icloud fastmail nextcloud caldav carddav calendar contacts mail sync",
    about: "version computer name licence license",
    search: "find spotlight index indexing everything files locate recent tracker baloo super space ocr places",
    widgets: "widget widgets plugin plugins plug-in add-on gadget gadgets desktop clock weather calendar pomodoro timer bar script scripts zwidget make your own code qml share",
    ai: "artificial intelligence llm chat chatbot assistant model ask professor zirah history local offline qwen granite",
    netmonitor: "traffic bandwidth connections internet data usage sites countries map firewall block blocklist trackers ads malware phishing quiet"
}

// In other languages the words come translated (src/language/words.py reads
// these fields, as it reads Help's pages); the English stays on as it.en and
// keywordsEn, for searching in either, and the groups keep their English
// names as keys (groupName shows one).
var searchWords = "help search words"
function tr(text, meaning) { return text ? (meaning ? qsTranslate("controlpanel", text, meaning) : qsTranslate("controlpanel", text)) : text }
function groupName(g) { return tr(g) }
var keywordsEn = {}
items.concat(parts).forEach(function (it) {
    it.en = { label: it.label, desc: it.desc, long: it.long || "", plan: it.plan || [], words: it.words || "" }
    it.label = tr(it.label)
    it.desc = tr(it.desc)
    if (it.long) it.long = tr(it.long)
    if (it.plan) it.plan = it.plan.map(function (p) { return tr(p) })
    if (it.words) it.words = tr(it.words, searchWords)
})
for (var kw in keywords) { keywordsEn[kw] = keywords[kw]; keywords[kw] = tr(keywords[kw], searchWords) }

// While this computer is lent, the borrower's Control Panel leaves out the
// owner's pages (owner: true, Security Center › Lending: src/lend)
var borrower = false
function setBorrower(b) { borrower = !!b }
function shown(it) { return !(borrower && it.owner) }

// Old names that still open their pages, for the links people and other
// programs have: Sharing & Casting became Remote access and Casting in
// 0.9.14 (zirah-control-panel --page sharing, sharing/help; Zirah Remote
// 0.1.1 says "Control Panel › Sharing")
var renamed = { sharing: "remote" }
function current(id) {
    var top = (id || "").split("/")[0]
    return renamed[top] ? renamed[top] + id.slice(top.length) : id
}

function byId(id) {
    if (renamed[id]) id = renamed[id]
    for (var i = 0; i < items.length; ++i) if (items[i].id === id) return items[i]
    return null
}

// The illustrated picture (branding/icons) an item's page shows, for Control
// Panel's tiles and the launcher's search alike: its own id, or the Zirah app
// it shares a drawing with (no "casting" or "phones" picture is drawn); a
// page inside a page has its page's
var sharedIcon = { casting: "cast", tasks: "taskmanager", disks: "diskusage", phones: "phone" }
function iconOf(id) {
    var top = current(id || "").split("/")[0]
    return sharedIcon[top] || top
}

// Each word typed must begin a word of the item, in the person's language
// or in English; case, hyphens and apostrophes don't matter ("wifi" finds
// Wi-Fi). Letters from U+00C0 on are word letters (Urdu, Hindi, Chinese…);
// Chinese has no spaces, so its words may be found inside a longer run.
function words(text) {
    return text.toLowerCase().replace(/[-'’]/g, "").split(/[^0-9a-z\u00C0-\u1FFF\u3040-\uFFEF]+|[\u060C\u061B\u061F\u06D4\u0964\u0965\u3000-\u303F\uFF01-\uFF0F\uFF1A-\uFF20]/)
            .filter(function (w) { return w.length > 0 })
}
function begins(h, w) { return h.indexOf(w) === 0 || (/[\u3400-\u9fff]/.test(w) && h.indexOf(w) > 0) }
// Searching finds a page by every word of its own (names, the words it's
// searched by, its lines and plans, the sentence under it), except that:
// - a page's whole name typed lists the pages whose names or search words
//   have each word of it, and the pages inside them; not the ones that only
//   mention it in their lines ("Network": Network Monitor too);
// - a word of a page's name doesn't find other pages by their sentences.
// "About" found The professor's weekly report by "A short note about last
// week", and so did "Sobre", "关于", "Om" and others in their languages;
// Slovenian "O" found 42 pages (25 Dec 2026).
function nameWords(it) { return [words(it.label), words((it.en || {}).label || "")] }
var allNameWords = null
function naming(w) {
    if (!allNameWords) {
        allNameWords = []
        items.concat(parts).forEach(function (it) { nameWords(it).forEach(function (n) { allNameWords = allNameWords.concat(n) }) })
    }
    return allNameWords.indexOf(w) >= 0
}
// The page whose whole name this is, or null (the last one asked is kept:
// every item asks it of the same words)
var namedFor = null, namedPage = null
function named(want) {
    var typed = want.join(" ")
    if (typed === namedFor) return namedPage
    var all = items.concat(parts), page = null
    for (var i = 0; i < all.length && !page; ++i)
        if (nameWords(all[i]).some(function (n) { return n.join(" ") === typed })) page = all[i]
    namedFor = typed
    namedPage = page
    return page
}
// (A short word, of three letters or fewer, only as a whole word: Slovenian
// "O", Afrikaans "Oor" in "oorfone", Latvian "Par" in "parole")
function byName(it, want, page) {
    if (it.id.indexOf(page.id + "/") === 0) return true
    var have = words(it.label + " " + (keywords[it.id] || it.words || "") + " " + (it.en || {}).label + " " + (keywordsEn[it.id] || (it.en || {}).words || ""))
    return want.every(function (w) { return have.some(function (h) { return w.length < 4 && !/[\u3400-\u9fff]/.test(w) ? h === w : begins(h, w) }) })
}
function matches(it, query) {
    var want = words(query)
    if (!want.length) return true
    var page = named(want)
    if (page) return byName(it, want, page)
    var e = it.en || {}
    var near = words(it.label + " " + it.desc + " " + (it.plan || []).join(" ") + " " + (keywords[it.id] || it.words || "") + " "
                     + (e.label || "") + " " + (e.desc || "") + " " + (e.plan || []).join(" ") + " " + (keywordsEn[it.id] || e.words || ""))
    var far = words((it.long || "") + " " + (e.long || ""))
    return want.every(function (w) {
        return near.some(function (h) { return begins(h, w) }) || (!naming(w) && far.some(function (h) { return begins(h, w) }))
    })
}
function grouped(query) {
    var out = []
    var all = (words(query || "").length ? items.concat(parts) : items).filter(shown)
    for (var g = 0; g < groups.length; ++g) {
        var list = all.filter(function (it) { return it.group === groups[g] && matches(it, query || "") })
        if (list.length) out.push({ label: groups[g], name: groupName(groups[g]), items: list })
    }
    return out
}

// What Enter opens: the page whose whole name was typed, else the first that
// was found, or the page inside it that was found too
function exact(found, query) {
    var page = named(words(query || ""))
    if (page && found.some(function (g) { return g.items.indexOf(page) >= 0 })) return page
    var first = found[0].items[0]
    return found[0].items.filter(function (it) { return it.id.indexOf(first.id + "/") === 0 })[0] || first
}

// Colour mixing for the themed tiles
function mix(a, b, amount) {
    function p(h) { return [1, 3, 5].map(function (i) { return parseInt(h.slice(i, i + 2), 16) }) }
    var x = p(a), y = p(b)
    return "#" + x.map(function (v, i) { return ("0" + Math.round(v + (y[i] - v) * amount).toString(16)).slice(-2) }).join("")
}
