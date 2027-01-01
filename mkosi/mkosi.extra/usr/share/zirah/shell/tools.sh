# Zirah's modern commands in the Terminal, for zsh (zirah.zsh) and bash
# (/usr/share/zirah/bash/zirah.bash): the colours they use and the "safe
# swaps". Only in shells you type in: scripts never read this file, so in a
# script ls, cat and tree are always the classic ones.
#
#   ls, ll, la  eza (ll: long, la: long with hidden files); GNU ls when its
#               output goes to a pipe or a file, or for an option eza reads
#               differently
#   tree        eza --tree, or the real tree in the same cases
#   cat         bat with colours, no decorations, no pager; GNU cat for a
#               pipe, a file, reading what you type, or its own options
#   grep, find, ps, df, du, top stay themselves; rg, fd, bat, duf, dust,
#   procs, btop and the others answer to their own names.
#
# Your own aliases and functions (Control Panel › Environment & Aliases, or
# later in ~/.zshrc) go over these. ZIRAH_TERMINAL_ICONS=on or off says
# whether file signs show; otherwise they do in Zirah Terminal and in other
# terminals on this computer, never over SSH.
case $- in *i*) ;; *) return 0 ;; esac

_zirah_conf=${XDG_CONFIG_HOME:-$HOME/.config}

# ---- colours: only the scheme's 16, so every scheme draws them its own way -----
# LS_COLORS for ls, completion, fd and tree (your ~/.dircolors if you have one)
if command -v dircolors >/dev/null 2>&1; then
    if [ -r "$HOME/.dircolors" ]; then eval "$(dircolors -b "$HOME/.dircolors")"
    else eval "$(dircolors -b /usr/share/zirah/shell/dircolors)"; fi
fi
# eza's (the same colours), unless you have a theme of your own
if [ -z "${EZA_CONFIG_DIR-}" ] && [ ! -e "$_zirah_conf/eza/theme.yml" ]; then
    export EZA_CONFIG_DIR=/usr/share/zirah/eza
fi
# bat, and cat and man through it: the theme made of the terminal's colours
# (your bat config's --theme, or BAT_THEME, goes over it)
: "${BAT_THEME:=ansi}"; export BAT_THEME
if command -v man >/dev/null 2>&1 && [ -z "${MANPAGER-}" ]; then
    export MANPAGER="sh -c 'col -bx | batcat --language=man --plain'" MANROFFOPT=-c
fi
# fzf: no background of its own (its usual one is black, which hides the
# light schemes' text), the line you're on in bold
if [ -z "${FZF_DEFAULT_OPTS-}" ] && [ -z "${FZF_DEFAULT_OPTS_FILE-}" ]; then
    export FZF_DEFAULT_OPTS='--color=16,fg:-1,bg:-1,fg+:-1:bold,bg+:-1,gutter:-1,hl:4,hl+:4:bold,query:-1,prompt:4,pointer:4,marker:2,spinner:6,info:7,header:6,border:7,separator:7,scrollbar:7,label:4'
fi
# fzf's lists: fd (hidden files too, never .git), with a look inside
: "${FZF_DEFAULT_COMMAND:=fd --type f --hidden --follow --exclude .git}"
: "${FZF_CTRL_T_COMMAND:=$FZF_DEFAULT_COMMAND}"
: "${FZF_ALT_C_COMMAND:=fd --type d --hidden --follow --exclude .git}"
# (set with if, not ${…:=…}: the } of fzf's {} would end the ${ early)
[ -n "${FZF_CTRL_T_OPTS-}" ] ||
    FZF_CTRL_T_OPTS="--preview 'batcat --color=always --style=numbers --line-range=:200 -- {} 2>/dev/null'"
[ -n "${FZF_ALT_C_OPTS-}" ] ||
    FZF_ALT_C_OPTS="--preview 'eza --tree --level=2 --color=always --icons=never -- {} 2>/dev/null'"
export FZF_DEFAULT_COMMAND FZF_CTRL_T_COMMAND FZF_ALT_C_COMMAND FZF_CTRL_T_OPTS FZF_ALT_C_OPTS
_fzf_compgen_path() { fd --hidden --follow --exclude .git . "$1"; }
_fzf_compgen_dir() { fd --type d --hidden --follow --exclude .git . "$1"; }
# tldr: the pages that come with Zirah, never fetched (see tldr below)
if [ -z "${TEALDEER_CONFIG_DIR-}" ] && [ ! -e "$_zirah_conf/tealdeer/config.toml" ]; then
    export TEALDEER_CONFIG_DIR=/usr/share/zirah/tldr
fi

# ---- file signs: Zirah File Icons, where the font is sure to be there ------------
# On: in Zirah Terminal (which is always on this computer: ssh doesn't pass
# TERM_PROGRAM on), or in another terminal on this computer's screen (foot…),
# with the font installed. Off: over SSH (the terminal is on another
# computer, which may not have the font: it would show boxes), on the text
# console, in a dumb terminal. ZIRAH_TERMINAL_ICONS=on|off decides instead.
_zirah_icons=
case ${ZIRAH_TERMINAL_ICONS-} in
    on|yes|1) _zirah_icons=--icons=auto ;;
    off|no|0) ;;
    *)
        if [ -e /usr/share/fonts/truetype/zirah/ZirahFileIcons.ttf ]; then
            if [ "${TERM_PROGRAM-}" = zirah-terminal ]; then
                _zirah_icons=--icons=auto
            elif [ -z "${SSH_CONNECTION-}${SSH_CLIENT-}${SSH_TTY-}" ] && [ -n "${WAYLAND_DISPLAY-}${DISPLAY-}" ]; then
                case ${TERM-} in linux|dumb|vt[0-9]*|"") ;; *) _zirah_icons=--icons=auto ;; esac
            fi
        fi ;;
esac
# eza's long listing: sizes by size, the group when it isn't yours, and dates
# by their age. eza can shade dates by age only in 24-bit colours (which
# don't follow the scheme), so each date carries its time (@@seconds@@, the
# same length on every line, so eza's columns stay even) and _zirah_ages
# colours it: the last 24 hours bold blue, the last six months blue, older
# ones in the text colour. (eza still shows the year for last year's dates.)
_zirah_eza_long=(--color-scale=size --color-scale-mode=fixed --smart-group --git)
_zirah_eza_time=$(printf '+@@%%s@@%%e %%b  %%Y\n@@%%s@@%%e %%b %%H:%%M')
_zirah_ages() {
    awk -v now="${EPOCHSECONDS:-$(date +%s)}" '{
        i = index($0, "@@")
        if (i == 0) { print; next }
        rest = substr($0, i + 2); j = index(rest, "@@")
        if (j == 0) { print; next }
        t = substr(rest, 1, j - 1) + 0; age = now - t
        c = (age >= -3600 && age < 86400) ? "1;34" : (age >= 0 && age < 15778476) ? "34" : "39"
        printf "%s\033[%sm%s\n", substr($0, 1, i - 1), c, substr(rest, j + 2)
    }'
}

# A note of these commands in the person's language (notes.txt: language,
# name, words; English when it has none), chosen as Zirah's apps choose theirs
_zirah_note() {
    local want l full code
    want=${LC_ALL:-${LANG:-}}
    case $want in ""|C|C.*|POSIX) want= ;; *) [ -n "${LANGUAGE-}" ] && want=$LANGUAGE ;; esac
    while [ -n "$want" ]; do
        l=${want%%:*}
        if [ "$l" = "$want" ]; then want=; else want=${want#*:}; fi
        full=${l%%.*}; full=${full%%@*}; code=${full%%_*}
        [ "$code" = en ] && break
        awk -F '\t' -v a="$full" -v b="$code" -v id="$1" '
            $2 == id && $1 == a { print $3; found = 1; exit }
            $2 == id && $1 == b { alt = $3 }
            END { if (!found && alt != "") print alt; exit (found || alt != "") ? 0 : 1 }
        ' /usr/share/zirah/shell/notes.txt 2>/dev/null && return 0
    done
    printf '%s\n' "$2"
}

# ---- the swaps ----------------------------------------------------------------------
# ls's options as eza reads them; anything else goes to GNU ls as it was typed
_zirah_ls() {
    local base=$1 a c rest long=0 all=0 sort= rev=0 ends=0 gnu=0
    shift
    local args; args=()
    if ! [ -t 1 ] || ! command -v eza >/dev/null 2>&1; then gnu=1; fi
    for a in $base "$@"; do
        [ $gnu = 1 ] && break
        if [ $ends = 1 ]; then args+=("$a"); continue; fi
        case $a in
            --) ends=1; args+=(--) ;;
            --all) all=2 ;;
            --almost-all) [ $all = 0 ] && all=1 ;;
            --directory) args+=(-d) ;;
            --recursive) args+=(-R) ;;
            --reverse) rev=1 ;;
            --classify) args+=(-F) ;;
            --inode) args+=(-i) ;;
            --group-directories-first) args+=(--group-directories-first) ;;
            --human-readable|--si|--color|--color=*|--colour|--colour=*) ;;
            --sort=name) sort= ;;
            --sort=size) sort=size ;;
            --sort=time) sort=time ;;
            --sort=extension) sort=ext ;;
            --sort=none) sort=none ;;
            --*) gnu=1 ;;
            -?*)
                rest=${a#-}
                while [ -n "$rest" ]; do
                    c=${rest%"${rest#?}"}; rest=${rest#?}
                    case $c in
                        l|o) long=1 ;;
                        n) long=1; args+=(-n) ;;
                        a) all=2 ;;
                        A) [ $all = 0 ] && all=1 ;;
                        1) args+=(-1) ;;
                        R) args+=(-R) ;;
                        d) args+=(-d) ;;
                        F) args+=(-F) ;;
                        i) args+=(-i) ;;
                        r) rev=1 ;;
                        h) ;;
                        t) sort=time ;;
                        S) sort=size ;;
                        X) sort=ext ;;
                        U) sort=none ;;
                        *) gnu=1 ;;
                    esac
                done ;;
            *) args+=("$a") ;;
        esac
    done
    if [ $gnu = 1 ]; then command ls --color=auto $base "$@"; return; fi
    local opts; opts=()
    [ $long = 1 ] && opts+=(-l "${_zirah_eza_long[@]}")
    [ $all = 1 ] && opts+=(-a)
    [ $all = 2 ] && opts+=(-a -a)
    # GNU's -t and -S put the newest and the biggest first; eza, the oldest and smallest
    case $sort in
        time) opts+=(--sort=modified); [ $rev = 1 ] || opts+=(-r) ;;
        size) opts+=(--sort=size); [ $rev = 1 ] || opts+=(-r) ;;
        ext) opts+=(--sort=extension); [ $rev = 1 ] && opts+=(-r) ;;
        none) opts+=(--sort=none) ;;
        *) [ $rev = 1 ] && opts+=(-r) ;;
    esac
    [ -n "$_zirah_icons" ] && opts+=("$_zirah_icons")
    if [ $long = 0 ] || [ -n "${NO_COLOR-}" ]; then
        eza "${opts[@]}" "${args[@]}"
        return
    fi
    # Through _zirah_ages, so eza is told what it would find on the terminal
    [ -n "$_zirah_icons" ] && opts+=(--icons=always)
    eza --color=always "--time-style=$_zirah_eza_time" "${opts[@]}" "${args[@]}" | _zirah_ages
    if [ -n "${ZSH_VERSION-}" ]; then return ${pipestatus[1]}; else return ${PIPESTATUS[0]}; fi
}
function ls { _zirah_ls "" "$@"; }
function ll { _zirah_ls -lh "$@"; }
function la { _zirah_ls -lAh "$@"; }

# tree's options as eza reads them (-a, -d, -L, -I); the others go to tree
function tree {
    local a lvl= want= gnu=0
    local args; args=()
    if ! [ -t 1 ] || ! command -v eza >/dev/null 2>&1; then gnu=1; fi
    for a in "$@"; do
        [ $gnu = 1 ] && break
        if [ -n "$want" ]; then
            case $want in L) args+=("--level=$a") ;; I) args+=(--ignore-glob "$a") ;; esac
            want=; continue
        fi
        case $a in
            -a) args+=(-a) ;;
            -d) args+=(--only-dirs) ;;
            -C|-n) ;;
            -L) want=L ;;
            -L[0-9]*) args+=("--level=${a#-L}") ;;
            -I) want=I ;;
            --gitignore) args+=(--git-ignore) ;;
            -?*) gnu=1 ;;
            *) args+=("$a") ;;
        esac
    done
    [ -n "$want" ] && gnu=1
    if [ $gnu = 1 ]; then command tree "$@"; return; fi
    local opts; opts=(--tree)
    [ -n "$_zirah_icons" ] && opts+=("$_zirah_icons")
    eza "${opts[@]}" "${args[@]}"
}

# cat: colours for the files you look at; the classic cat for everything else
function cat {
    local a style=plain
    local args; args=()
    if ! [ -t 1 ] || [ $# = 0 ] || ! command -v batcat >/dev/null 2>&1; then command cat "$@"; return; fi
    for a in "$@"; do
        case $a in
            -n|--number) style=numbers ;;
            -) args+=("$a") ;;
            -?*) command cat "$@"; return ;;
            *) args+=("$a") ;;
        esac
    done
    batcat --paging=never --style=$style -- "${args[@]}"
}

# ---- the others: each with the scheme's colours, under its own name -----------------
function duf { command duf -theme ansi "$@"; }
function procs {
    if [ -e "$_zirah_conf/procs/config.toml" ]; then command procs "$@"
    else command procs --load-config /usr/share/zirah/procs/config.toml "$@"; fi
}
# btop: its colours made of the terminal's, the first time (btop then keeps
# its settings, yours, in ~/.config/btop/btop.conf)
function btop {
    if [ ! -e "$_zirah_conf/btop/btop.conf" ]; then
        mkdir -p "$_zirah_conf/btop" && command cat /usr/share/zirah/btop/btop.conf > "$_zirah_conf/btop/btop.conf"
    fi
    command btop "$@"
}
# tldr reads the pages that come with Zirah and never fetches any: they're
# kept up to date with Zirah's updates
function tldr {
    if [ "${TEALDEER_CONFIG_DIR-}" = /usr/share/zirah/tldr ]; then
        case " $* " in
            *" -u "*|*" --update "*)
                _zirah_note tldr-update "tldr: its pages come with Zirah's updates, so there's nothing to fetch." >&2
                return 0 ;;
        esac
        if [ ! -d /usr/share/zirah/tldr/cache/tldr-pages ]; then
            _zirah_note tldr-none "tldr: this Zirah has no pages for tldr yet. Try the command's --help, or man." >&2
            return 1
        fi
        # tealdeer finds its pages old (they're as old as this Zirah) and
        # offers to fetch new ones: those lines are left out (its messages go
        # through sed, the page straight to the terminal, so it keeps its
        # colours; zsh would also copy it into the pipe with MULTIOS on)
        [ -n "${ZSH_VERSION-}" ] && setopt local_options no_multios
        { command tldr "$@" 2>&1 1>&3 3>&- | awk '
            index($0, "The cache hasn\047t been updated for") { next }
            index($0, "You should probably run `tldr --update` soon") { sub(/.*soon\./, ""); printf "%s", $0; next }
            { sub(/Try updating with `tldr --update`, or submit/, "Submit"); print }' >&2; } 3>&1
        if [ -n "${ZSH_VERSION-}" ]; then return ${pipestatus[1]}; else return ${PIPESTATUS[0]}; fi
    fi
    command tldr "$@"
}
