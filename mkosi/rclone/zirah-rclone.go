// Zirah's rclone: the upstream program (cmd.Main) with only the backends and
// commands cloud drives in Files use (src/clouds). Copied over rclone's own
// rclone.go by mkosi/rclone/mkosi.build.chroot before building.
package main

import (
	// Services: Google Drive, OneDrive, Dropbox, WebDAV (Nextcloud,
	// ownCloud and others), iCloud Drive (experimental), and the two Zirah
	// builds on: local (kept folders) and union (kept folders shown inside
	// the drive)
	_ "github.com/rclone/rclone/backend/drive"
	_ "github.com/rclone/rclone/backend/dropbox"
	_ "github.com/rclone/rclone/backend/iclouddrive"
	_ "github.com/rclone/rclone/backend/local"
	_ "github.com/rclone/rclone/backend/onedrive"
	_ "github.com/rclone/rclone/backend/union"
	_ "github.com/rclone/rclone/backend/webdav"

	"github.com/rclone/rclone/cmd"
	// rcd (zirah-clouds talks to it over a private socket), mount (and its
	// mount/mount call), bisync (kept folders), config (sign-ins, the
	// encrypted settings), and a few for checks by hand
	_ "github.com/rclone/rclone/cmd/about"
	_ "github.com/rclone/rclone/cmd/bisync"
	_ "github.com/rclone/rclone/cmd/config"
	_ "github.com/rclone/rclone/cmd/link"
	_ "github.com/rclone/rclone/cmd/listremotes"
	_ "github.com/rclone/rclone/cmd/lsjson"
	_ "github.com/rclone/rclone/cmd/mount"
	_ "github.com/rclone/rclone/cmd/rc"
	_ "github.com/rclone/rclone/cmd/rcd"
	_ "github.com/rclone/rclone/cmd/version"
)

func main() {
	cmd.Main()
}
