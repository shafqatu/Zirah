// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The shop's box (Lend it safely, the Repair shop preset; board LendDesktop):
// for a repair shop's account, every new Terminal side opens inside a Linux
// box of the shop's own, as root inside it only: rootless Podman, Debian 13,
// Lockers' labels, made the first time it's wanted. A lent account has no
// subordinate ids, so Podman maps one id: root inside is the lent account
// outside (no keep-id), and root's home is ~/Linux files/shop-box. apt stays
// root (its _apt user isn't mapped); packages that make users of their own
// can't go in. Nothing of the owner's is in it: it belongs to the shop's own
// account. Other people's Terminal is as before.
//
//   zirah-terminal --shop-box    (what such a side runs) makes and starts the
//                                box if it has to, saying so, then becomes
//                                `podman exec -it --user root shop-box bash -l`
#include <QCoreApplication>
#include <QStringList>

class ShopBox
{
    Q_DECLARE_TR_FUNCTIONS(ShopBox)
public:
    static constexpr const char *kName = "shop-box";
    static constexpr const char *kImage = "quay.io/toolbx-images/debian-toolbox:13";

    /** This account is a repair shop's, while the computer is lent to it */
    static bool wanted();
    /** What a side runs for it */
    static QStringList command();
    /** zirah-terminal --shop-box */
    static int run(int argc, char *argv[]);
};
