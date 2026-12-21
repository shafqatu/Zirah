// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The friend's hand in the compositor (../CONTRACT.md): where the picture a
// friend sees lies on the screen, what is covered in it, and, when the person
// said "use it with you", the friend's mouse and keys as devices of their own.
//
// Part of the zirah-capture plugin, so that what is black in the picture and
// what the friend can't reach are decided by the same list. Only the desktop
// may call it (src/capture/ipc-server.cpp: every method but a few named ones
// is the shell's alone):
//
//   zirah-friend/watch                      → events "zirah-friend/over" {"why": mine|time|lock}
//   zirah-friend/area   {"output": name} | {"view": id} | {}   what's shared from now on
//                        → {"x","y","w","h" (the screens' own points), "covered": [[x,y,w,h]…] (0…1), "locked", "gone"}
//   zirah-friend/use    {"seconds": n}      n > 0: they may; 0: no longer
//   zirah-friend/input  {"t": move|button|wheel|key, …}        CONTRACT.md, "What the two may say"
//
// It stops by itself, whatever the desktop does: after the time it was given
// (ten minutes at most), when the person moves their own mouse, when the
// screen locks, when the desktop's connection goes.
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <wayfire/geometry.hpp>
#include <wayfire/view.hpp>

namespace zirah_capture
{
class friend_hand_t
{
  public:
    struct eyes_t
    {
        std::function<bool(const std::string&)> covered;              // black in every picture?
        std::function<std::vector<wf::geometry_t>()> covered_boxes;   // where, on the screens
        std::function<bool()> locked;
        std::function<wayfire_view(uint32_t)> view;
        std::function<wf::geometry_t(wayfire_view)> frame;            // a window as its picture shows it, on the screens
    };

    explicit friend_hand_t(eyes_t eyes);
    ~friend_hand_t();

  private:
    struct impl;
    std::unique_ptr<impl> d;
};
}
