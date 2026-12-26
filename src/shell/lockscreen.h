#pragma once
// Is Zirah's own lock screen up in this session? One answer for every part
// of the shell that acts differently while the screen is locked (USB cards,
// Lend, Workflows' shortcuts, typing and reading aloud, clipboard history,
// Weather). A process's name isn't enough: any program of the person's can
// call itself zirah-lock (security-0.9.10).
bool zirahLockScreenUp();
