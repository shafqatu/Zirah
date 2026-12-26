// zirah-growfs: grows a mounted file system to the size of the block device
// under it, in place of systemd-growfs in systemd-growfs-root.service (its
// drop-in, systemd-growfs-root.service.d/zirah.conf). At every start it grows
// "Your files" when they are smaller than their place, as after Disks grew the
// partition but its file-system step failed ("Restart: it grows the rest at
// start-up").
//
// systemd-growfs (Debian 13's systemd 257) first resizes the encryption under
// the file system, with crypt_resize(). libcryptsetup refuses that ("Operation
// not permitted") whenever the volume key is in the kernel's keyring, as LUKS2
// keeps it, and the program asking didn't put it there: it would need the key
// again. So systemd-growfs logged "crypt_resize() of /dev/vda9 failed" at every
// start. That step is never needed at start-up: the data partition's LUKS2
// segment is "dynamic", so systemd-cryptsetup opens it at its partition's full
// size at each start (later systemd skips the step when the device is already
// that size, systemd issue 30270). This program does only the file-system
// step, with the same calls (ext4, btrfs and XFS: Install Zirah's "Choose my
// own" makes all three), and only when the file system is smaller than its
// device.
//
//   zirah-growfs MOUNTPOINT     exit 0: grown, or nothing to do; 1: it couldn't
#include <fcntl.h>
#include <linux/btrfs.h>
#include <linux/fs.h>
#include <linux/magic.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/vfs.h>
#include <unistd.h>

#include <cerrno>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace {

// Not in the kernel's public headers (ext4's own, and xfsprogs' libxfs)
#ifndef EXT4_IOC_RESIZE_FS
#define EXT4_IOC_RESIZE_FS _IOW('f', 16, __u64)
#endif
#ifndef XFS_SUPER_MAGIC
#define XFS_SUPER_MAGIC 0x58465342
#endif
struct XfsGeometry
{
    uint32_t blocksize, rtextsize, agblocks, agcount, logblocks, sectsize, inodesize, imaxpct;
    uint64_t datablocks, rtblocks, rtextents, logstart;
    unsigned char uuid[16];
    uint32_t sunit, swidth;
    int32_t version;
    uint32_t flags, logsectsize, rtsectsize, dirblocksize, logsunit;
};
struct XfsGrowData
{
    uint64_t newblocks;
    uint32_t imaxpct;
};
#define ZIRAH_XFS_IOC_FSGEOMETRY _IOR('X', 124, XfsGeometry)
#define ZIRAH_XFS_IOC_FSGROWFSDATA _IOW('X', 110, XfsGrowData)

// The kernel's own smallest sizes for growing (as systemd-growfs checks them)
constexpr uint64_t kMiB = 1024 * 1024;
constexpr uint64_t kExt4Min = 32 * kMiB, kBtrfsMin = 256 * kMiB, kXfsMin = 300 * kMiB;

int fail(const char *what, const char *where, int err)
{
    std::fprintf(stderr, "zirah-growfs: %s %s: %s\n", what, where, std::strerror(err));
    return 1;
}

std::string bytes(uint64_t n)
{
    char b[32];
    if (n >= (1ull << 30)) std::snprintf(b, sizeof b, "%.1f GiB", double(n) / double(1ull << 30));
    else std::snprintf(b, sizeof b, "%" PRIu64 " MiB", n / kMiB);
    return b;
}

// A block device's size in bytes (0: couldn't)
uint64_t deviceSize(const std::string &path)
{
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    uint64_t size = 0;
    if (ioctl(fd, BLKGETSIZE64, &size) != 0) size = 0;
    close(fd);
    return size;
}

// ext4's block count, from its superblock on the device (statfs leaves out
// its own overhead, so it can't tell): 0 if it isn't readable or not ext4
uint64_t ext4Blocks(const std::string &path)
{
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    unsigned char sb[1024];
    const bool read = pread(fd, sb, sizeof sb, 1024) == ssize_t(sizeof sb);
    close(fd);
    auto le16 = [&](size_t o) { return uint32_t(sb[o]) | uint32_t(sb[o + 1]) << 8; };
    auto le32 = [&](size_t o) { return le16(o) | le16(o + 2) << 16; };
    if (!read || le16(0x38) != 0xEF53) return 0;
    uint64_t blocks = le32(0x04);
    if (le32(0x60) & 0x80) blocks |= uint64_t(le32(0x150)) << 32;   // INCOMPAT_64BIT: the high half
    return blocks;
}

}   // namespace

int main(int argc, char **argv)
{
    if (argc != 2) {
        std::fprintf(stderr, "usage: zirah-growfs MOUNTPOINT\n");
        return 2;
    }
    const char *where = argv[1];
    const int fd = open(where, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return fail("can't open", where, errno);
    struct statfs fs{};
    struct stat st{};
    if (fstatfs(fd, &fs) != 0) return fail("can't read the file system of", where, errno);
    if (fstat(fd, &st) != 0) return fail("can't read", where, errno);

    if (fs.f_type == EXT4_SUPER_MAGIC) {
        const std::string dev = "/dev/block/" + std::to_string(major(st.st_dev)) + ":" + std::to_string(minor(st.st_dev));
        const uint64_t size = deviceSize(dev), have = ext4Blocks(dev), bs = uint64_t(fs.f_bsize);
        if (!size || !have || !bs) return fail("can't read the sizes of", where, errno ? errno : EIO);
        uint64_t want = size / bs;
        if (want <= have) return 0;
        if (size < kExt4Min) return fail("too small to grow:", where, ERANGE);
        if (ioctl(fd, EXT4_IOC_RESIZE_FS, &want) != 0) return fail("couldn't grow", where, errno);
        // The kernel may keep a little less (a last block group too small for its own metadata)
        if (const uint64_t now = ext4Blocks(dev); now > have)
            std::printf("Grew %s from %s to %s.\n", where, bytes(have * bs).c_str(), bytes(now * bs).c_str());
    } else if (fs.f_type == BTRFS_SUPER_MAGIC) {
        // One device (Zirah makes no other kind), its path and its size in the file system
        btrfs_ioctl_fs_info_args info{};
        if (ioctl(fd, BTRFS_IOC_FS_INFO, &info) != 0) return fail("can't read the file system of", where, errno);
        if (info.num_devices != 1) return 0;
        btrfs_ioctl_dev_info_args dev{};
        dev.devid = info.max_id;
        if (ioctl(fd, BTRFS_IOC_DEV_INFO, &dev) != 0) return fail("can't read the device of", where, errno);
        const uint64_t size = deviceSize(reinterpret_cast<const char *>(dev.path)), bs = uint64_t(fs.f_bsize);
        if (!size || !bs) return fail("can't read the size of", reinterpret_cast<const char *>(dev.path), errno ? errno : EIO);
        const uint64_t want = size - size % bs;
        if (want <= dev.total_bytes) return 0;
        if (size < kBtrfsMin) return fail("too small to grow:", where, ERANGE);
        btrfs_ioctl_vol_args args{};
        std::snprintf(args.name, sizeof args.name, "%" PRIu64 ":%" PRIu64, uint64_t(dev.devid), want);
        if (ioctl(fd, BTRFS_IOC_RESIZE, &args) != 0) return fail("couldn't grow", where, errno);
        std::printf("Grew %s from %s to %s.\n", where, bytes(dev.total_bytes).c_str(), bytes(want).c_str());
    } else if (fs.f_type == XFS_SUPER_MAGIC) {
        const std::string dev = "/dev/block/" + std::to_string(major(st.st_dev)) + ":" + std::to_string(minor(st.st_dev));
        XfsGeometry geo{};
        if (ioctl(fd, ZIRAH_XFS_IOC_FSGEOMETRY, &geo) != 0) return fail("can't read the file system of", where, errno);
        const uint64_t size = deviceSize(dev);
        if (!size || !geo.blocksize) return fail("can't read the size of", where, errno ? errno : EIO);
        XfsGrowData grow{size / geo.blocksize, geo.imaxpct};
        if (grow.newblocks <= geo.datablocks) return 0;
        if (size < kXfsMin) return fail("too small to grow:", where, ERANGE);
        if (ioctl(fd, ZIRAH_XFS_IOC_FSGROWFSDATA, &grow) != 0) return fail("couldn't grow", where, errno);
        // As with ext4, a last allocation group too small to be one is left out
        XfsGeometry now{};
        if (ioctl(fd, ZIRAH_XFS_IOC_FSGEOMETRY, &now) == 0 && now.datablocks > geo.datablocks)
            std::printf("Grew %s from %s to %s.\n", where, bytes(geo.datablocks * geo.blocksize).c_str(),
                        bytes(now.datablocks * geo.blocksize).c_str());
    } else {
        return 0;   // a kind of file system this doesn’t grow: nothing to do
    }
    close(fd);
    return 0;
}
