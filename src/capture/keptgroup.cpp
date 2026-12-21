// keptgroup.cpp: only in the shell and the lock screen (src/capture/capture.h,
// "Starting a protected desktop program").
//
// They keep their group (zirah-shell, zirah-lock) as the saved group id for
// as long as they run: that is how services know them. libdbus, though,
// takes any program whose saved group differs from its real one for a
// setgid program it must protect from whoever started it, and then ignores
// every D-Bus variable: it can't find the session bus at all, and the shell
// couldn't serve notifications or be org.zirah.Shell (found in QEMU,
// 9 December 2026). It asks with getresgid(), so the program has its own:
// the kernel's answer, with the kept group left out. Nothing else changes
// for the kernel, which still records the group; cleanStart() has already
// pinned or removed the variables libdbus then reads (the session bus is
// the session's own, the system bus its fixed address). glibc, GLib and the
// Vulkan loader decide by the kernel's AT_SECURE flag instead, so they still
// treat the program as setgid. The program's own checks use the system call
// (program.cpp).
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>

extern "C" __attribute__((visibility("default"))) int getresgid(gid_t *rgid, gid_t *egid, gid_t *sgid)
{
    gid_t r = 0, e = 0, s = 0;
    if (syscall(SYS_getresgid, &r, &e, &s) != 0) return -1;
    if (e == r) s = r;   // the kept group: only ever the saved one, with the real one in use
    if (rgid) *rgid = r;
    if (egid) *egid = e;
    if (sgid) *sgid = s;
    return 0;
}
