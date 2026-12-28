/* zirah-printbox-usb-acl [--remove] DEVNODE: udev's helper for the printer box
 * (70-zirah-printbox.rules, written by its service for each USB printer
 * handed to the box). Adds one entry to the device file's access list: the
 * box's account, zirah-printbox, may read and write it. --remove takes that
 * entry away again (the box's service, for a device no longer handed in: udev
 * only ever adds, so a removed printer's device kept the box's entry until it
 * was plugged in again; QEMU 28 Dec 2026). Nothing else changes:
 * the file's owner, group and other entries stay as they are (logind's
 * uaccess entry for the person at the computer, if any). Only character
 * devices under /dev/bus/usb/ and /dev/usb/lp*.
 *
 * The access list is the kernel's system.posix_acl_access attribute, read,
 * changed and written back here (no libacl): a header (version 2) and
 * entries of tag, permissions and id, sorted by tag then id, with a mask
 * entry once there are named users or groups. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

#define ACL_VERSION 2
#define TAG_USER_OBJ 0x01
#define TAG_USER 0x02
#define TAG_GROUP_OBJ 0x04
#define TAG_GROUP 0x08
#define TAG_MASK 0x10
#define TAG_OTHER 0x20
#define UNDEFINED_ID ((uint32_t)-1)
#define MAX_ENTRIES 64

struct entry
{
    uint16_t tag, perm;
    uint32_t id;
};

static int by_tag_then_id(const void *a, const void *b)
{
    const struct entry *x = a, *y = b;
    if (x->tag != y->tag) return x->tag < y->tag ? -1 : 1;
    return x->id < y->id ? -1 : x->id > y->id;
}

static int put(unsigned char *at, uint16_t v16a, uint16_t v16b, uint32_t v32)
{
    /* little endian, as the kernel keeps it */
    at[0] = v16a & 0xff, at[1] = v16a >> 8, at[2] = v16b & 0xff, at[3] = v16b >> 8;
    at[4] = v32 & 0xff, at[5] = (v32 >> 8) & 0xff, at[6] = (v32 >> 16) & 0xff, at[7] = v32 >> 24;
    return 8;
}

int main(int argc, char **argv)
{
    const int removing = argc == 3 && strcmp(argv[1], "--remove") == 0;
    if (argc != 2 + removing) {
        fprintf(stderr, "usage: zirah-printbox-usb-acl [--remove] /dev/bus/usb/BBB/DDD\n");
        return 2;
    }
    const char *path = argv[1 + removing];
    if ((strncmp(path, "/dev/bus/usb/", 13) != 0 && strncmp(path, "/dev/usb/lp", 11) != 0) || strstr(path, "..")) {
        fprintf(stderr, "zirah-printbox-usb-acl: not a USB device: %s\n", path);
        return 2;
    }
    const struct passwd *pw = getpwnam("zirah-printbox");
    if (!pw || pw->pw_uid == 0) {
        fprintf(stderr, "zirah-printbox-usb-acl: no account zirah-printbox\n");
        return 1;
    }
    const int fd = open(path, O_PATH | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) != 0 || !S_ISCHR(st.st_mode)) {
        fprintf(stderr, "zirah-printbox-usb-acl: not a device file: %s\n", path);
        return 1;
    }
    char proc[64];
    snprintf(proc, sizeof proc, "/proc/self/fd/%d", fd);

    struct entry e[MAX_ENTRIES];
    int n = 0;
    unsigned char raw[4 + 8 * MAX_ENTRIES];
    const ssize_t len = getxattr(proc, "system.posix_acl_access", raw, sizeof raw);
    if (len >= 4 && (len - 4) % 8 == 0 && raw[0] == ACL_VERSION && raw[1] == 0 && raw[2] == 0 && raw[3] == 0) {
        for (ssize_t at = 4; at < len && n < MAX_ENTRIES; at += 8, ++n) {
            e[n].tag = (uint16_t)(raw[at] | raw[at + 1] << 8);
            e[n].perm = (uint16_t)(raw[at + 2] | raw[at + 3] << 8);
            e[n].id = (uint32_t)raw[at + 4] | (uint32_t)raw[at + 5] << 8 | (uint32_t)raw[at + 6] << 16 | (uint32_t)raw[at + 7] << 24;
        }
    } else {
        /* none yet: the file's own mode as an access list */
        e[n++] = (struct entry){TAG_USER_OBJ, (uint16_t)((st.st_mode >> 6) & 7), UNDEFINED_ID};
        e[n++] = (struct entry){TAG_GROUP_OBJ, (uint16_t)((st.st_mode >> 3) & 7), UNDEFINED_ID};
        e[n++] = (struct entry){TAG_OTHER, (uint16_t)(st.st_mode & 7), UNDEFINED_ID};
    }
    int have = -1, mask = -1;
    for (int i = 0; i < n; ++i) {
        if (e[i].tag == TAG_USER && e[i].id == pw->pw_uid) have = i;
        if (e[i].tag == TAG_MASK) mask = i;
    }
    if (removing) {
        if (have < 0) return 0;   /* not the box's: nothing to take away */
        memmove(&e[have], &e[have + 1], (size_t)(n - have - 1) * sizeof e[0]);
        --n;
        if (mask > have) --mask;
        /* the mask again: what the named users and groups left and the owning group may
         * have; none left, no mask (the kernel then keeps the plain mode) */
        int named = 0;
        uint16_t m = 0;
        for (int i = 0; i < n; ++i) {
            if (e[i].tag == TAG_USER || e[i].tag == TAG_GROUP) named = 1;
            if (e[i].tag == TAG_USER || e[i].tag == TAG_GROUP || e[i].tag == TAG_GROUP_OBJ) m |= e[i].perm;
        }
        if (mask >= 0 && named) {
            e[mask].perm = m;
        } else if (mask >= 0) {
            memmove(&e[mask], &e[mask + 1], (size_t)(n - mask - 1) * sizeof e[0]);
            --n;
        }
    } else {
        if (have >= 0) e[have].perm |= 6;
        else if (n < MAX_ENTRIES - 1) e[n++] = (struct entry){TAG_USER, 6, pw->pw_uid};
        else return 1;
        /* the mask: everything named users and groups and the owning group may have */
        uint16_t m = 0;
        for (int i = 0; i < n; ++i)
            if (e[i].tag == TAG_USER || e[i].tag == TAG_GROUP || e[i].tag == TAG_GROUP_OBJ) m |= e[i].perm;
        if (mask >= 0) e[mask].perm |= m;
        else e[n++] = (struct entry){TAG_MASK, m, UNDEFINED_ID};
    }
    qsort(e, (size_t)n, sizeof e[0], by_tag_then_id);

    unsigned char out[4 + 8 * MAX_ENTRIES];
    size_t at = 0;
    out[at++] = ACL_VERSION, out[at++] = 0, out[at++] = 0, out[at++] = 0;
    for (int i = 0; i < n; ++i) at += (size_t)put(out + at, e[i].tag, e[i].perm, e[i].id);
    if (setxattr(proc, "system.posix_acl_access", out, at, 0) != 0) {
        fprintf(stderr, "zirah-printbox-usb-acl: %s: %s\n", path, strerror(errno));
        return 1;
    }
    return 0;
}
