#!/bin/sh
# Pictures of Screenshot's surfaces in every theme, light and dark, without a
# desktop: an offscreen 1440x900 screen, a made-up desktop picture standing in
# for the capture plugin (ZIRAH_SCREENSHOT_FAKE), and a scripted session
# (selftest.h). For checking against the Screenshot and ScreenshotEdit boards.
#
#   tests/snapshots.sh BUILD_DIR OUT_DIR [theme...]
#
# BUILD_DIR must be configured with -DZIRAH_SCREENSHOT_SELFTEST=ON (development only).
# Needs ffmpeg (for the made-up desktop) and dbus-run-session. Writes only
# under OUT_DIR (a home folder per theme for the settings files, and the PNGs).
set -eu
build=$1
out=$2
shift 2
themes=${*:-"Frosted Glass Gel Unix_Classic Gray_Classic Mono"}
app="$build/screenshot/zirah-screenshot"
mkdir -p "$out"

# The desktop: a wallpaper colour, a Files-like and a Notes-like window, a dock
desk="$out/desktop.png"
if [ ! -f "$desk" ]; then
    ffmpeg -loglevel error -y -f lavfi -i "color=c=0xE3EBF7:s=1440x900" -frames:v 1 -vf "\
drawbox=x=0:y=0:w=1440:h=34:color=0xF8FAFC:t=fill,\
drawbox=x=840:y=150:w=560:h=420:color=0xFFFFFF:t=fill,drawbox=x=840:y=150:w=560:h=38:color=0xF1F5F9:t=fill,\
drawbox=x=120:y=70:w=880:h=540:color=0xFFFFFF:t=fill,drawbox=x=120:y=70:w=880:h=38:color=0xF8FAFC:t=fill,\
drawbox=x=120:y=108:w=190:h=502:color=0xF1F5F9:t=fill,\
drawbox=x=360:y=170:w=64:h=52:color=0x3B82F6:t=fill,drawbox=x=520:y=170:w=64:h=52:color=0x60A5FA:t=fill,\
drawbox=x=680:y=170:w=64:h=52:color=0x93C5FD:t=fill,drawbox=x=840:y=170:w=64:h=52:color=0x3B82F6:t=fill,\
drawbox=x=360:y=290:w=64:h=52:color=0x3B82F6:t=fill,drawbox=x=520:y=290:w=64:h=52:color=0x16A34A:t=fill,\
drawbox=x=520:y=820:w=400:h=64:color=0xEEF2F7:t=fill" "$desk"
fi

cat > "$out/screen.json" <<EOF
{ "screens": [ { "name": "OFF-1", "x": 0, "y": 0, "width": 1440, "height": 900, "logicalDpi": 96, "logicalBaseDpi": 96, "dpr": 1 } ] }
EOF

views='[{"id":1,"name":"Files","title":"Home","x":120,"y":70,"w":880,"h":540,"output":"OFF-1"},{"id":2,"name":"Notes","title":"saturday.txt","x":840,"y":150,"w":560,"h":420,"output":"OFF-1"}]'
script="bar:area; sel:300,130,620,340; snap:area; \
mode:window; views:$views; hover:0; snap:window; \
mode:screen; hoverscreen; snap:screen; \
mode:colour; aim:420,250; pick; aim:540,320; pick; snap:colour; \
mode:text; snap:text; mode:record; snap:record; timer:5; mode:area; take; wait:500; snap:countdown; cancel; timer:0; \
bar:scrolling; sel:110,142,820,578; scroll; wait:900; snap:scrolling; cancel; \
whiteboard; thumb:$desk; wait:600; snap:thumbnail; cancel; \
pin:$desk; wait:900; snap:pin; quit"

for theme in $themes; do
    for dark in false true; do
        name=$(echo "$theme" | tr '_' ' ')
        tag="$theme"; [ "$dark" = true ] && tag="$theme-dark"
        home="$out/home-$tag"
        mkdir -p "$home/.config/zirah" "$home/run"
        chmod 700 "$home/run"
        printf '{ "theme": "%s", "dark": %s }\n' "$name" "$dark" > "$home/.config/zirah/shell.json"
        rm -f "$home/.config/zirah/screenshot.json"
        HOME="$home" XDG_CONFIG_HOME="$home/.config" XDG_RUNTIME_DIR="$home/run" \
        QT_QPA_PLATFORM="offscreen:configfile=$out/screen.json" \
        ZIRAH_SCREENSHOT_FAKE="$desk" ZIRAH_SCREENSHOT_SCRIPT="$script" \
        ZIRAH_SCREENSHOT_SNAPSHOTS="$out/$tag" \
            dbus-run-session -- "$app" --background 2>"$out/$tag.log" || echo "$tag: exit $?"
        echo "$tag: $(ls "$out/$tag" 2>/dev/null | wc -l) pictures"
    done
done
