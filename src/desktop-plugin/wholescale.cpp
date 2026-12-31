#include "wholescale.hpp"

#include <wayfire/util/log.hpp>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <elf.h>
#include <fcntl.h>
#include <link.h>
#include <sys/mman.h>
#include <unistd.h>
#include <unordered_map>

namespace
{
// ---- LibreOffice's windows keep the size they opened with ---------------

// A window of LibreOffice's (or a part of one) and the whole size it first had
// on a screen, until the surface goes
struct kept_t
{
    wl_listener destroy;
    wlr_surface *surface;
    int32_t scale;
};
std::unordered_map<wlr_surface*, kept_t*> kept;

void forget_surface(wl_listener *listener, void*)
{
    kept_t *k = wl_container_of(listener, k, destroy);
    wl_list_remove(&k->destroy.link);
    kept.erase(k->surface);
    delete k;
}

// Each app connected now: whether it's LibreOffice
struct client_t
{
    wl_listener destroy;
    wl_client *client;
    bool office;
};
std::unordered_map<wl_client*, client_t*> clients;

void forget_client(wl_listener *listener, void*)
{
    client_t *c = wl_container_of(listener, c, destroy);
    wl_list_remove(&c->destroy.link);
    clients.erase(c->client);
    delete c;
}

// LibreOffice's program is soffice.bin: its name in /proc (comm, which
// anyone may read; the program's path would need ptrace's say-so). Asked
// once for each app, when it first draws on a screen.
bool is_office(wl_client *client)
{
    if (auto it = clients.find(client); it != clients.end())
    {
        return it->second->office;
    }

    pid_t pid = 0;
    uid_t uid = 0;
    gid_t gid = 0;
    wl_client_get_credentials(client, &pid, &uid, &gid);
    bool office = false;
    if (pid > 0)
    {
        char path[48];
        std::snprintf(path, sizeof path, "/proc/%d/comm", (int)pid);
        const int fd = ::open(path, O_RDONLY | O_CLOEXEC);
        if (fd >= 0)
        {
            char name[32] = {};
            const ssize_t n = ::read(fd, name, sizeof name - 1);
            ::close(fd);
            office = n >= 11 && std::strncmp(name, "soffice.bin", 11) == 0 && (name[11] == '\n' || name[11] == 0);
        }
    }

    auto *c = new client_t{};
    c->client = client;
    c->office = office;
    c->destroy.notify = forget_client;
    wl_client_add_destroy_listener(client, &c->destroy);
    clients[client] = c;
    if (office)
    {
        LOGI("zirah-desktop: LibreOffice (", pid, ")'s windows keep the size they open with");
    }

    return office;
}

// What Wayfire's core calls with the largest scale of the screens a window is
// on, cut down to a whole number: wlroots' function, with that scale rounded up
// instead. Screens the window is on are wlroots' list (the enter and leave
// events sent so far); a surface on none yet keeps what it's given (a pointer's
// picture, once: the next call, just after its enter, has the size above).
void set_scale_up(wlr_surface *surface, int32_t scale)
{
    float largest = 0;
    wlr_surface_output *on;
    wl_list_for_each(on, &surface->current_outputs, link)
    {
        largest = std::max(largest, on->output->scale);
    }

    wlr_surface_set_preferred_buffer_scale(surface,
        largest > 0 ? zirah_whole_scale::for_surface(surface, std::max(scale, zirah_whole_scale::whole(largest))) : scale);
}

struct search_t
{
    const char *name;
    void *expected;              // wlroots' function, as this plugin sees it
    void **slot    = nullptr;
    bool read_only = false;
};

// The program's entry for search->name in its relocations: the PLT's
// (DT_JMPREL) and the others (DT_RELA, a function whose address is taken).
// Only an entry holding wlroots' function counts. The program is the first
// object dl_iterate_phdr lists; returning 1 ends the list there.
int find_entry(dl_phdr_info *info, size_t, void *data)
{
    auto *search = static_cast<search_t*>(data);
    const ElfW(Dyn) *dynamic = nullptr;
    const ElfW(Phdr) *relro  = nullptr;
    for (int i = 0; i < info->dlpi_phnum; i++)
    {
        if (info->dlpi_phdr[i].p_type == PT_DYNAMIC)
        {
            dynamic = reinterpret_cast<const ElfW(Dyn)*>(info->dlpi_addr + info->dlpi_phdr[i].p_vaddr);
        } else if (info->dlpi_phdr[i].p_type == PT_GNU_RELRO)
        {
            relro = &info->dlpi_phdr[i];
        }
    }

    if (!dynamic)
    {
        return 1;
    }

    // The dynamic linker has made most of these addresses absolute; an
    // unmoved one is still an offset from where the program was loaded
    auto address = [info] (ElfW(Addr) a) { return a < info->dlpi_addr ? a + info->dlpi_addr : a; };
    const ElfW(Sym) *symbols = nullptr;
    const char *names = nullptr;
    const ElfW(Rela) *lists[2] = {nullptr, nullptr};
    size_t sizes[2] = {0, 0};
    bool plt_rela = true;
    for (const ElfW(Dyn) *d = dynamic; d->d_tag != DT_NULL; d++)
    {
        switch (d->d_tag)
        {
          case DT_SYMTAB:
            symbols = reinterpret_cast<const ElfW(Sym)*>(address(d->d_un.d_ptr));
            break;

          case DT_STRTAB:
            names = reinterpret_cast<const char*>(address(d->d_un.d_ptr));
            break;

          case DT_JMPREL:
            lists[0] = reinterpret_cast<const ElfW(Rela)*>(address(d->d_un.d_ptr));
            break;

          case DT_PLTRELSZ:
            sizes[0] = d->d_un.d_val;
            break;

          case DT_PLTREL:
            plt_rela = d->d_un.d_val == DT_RELA;
            break;

          case DT_RELA:
            lists[1] = reinterpret_cast<const ElfW(Rela)*>(address(d->d_un.d_ptr));
            break;

          case DT_RELASZ:
            sizes[1] = d->d_un.d_val;
            break;
        }
    }

    if (!symbols || !names || !plt_rela)
    {
        return 1;
    }

    for (int l = 0; l < 2 && !search->slot; l++)
    {
        for (size_t i = 0; lists[l] && i < sizes[l] / sizeof(ElfW(Rela)); i++)
        {
            const ElfW(Rela)& r = lists[l][i];
#if __SIZEOF_POINTER__ == 8
            const size_t sym = ELF64_R_SYM(r.r_info);
#else
            const size_t sym = ELF32_R_SYM(r.r_info);
#endif
            if (sym == 0 || std::strcmp(names + symbols[sym].st_name, search->name) != 0)
            {
                continue;
            }

            void **at = reinterpret_cast<void**>(info->dlpi_addr + r.r_offset);
            if (*at != search->expected)
            {
                continue;
            }

            search->slot = at;
            // Read-only after start: the whole pages of the RELRO part (the
            // dynamic linker leaves a last page shared with writable data as
            // it was)
            if (relro)
            {
                const uintptr_t page  = (uintptr_t)sysconf(_SC_PAGESIZE);
                const uintptr_t start = (info->dlpi_addr + relro->p_vaddr) & ~(page - 1);
                const uintptr_t end   = (info->dlpi_addr + relro->p_vaddr + relro->p_memsz) & ~(page - 1);
                const uintptr_t here  = reinterpret_cast<uintptr_t>(at);
                search->read_only = here >= start && here < end;
            }

            break;
        }
    }

    return 1;
}

// One pointer in the program's table, which the dynamic linker leaves
// read-only after start (RELRO): writable just for the write.
bool write_entry(void **at, void *value, bool read_only)
{
    const uintptr_t page = (uintptr_t)sysconf(_SC_PAGESIZE);
    void *start = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(at) & ~(page - 1));
    if (read_only && mprotect(start, page, PROT_READ | PROT_WRITE) != 0)
    {
        return false;
    }

    __atomic_store_n(at, value, __ATOMIC_SEQ_CST);
    if (read_only)
    {
        mprotect(start, page, PROT_READ);
    }

    return true;
}
}

int32_t zirah_whole_scale::whole(float scale)
{
    // (a 120th is the finest step fractional-scale-v1 tells apps)
    return std::max(1, (int32_t)std::ceil(scale - 1.0f / 240));
}

int32_t zirah_whole_scale::for_surface(wlr_surface *surface, int32_t scale)
{
    if (!surface || !surface->resource)
    {
        return scale;
    }

    if (auto it = kept.find(surface); it != kept.end())
    {
        return it->second->scale;
    }

    // (its windows, their menus and their parts; not the pointer's picture,
    // which Qt draws at whatever size it's told)
    if ((!wlr_xdg_surface_try_from_wlr_surface(surface) && !wlr_subsurface_try_from_wlr_surface(surface))
        || !is_office(wl_resource_get_client(surface->resource)))
    {
        return scale;
    }

    auto *k = new kept_t{};
    k->surface = surface;
    k->scale   = scale;
    k->destroy.notify = forget_surface;
    wl_signal_add(&surface->events.destroy, &k->destroy);
    kept[surface] = k;
    return scale;
}

void zirah_whole_scale::init()
{
    search_t search{"wlr_surface_set_preferred_buffer_scale",
        reinterpret_cast<void*>(&wlr_surface_set_preferred_buffer_scale)};
    dl_iterate_phdr(find_entry, &search);
    if (!search.slot)
    {
        LOGE("zirah-desktop: Wayfire's call to wlr_surface_set_preferred_buffer_scale wasn't found; ",
            "apps that draw only at whole sizes stay at the size below on screens at 125-175 %");
        return;
    }

    if (!write_entry(search.slot, reinterpret_cast<void*>(&set_scale_up), search.read_only))
    {
        LOGE("zirah-desktop: couldn't change Wayfire's call to wlr_surface_set_preferred_buffer_scale: ",
            std::strerror(errno));
        return;
    }

    slot = search.slot;
    read_only = search.read_only;
    LOGI("zirah-desktop: apps that draw only at whole sizes get the next whole size up");
}

void zirah_whole_scale::fini()
{
    if (slot && (*slot == reinterpret_cast<void*>(&set_scale_up)))
    {
        write_entry(slot, reinterpret_cast<void*>(&wlr_surface_set_preferred_buffer_scale), read_only);
    }

    slot = nullptr;
    for (auto& [surface, k] : kept)
    {
        wl_list_remove(&k->destroy.link);
        delete k;
    }

    kept.clear();
    for (auto& [client, c] : clients)
    {
        wl_list_remove(&c->destroy.link);
        delete c;
    }

    clients.clear();
}
