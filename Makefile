# Zirah's commands in one place: "make" lists them with what each does.
# Each one runs a script in scripts/ (its header says more); make prints the
# command it runs, so the scripts can be used on their own too.
# Works with the make macOS comes with (GNU Make 3.81).

.DEFAULT_GOAL := help
SHELL := /bin/bash
comma := ,
VM := ferrix-build
VMSH = limactl shell --workdir $(CURDIR) $(VM) --

# Settings, after the command: make image ARCH=x86-64. Only the command line
# sets them, never the shell's environment (a shell often has ARCH or VERSION
# set for something else).
SETTINGS := ARCH PROFILE VERSION TARGET APP NAME DISK CHANNEL PORT JOBS BY FORCE ADDONS TEST COPY HOW UPDATE_URL PROJECT_URL ALL SECS ENGINE ARCHES YES STATUS
D_ARCH := arm64
D_TARGET = $(ARCH)$(if $(PROFILE),-$(subst $(comma),-,$(PROFILE)))
D_CHANNEL := stable
D_PORT := 8431
D_JOBS := 2
D_SECS := 120
D_ENGINE := driver
D_BY := $(USER)
$(foreach v,$(SETTINGS),$(if $(filter command line,$(origin $(v))),,$(eval $(v) := $(D_$(v)))))

# A real PC's images are x86-64 unless ARCH= says otherwise
PC_ARCH = $(if $(filter command line,$(origin ARCH)),$(ARCH),x86-64)
# Release builds: sealed, with the firmware, unless PROFILE= says otherwise
REL_PROFILE = $(if $(PROFILE),$(PROFILE),sealed$(comma)hardware)
# Update folders belong to sealed builds: TARGET=arm64 means arm64-sealed
SEALED_TARGET = $(if $(findstring sealed,$(TARGET)),$(TARGET),$(TARGET)-sealed)
# TARGET only when given (scripts/usb.sh has its own default)
GIVEN_TARGET = $(if $(filter command line,$(origin TARGET)),$(TARGET))
KEYS_TEST = $(if $(TEST),--test)
BUILD = ZIRAH_BUILD_BY='$(BY)' $(if $(FORCE),ZIRAH_BUILD_FORCE=1 )$(if $(ADDONS),ZIRAH_ADDONS='$(ADDONS)' )scripts/build.sh
RELEASE_ENV = $(if $(UPDATE_URL),ZIRAH_UPDATE_URL='$(UPDATE_URL)' )$(if $(PROJECT_URL),ZIRAH_PROJECT_URL='$(PROJECT_URL)' )
# $(call need,SETTING,example): stop and show an example when a setting is missing
need = @$(if $($(1)),:,echo "This needs $(1)=…, for example: $(2)" >&2; exit 2)

##: Zirah: make COMMAND [SETTING=value …], for example make compile APP=notes
##: Trying a change: make compile APP=…, then make push APP=… into the machine make run started
##: (no image needed), or make image and make run for everything.

##@ Start here
help: ## Show this list (plain "make" does too)
	@awk -v c="$$([ -t 1 ] && echo 1)" ' \
	  BEGIN { FS = ":[^#]*## " } \
	  /^##: / { printf "%s\n", substr($$0, 5); next } \
	  /^##@ / { printf "\n%s%s%s\n", (c ? "\033[1m" : ""), substr($$0, 5), (c ? "\033[0m" : ""); next } \
	  /^##\| / { printf "  %-20s %s\n", "", substr($$0, 5); next } \
	  /^##- / { printf "  %s\n", substr($$0, 5); next } \
	  /^[a-z0-9-]+:.*## / { printf "  %s%-20s%s %s\n", (c ? "\033[36m" : ""), $$1, (c ? "\033[0m" : ""), $$2 } \
	' $(MAKEFILE_LIST)

doctor: ## Is this Mac and the build VM ready: tools, the VM, its swap, free space
	@scripts/dev.sh doctor

status: ## What's in out/, whether each image is out of date, and what's running now
	@scripts/dev.sh status

##@ Quick checks without an image: minutes instead of a 10-minute image build
apps: ## List the program folders APP= takes
	@cd src && /bin/ls -d */CMakeLists.txt | sed 's,/CMakeLists.txt,,' | column -c 100

compile: ## Compile Zirah's programs in the build VM (APP=notes: one; APP="notes files": several)
##| Builds in the VM's /var/tmp/ferrix-dev, 2 at a time (JOBS=), not while an image builds
	@ZIRAH_JOBS=$(JOBS) scripts/dev.sh compile $(APP)

tests: ## Build and run the test programs, offscreen (APP=clocks: one)
##| Passwords' tests build apart, in /var/tmp/ferrix-dev-hooks: their test keyring never goes in an image
	@ZIRAH_JOBS=$(JOBS) scripts/dev.sh tests $(APP)

check-commands: ## Every app's commands have a visible place (APP=notes: one; ALL=1: apps without a list fail too)
##| Opens the compiled apps off screen in the build VM (make compile first): every key and
##| button is a command of the app's list, every command is in one of its menus
	@scripts/check-commands.py $(if $(ALL),--all) $(APP)

tests-intel: ## The test programs again as Intel programs, before a release (APP="keyring windows": some)
##| Under emulation in the build VM, after make image-pc. The first time about an hour, then about 8 minutes
	@scripts/intel-tests.sh $(APP)

asan-check: ## The memory checker's run: tests, and every program opened and closed (before a release)
##| Builds with AddressSanitizer + UBSan in the VM's /var/tmp/ferrix-dev-asan (never in an image);
##| programs start offscreen with no network and are asked to quit after 4 s. About 90 minutes the first time
	@$(VMSH) env ZIRAH_JOBS=$(JOBS) scripts/asan-check.sh $(if $(TEST),$(TEST),all) < /dev/null

fuzz: ## Fuzz tests of the parsers that read outside input (src/fuzz), with the memory checker
##| SECS= per target (120), NAME="nearby-http cast-media": some; ENGINE=libfuzzer (clang) finds far more
	@$(VMSH) env ZIRAH_FUZZ_ENGINE=$(ENGINE) scripts/fuzz.sh $(SECS) $(NAME) < /dev/null

lint: ## Check the QML with qmllint
	@scripts/lint.sh

check: lint compile tests ## All three: what to run before an image build

clean-dev: ## Delete the quick-check build folders in the VM (asks first)
	@scripts/dev.sh clean

##@ Images: one build at a time; a development image is skipped when nothing changed (FORCE=1 builds anyway)
image: ## Development image for QEMU on this Mac → out/arm64
##| ARCH=x86-64: the PC one (emulated, about an hour); PROFILE= adds profiles
	$(BUILD) $(ARCH) $(PROFILE) $(VERSION)

image-pc: ## x86-64 image for a real PC's USB stick, with its firmware → out/x86-64-hardware
	$(BUILD) $(PC_ARCH) hardware

image-sealed: ## Sealed system with updates → out/arm64-sealed (VERSION=0.1.1; ADDONS="nvidia vm")
	$(BUILD) $(ARCH) sealed $(VERSION)

image-stick: ## Install stick for real PCs: sealed, with firmware → out/x86-64-sealed-hardware (VERSION=)
	$(BUILD) $(PC_ARCH) sealed,hardware $(VERSION)

iso: ## A sealed build's .iso: a USB stick, a DVD and a VM's disc at once (TARGET=arm64-sealed VERSION=)
##| out/TARGET/zirah_VERSION_<arch>.iso from out/TARGET/zirah_VERSION.raw (scripts/iso-pack.py, in the build VM)
	@scripts/dev.sh iso "$(or $(TARGET),$(ARCH)-sealed)" "$(VERSION)"

image-release: ## Release build, signed with the release keys (make keys-mount first)
##| VERSION=1.0.0 UPDATE_URL=https://… PROJECT_URL=https://…; ARCH=arm64 for the ARM one
	$(RELEASE_ENV)$(BUILD) $(PC_ARCH) $(REL_PROFILE) $(VERSION) --release

image-release-test: ## The same with TEST RELEASE keys, to try updates in QEMU (keys-mount TEST=1 first)
	$(RELEASE_ENV)$(BUILD) $(PC_ARCH) $(REL_PROFILE) $(VERSION) --release-test

addon: ## A system add-on for a sealed version (NAME=nvidia VERSION=0.21.0)
##| TARGET=x86-64 or arm64 (their sealed builds), a whole sealed target, or arm64-dev
	$(call need,NAME,make addon NAME=nvidia VERSION=0.21.0)
	$(call need,VERSION,make addon NAME=nvidia VERSION=0.21.0)
	ZIRAH_BUILD_BY='$(BY)' scripts/build-addon.sh $(TARGET) $(NAME) $(VERSION)

addons: ## Every add-on for a sealed version: built when its inputs changed since the last release, else carried over (VERSION=0.9.9; ALL=1 builds all)
##| TARGET=x86-64-sealed-hardware-release or another whole sealed target; CHANNEL=beta; then into that channel
	$(call need,VERSION,make addons VERSION=0.9.9 TARGET=x86-64-sealed-hardware-release CHANNEL=beta)
	ZIRAH_BUILD_BY='$(BY)' scripts/release-addons.sh $(SEALED_TARGET) $(VERSION) $(CHANNEL) $(if $(ALL),--all)

branding: ## Render branding/*.svg into the PNGs the image uses (then commit them)
	scripts/branding.sh

dictionary-addons: ## Make Dictionary's language add-ons again from the table in scripts/dictionary-addons.py
	python3 scripts/dictionary-addons.py

code-signing-roots: ## Windows' own lists of the roots it trusts for signed programs, for Windows apps (then review and commit)
	scripts/code-signing-roots.sh

anticheat-list: ## "Will it play?": AreWeAntiCheatYet's list at its pinned commit into src/games/data (REFRESH=1: find its newest first)
	@/usr/bin/python3 -I scripts/anticheat-list.py $(if $(REFRESH),--refresh,)

##@ Packages Zirah builds itself, kept in out/prebuilt for image builds (ARCH=arm64 or x86-64)
pkg-mupdf: ## Lean MuPDF for Zirah Reader's books (again before each release)
	ZIRAH_BUILD_BY='$(BY)' scripts/build-mupdf.sh $(ARCH)

pkg-obexd: ## obexd for Zirah Phone, without Evolution's libraries (again before each release)
	ZIRAH_BUILD_BY='$(BY)' scripts/build-obexd.sh $(ARCH)

pkg-cage: ## cage for the sign-in screen, with screen off (again before each release)
	ZIRAH_BUILD_BY='$(BY)' scripts/build-cage.sh $(ARCH)

pkg-aac: ## AAC music for AirPods and other earbuds (again when Debian's PipeWire moves on)
	ZIRAH_BUILD_BY='$(BY)' scripts/build-aac.sh $(ARCH)

pkg-places: ## The offline places list for Weather and Clocks, from GeoNames
	ZIRAH_BUILD_BY='$(BY)' scripts/build-places.sh

pkg-tldr: ## tldr's pages for the Terminal, from tldr-pages (pinned release)
	ZIRAH_BUILD_BY='$(BY)' scripts/build-tldr.sh

pkg-rclone: ## rclone, behind cloud drives in Files
	ZIRAH_BUILD_BY='$(BY)' scripts/build-rclone.sh $(ARCH)

pkg-deltachat: ## Delta Chat's core, the engine behind Zirah Chat (x86-64 is emulated: an hour or two)
	ZIRAH_BUILD_BY='$(BY)' scripts/build-deltachat.sh $(ARCH)

pkg-rosenpass: ## Rosenpass, post-quantum keys for WireGuard VPNs
	ZIRAH_BUILD_BY='$(BY)' scripts/build-rosenpass.sh $(ARCH)

pkg-xwayland: ## xwayland-satellite, for X11 apps in Linux boxes (x86-64 is emulated: overnight)
	ZIRAH_BUILD_BY='$(BY)' scripts/build-xwayland-satellite.sh $(ARCH)

pkg-windows: ## The Windows apps runtime (STAGE=prepare, build, package, status or log; hours the first time)
	$(call need,STAGE,make pkg-windows ARCH=arm64 STAGE=build)
	ZIRAH_BUILD_BY='$(BY)' scripts/build-wine.sh $(ARCH) $(STAGE)

check-pipewire: ## After a PipeWire update: is Zirah's Strict config still Debian's plus its two changes?
	$(VMSH) scripts/check-pipewire-strict.sh

##@ Try an image in QEMU on this Mac
run: ## Boot the newest image of out/arm64 in a window (TARGET=x86-64-hardware or another folder)
	scripts/run.sh $(TARGET) --gui

run-console: ## The same, with this terminal as its text console (Ctrl-A then X quits)
	scripts/run.sh $(TARGET)

run-usb: ## Boot it as a USB stick, the way a real PC sees it
	scripts/run.sh $(TARGET) --usb --gui

push: ## Compile apps and put them into the machine make run is running, no new image (APP=notes)
##| Development arm64 images only; an app that's open keeps its old copy until reopened
	$(call need,APP,make push APP=notes)
	@ZIRAH_JOBS=$(JOBS) scripts/push.py $(TARGET) $(APP)

##@ USB stick
usb-list: ## List the external disks
	scripts/usb.sh

usb: ## Write an image to a stick, ERASING it (DISK=disk4; TARGET= if not x86-64-hardware)
##| It shows what's on the disk and asks you to type its name first
	$(call need,DISK,make usb-list shows them; then make usb DISK=disk4)
	scripts/usb.sh $(DISK) $(GIVEN_TARGET)

##@ The build VM (Lima, ferrix-build)
vm-create: ## Make the build VM (once)
	scripts/vm.sh create

vm-start: ## Start it, and turn its swap file back on
	scripts/vm.sh start
	@$(VMSH) sudo bash -c '[ -f /var/swapfile ] && [ -z "$$(swapon --noheadings --show=NAME)" ] && swapon /var/swapfile && echo "Swap on" || true'

vm-stop: ## Stop it (asks first while an image build runs in it)
	@if [ -f out/.build.lock/owner ]; then printf 'An image build is running (%s). Stop the VM anyway? [y/N] ' "$$(cut -d' ' -f2- out/.build.lock/owner)"; read a; case "$$a" in y|Y|yes) ;; *) echo "Left running."; exit 0 ;; esac; fi; \
	echo "scripts/vm.sh stop"; scripts/vm.sh stop

vm-shell: ## A shell inside it, in this folder
	scripts/vm.sh shell

vm-status: ## Is it running
	scripts/vm.sh status

vm-slots: ## Put build/vm/zirah-slot.sh (the compile slots) into the VM, when no compile holds one
	scripts/vm.sh slots

space: ## Free space on the Mac and in the VM, and what takes it
	@scripts/dev.sh space

vm-trim: ## Give space freed inside the VM back to the Mac
	$(VMSH) sudo fstrim -v /

vm-delete: ## Delete the build VM and everything in it (asks you to type its name)
	@printf 'This deletes the build VM %s with its caches and build folders. Type its name to go on: ' $(VM); read a; \
	if [ "$$a" = $(VM) ]; then scripts/vm.sh delete; else echo "Kept."; fi

##@ Updates and releases
updates-publish: ## Put a sealed development version on its update channel (VERSION=0.1.1; CHANNEL=beta)
	$(call need,VERSION,make updates-publish VERSION=0.1.1)
	$(VMSH) sudo $(CURDIR)/scripts/update-set.sh publish $(SEALED_TARGET) $(VERSION) $(CHANNEL)

updates-withdraw: ## Take it off the channel again
	$(call need,VERSION,make updates-withdraw VERSION=0.1.1)
	$(VMSH) sudo $(CURDIR)/scripts/update-set.sh withdraw $(SEALED_TARGET) $(VERSION) $(CHANNEL)

keys-create: ## Make the release keys in their encrypted disk image; asks for the passphrase itself
##| TEST=1 with any keys- command: the TEST RELEASE key image instead
	scripts/release-keys.sh create $(KEYS_TEST)

keys-mount: ## Open the key image, read-only, for a release build or publishing
	scripts/release-keys.sh mount $(KEYS_TEST)

keys-unmount: ## Close it again
	scripts/release-keys.sh unmount $(KEYS_TEST)

keys-status: ## Is it open, and the keys' fingerprints
	scripts/release-keys.sh status $(KEYS_TEST)

keys-export: ## Write the keys' public parts to keys/release again
	scripts/release-keys.sh export $(KEYS_TEST)

keys-backup: ## How to copy the key image to a USB stick (COPY=path checks a copy)
	scripts/release-keys.sh backup $(COPY) $(KEYS_TEST)

publish-add: ## Add a release build's updates to out/publish and sign them (TARGET=x86-64 VERSION=1.0.0)
	$(call need,VERSION,make publish-add TARGET=x86-64 VERSION=1.0.0)
	scripts/publish.sh add $(TARGET) $(VERSION) $(CHANNEL)

publish-withdraw: ## Take a version off a channel in out/publish (ARCH= VERSION=)
	$(call need,VERSION,make publish-withdraw ARCH=x86-64 VERSION=1.0.0)
	scripts/publish.sh withdraw $(ARCH) $(VERSION) $(CHANNEL)

publish-check: ## Check every signature and checksum in out/publish (no keys needed)
	scripts/publish.sh check

publish-serve: ## Serve out/publish on http://127.0.0.1:8431 for QEMU (PORT=)
	scripts/publish.sh serve $(PORT)

publish-how: ## How to upload out/publish (HOW=github: the exact gh commands)
	scripts/publish.sh how $(HOW)

release: ## Every step of a release in order, stopping only when a check fails (VERSION=0.9.9)
##| Run it again after a stop: it goes on from there. TEST=1: development keys, nothing leaves the Mac;
##| YES=1: your OK to publish once every test passed (else it asks); ARCHES="arm64"; STATUS=1: what's done
	$(call need,VERSION,make release VERSION=0.9.9)
	$(RELEASE_ENV)scripts/release.sh $(VERSION)$(if $(TEST), --test)$(if $(YES), --yes-publish)$(if $(ARCHES), --arches '$(ARCHES)')$(if $(STATUS), --status)

##@ Staying in step with Debian
debian-check: ## What Debian has fixed that the released Zirah doesn't have yet, security first
##| Also newer Wine, rclone and others set by hand; VERSION=0.9.3: a release build before you publish it
	@python3 scripts/debian-check.py $(VERSION)

debian-check-daily: ## The same every morning on this Mac: a notification only when it matters
	@python3 scripts/debian-check.py --daily-on

debian-check-off: ## Stop the morning check
	@python3 scripts/debian-check.py --off

##@ Zirah USB Maker (usb-maker/)
usb-maker: ## Build the Mac app, a .dmg and a zipped .app, into usb-maker/dist
	cd usb-maker && scripts/build-macos.sh

usb-maker-test: ## Its tests (none touch a real disk)
	cd usb-maker && scripts/test.sh

##@ Zirah Remote, the app (remote-app/)
remote-app: ## Build the Mac app, a .dmg and a zipped .app, into remote-app/dist
	cd remote-app && scripts/build-macos.sh

remote-app-test: ## Its tests: the whole line in one process, and the OpenSSL 3.5 built into it
	cd remote-app && cargo test --release

##@ The website (website/, published by .github/workflows/website.yml)
site: ## Build it into out/site with the newest release from GitHub, and serve it on http://127.0.0.1:8000
	python3 website/build.py
	python3 -m http.server -b 127.0.0.1 8000 -d out/site

site-offline: ## The same without asking GitHub: the page then says no release is out yet
	python3 website/build.py --offline
	python3 -m http.server -b 127.0.0.1 8000 -d out/site

##@ Settings, after the command
##- ARCH=arm64|x86-64     which kind of computer (arm64; image-pc, image-stick, image-release: x86-64)
##- PROFILE=a,b           image profiles: hardware, sealed, kernel-backports
##- VERSION=0.1.1         a sealed version (sealed builds take mkosi/mkosi.version without one)
##- TARGET=x86-64-hardware  a folder of out/, for run, usb, addon, publish-add (ARCH, then PROFILE)
##- APP=notes             program folders for compile and tests (make apps lists them)
##- FORCE=1               build the image even though nothing changed
##- ADDONS="nvidia vm"    sealed builds also build these system add-ons
##- JOBS=2                compile jobs; keep 2 while other sessions use the VM
##- BY=name               who builds, shown to anyone waiting (your login name)
##- CHANNEL=beta (stable)  NAME=  DISK=  PORT=  TEST=1  COPY=  HOW=github  UPDATE_URL=  PROJECT_URL=

.PHONY: help doctor status apps compile tests check-commands tests-intel lint check clean-dev image image-pc image-sealed anticheat-list \
	image-stick image-release image-release-test addon addons branding dictionary-addons code-signing-roots pkg-mupdf \
	pkg-obexd pkg-cage pkg-aac pkg-places pkg-tldr pkg-rclone pkg-deltachat pkg-rosenpass pkg-xwayland pkg-windows check-pipewire run run-console \
	run-usb push usb-list usb vm-create vm-start vm-stop vm-shell vm-status space vm-trim vm-delete \
	updates-publish updates-withdraw keys-create keys-mount keys-unmount keys-status keys-export \
	keys-backup publish-add publish-withdraw publish-check publish-serve publish-how release vm-slots debian-check \
	debian-check-daily debian-check-off usb-maker \
	usb-maker-test remote-app remote-app-test site site-offline
