// Zirah AI inside Zirah Office: the extension's entry points (LibreOffice's
// shared-library loader asks here for each implementation named in
// zirah-ai.components): the sidebar's panel factory, the vnd.zirah.ai:
// command handler, and the job that adds the right-click submenu.
#include "dispatch.hxx"
#include "panel.hxx"

#include <cppuhelper/factory.hxx>
#include <cppuhelper/implementationentry.hxx>
#include <uno/environment.h>
#include <uno/lbnames.h>

namespace
{
const cppu::ImplementationEntry kEntries[] = {
    {zirahai::PanelFactory_create, zirahai::PanelFactory_name, zirahai::PanelFactory_services, cppu::createSingleComponentFactory,
     nullptr, 0},
    {zirahai::Dispatch_create, zirahai::Dispatch_name, zirahai::Dispatch_services, cppu::createSingleComponentFactory, nullptr, 0},
    {zirahai::Job_create, zirahai::Job_name, zirahai::Job_services, cppu::createSingleComponentFactory, nullptr, 0},
    {nullptr, nullptr, nullptr, nullptr, nullptr, 0},
};
}

extern "C" SAL_DLLPUBLIC_EXPORT void *component_getFactory(const char *implName, void *serviceManager, void *registryKey)
{
    return cppu::component_getFactoryHelper(implName, serviceManager, registryKey, kEntries);
}

extern "C" SAL_DLLPUBLIC_EXPORT void component_getImplementationEnvironment(const char **envTypeName, uno_Environment **)
{
    *envTypeName = CPPU_CURRENT_LANGUAGE_BINDING_NAME;
}
