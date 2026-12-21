// Urdu and Pashto in Writer: a paragraph turns to the direction of the first
// letter typed in it (direction.cxx)
#pragma once

#include "common.hxx"

#include <com/sun/star/frame/XModel.hpp>

namespace zirahai
{
void watchDirection(const Reference<css::uno::XComponentContext> &ctx, const Reference<css::frame::XModel> &model);
}
