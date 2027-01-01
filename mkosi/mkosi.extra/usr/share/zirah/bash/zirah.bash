# Zirah's modern commands in bash, as in zsh: /etc/bash.bashrc reads this
# file (only in a shell you type in; never in scripts). The colours of eza,
# bat, fzf and the others, made of the terminal's 16; ls, ll, la and tree
# through eza and cat through bat where that's safe (tools.sh says where);
# fzf's keys (Ctrl+R, Ctrl+T, Alt+C, ** then Tab) and zoxide's z and zi.
# root keeps the classic commands.
case $- in *i*) ;; *) return 0 ;; esac
[ "${EUID:-$(id -u)}" = 0 ] && return 0

. /usr/share/zirah/shell/tools.sh
[ -r /usr/share/zirah/bash/fzf.bash ] && . /usr/share/zirah/bash/fzf.bash
[ -r /usr/share/zirah/bash/zoxide.bash ] && . /usr/share/zirah/bash/zoxide.bash

# Debian's ~/.bashrc, read after this file, sets ls back to GNU ls and
# LS_COLORS to GNU's colours. At the first prompt, put Zirah's back, unless
# you changed them there (or have a ~/.dircolors).
_zirah_ls_colors=$LS_COLORS
_zirah_after_bashrc() {
    [ "$(alias ls 2>/dev/null)" = "alias ls='ls --color=auto'" ] && unalias ls
    if [ ! -r "$HOME/.dircolors" ] && [ "$LS_COLORS" != "$_zirah_ls_colors" ] \
       && [ "$(LS_COLORS= dircolors -b | sed -n "s/^LS_COLORS='\(.*\)';\$/\1/p")" = "$LS_COLORS" ]; then
        LS_COLORS=$_zirah_ls_colors
    fi
    local keep=() c
    for c in "${PROMPT_COMMAND[@]}"; do [ "$c" = _zirah_after_bashrc ] || keep+=("$c"); done
    PROMPT_COMMAND=("${keep[@]}")
    unset -f _zirah_after_bashrc
}
PROMPT_COMMAND=(_zirah_after_bashrc "${PROMPT_COMMAND[@]}")
