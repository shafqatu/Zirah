#pragma once
// Switches that only test builds have (cmake -DZIRAH_KEYRING_TEST_HOOKS=ON):
// ZIRAH_KEYRING_TEST=1 with ZIRAH_KEYRING_KDF=fast, _GRACE_SECONDS,
// _PROMPTER, _TEST_SPEAKER and _TEST_ZIRAH_DIR (a folder of the tester's
// that counts as Zirah's programs' place, callers.h). The installed keyring
// is built without them and never reads them: anything that can set the
// person's environment (environment.d, `systemctl --user set-environment`)
// could otherwise swap the prompt program for one that captures the login
// password, weaken the key derivation, or make its own folder Zirah's.
#include <QtGlobal>

inline bool keyringTestMode()
{
#ifdef ZIRAH_KEYRING_TEST_HOOKS
    return qEnvironmentVariable("ZIRAH_KEYRING_TEST") == QLatin1String("1");
#else
    return false;
#endif
}
