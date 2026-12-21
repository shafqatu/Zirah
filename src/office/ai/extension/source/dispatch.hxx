// Zirah AI's toolbar button and right-click submenu (dispatch.cxx)
#pragma once

#include "common.hxx"

namespace zirahai
{
Reference<css::uno::XInterface> SAL_CALL Dispatch_create(const Reference<css::uno::XComponentContext> &ctx);
OUString SAL_CALL Dispatch_name();
Sequence<OUString> SAL_CALL Dispatch_services();

Reference<css::uno::XInterface> SAL_CALL Job_create(const Reference<css::uno::XComponentContext> &ctx);
OUString SAL_CALL Job_name();
Sequence<OUString> SAL_CALL Job_services();
}
