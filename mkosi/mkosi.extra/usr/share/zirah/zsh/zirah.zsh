# Zirah's zsh defaults: history, completion, keys, colours, the prompt, and
# suggestions and highlighting as you type. ~/.zshrc loads this file; put
# your own settings after that line.
[[ -o interactive ]] || return 0

# ---- history ----------------------------------------------------------------
HISTFILE=${HISTFILE:-$HOME/.zsh_history}
HISTSIZE=50000
SAVEHIST=50000
setopt EXTENDED_HISTORY INC_APPEND_HISTORY SHARE_HISTORY HIST_IGNORE_DUPS \
       HIST_IGNORE_SPACE HIST_REDUCE_BLANKS HIST_VERIFY

# ---- comfort ----------------------------------------------------------------
setopt AUTO_CD AUTO_PUSHD PUSHD_IGNORE_DUPS INTERACTIVE_COMMENTS NO_BEEP PROMPT_SUBST
WORDCHARS=${WORDCHARS//[\/=]}

# ---- completion -------------------------------------------------------------
_zirah_cache=${XDG_CACHE_HOME:-$HOME/.cache}/zsh
[[ -d $_zirah_cache ]] || mkdir -p -m 700 $_zirah_cache
autoload -Uz compinit && compinit -d $_zirah_cache/zcompdump-$ZSH_VERSION
zstyle ':completion:*' menu select
zstyle ':completion:*' matcher-list 'm:{a-zA-Z}={A-Za-z}' 'r:|[._-]=* r:|=*'
zstyle ':completion:*' group-name ''
zstyle ':completion:*:descriptions' format '%F{blue}%d%f'
zstyle ':completion:*' use-cache on
zstyle ':completion:*' cache-path $_zirah_cache

# ---- keys: emacs style, plus Home, End, Delete and Ctrl+arrows ----------------
bindkey -e
bindkey '^[[H' beginning-of-line  '^[OH' beginning-of-line
bindkey '^[[F' end-of-line        '^[OF' end-of-line
bindkey '^[[3~' delete-char
bindkey '^[[1;5C' forward-word    '^[[1;5D' backward-word
autoload -Uz up-line-or-beginning-search down-line-or-beginning-search
zle -N up-line-or-beginning-search
zle -N down-line-or-beginning-search
bindkey '^[[A' up-line-or-beginning-search    '^[OA' up-line-or-beginning-search
bindkey '^[[B' down-line-or-beginning-search  '^[OB' down-line-or-beginning-search

# ---- colours, and the modern commands --------------------------------------------
# /usr/share/zirah/shell/tools.sh (bash reads it too): LS_COLORS and the
# colours of eza, bat, fzf and the others, made of the scheme's 16; ls, ll,
# la and tree through eza and cat through bat, where that's safe. root keeps
# the classic commands, as in bash.
if [[ -r /usr/share/zirah/shell/tools.sh ]] && (( EUID != 0 )); then
    zmodload -F zsh/datetime p:EPOCHSECONDS 2>/dev/null
    source /usr/share/zirah/shell/tools.sh
else
    (( $+commands[dircolors] )) && eval "$(dircolors -b)"
    alias ls='ls --color=auto' ll='ls -lh' la='ls -lAh'
fi
zstyle ':completion:*' list-colors ${(s.:.)LS_COLORS}
alias grep='grep --color=auto' diff='diff --color=auto' ip='ip -color=auto'
# fzf's keys: Ctrl+R your history, Ctrl+T files, Alt+C folders, ** then Tab;
# and zoxide's z (z proj: the folder you go to most that matches) and zi
# (written at the image build from fzf --zsh and zoxide init zsh)
[[ -r /usr/share/zirah/zsh/fzf.zsh ]] && source /usr/share/zirah/zsh/fzf.zsh
[[ -r /usr/share/zirah/zsh/zoxide.zsh ]] && source /usr/share/zirah/zsh/zoxide.zsh

# ---- the prompt -------------------------------------------------------------------
# Line 1: who and where (and the git branch, + for staged, * for changed files)
# Line 2: ❯ to type after, green, or red when the last command failed.
autoload -Uz vcs_info add-zsh-hook
zstyle ':vcs_info:*' enable git
zstyle ':vcs_info:git:*' check-for-changes true
zstyle ':vcs_info:git:*' stagedstr '%F{green}+%f'
zstyle ':vcs_info:git:*' unstagedstr '%F{yellow}*%f'
zstyle ':vcs_info:git:*' formats ' %F{magenta}⎇ %b%f%c%u'
zstyle ':vcs_info:git:*' actionformats ' %F{magenta}⎇ %b%f %F{red}%a%f%c%u'

# Zirah's own git, also when a Linux box answers git: the prompt asks it each
# time. A box can write in a project, so nothing a repository's own settings
# name is started from here: no hooks, no file watcher, and no marks for
# changes where they name a filter (git would run it to compare files).
zstyle ':vcs_info:git:*:-all-' command /usr/bin/git
_zirah_vcs() {
    local -x GIT_OPTIONAL_LOCKS=0 GIT_CONFIG_COUNT=2 GIT_CONFIG_KEY_0=core.fsmonitor GIT_CONFIG_VALUE_0=false \
             GIT_CONFIG_KEY_1=core.hooksPath GIT_CONFIG_VALUE_1=/dev/null
    local marks=true
    if [[ -d $_zirah_box_links && -n $(/usr/bin/git config --local --includes --name-only --get-regexp '^filter\.' 2>/dev/null) ]]; then marks=false; fi
    zstyle ':vcs_info:git:*' check-for-changes $marks
    vcs_info
}

# The box a folder uses (Terminal's button, or: box use NAME), after the path
_zirah_box_links=$HOME/.local/share/zirah/box-commands
_zirah_box_folders=${XDG_CONFIG_HOME:-$HOME/.config}/zirah/lockers/box-folders
_zirah_box_tag=
_zirah_box_here() {
    emulate -L zsh
    _zirah_box_tag=
    [[ -s $_zirah_box_folders ]] || return 0
    local letter hue box folder best= here=${PWD:A}
    while IFS=$'\t' read -r letter hue box folder; do
        [[ $here == "$folder" || $here == "$folder"/* ]] && (( $#folder > $#best )) || continue
        best=$folder
        _zirah_box_tag=" %K{$hue}%F{#ffffff}%B ${letter//\%/%%} %b%f%k %F{cyan}${box//\%/%%}%f"
    done < $_zirah_box_folders
    return 0
}

_zirah_first_prompt=1
_zirah_precmd() {
    _zirah_vcs
    _zirah_box_here
    # A blank line between one command's output and the next prompt
    (( _zirah_first_prompt )) && _zirah_first_prompt=0 || print
}
add-zsh-hook precmd _zirah_precmd

if [[ -n $SSH_CONNECTION ]]; then _zirah_who='%F{cyan}%n@%m%f'; else _zirah_who='%F{cyan}%n%f'; fi
(( EUID == 0 )) && _zirah_who='%F{red}%n%f'
PROMPT='${_zirah_who} %B%F{blue}%~%f%b${_zirah_box_tag}${vcs_info_msg_0_}'$'\n''%(?.%F{green}.%F{red})❯%f '
RPROMPT=''

# ---- the terminal's title and folder ------------------------------------------------
# Zirah Terminal names its tabs from these and opens new tabs in the same folder.
_zirah_osc7() {
    emulate -L zsh
    local LC_ALL=C url= c i
    for (( i = 1; i <= ${#PWD}; i++ )); do
        c=${PWD[i]}
        if [[ $c == [a-zA-Z0-9/._~-] ]]; then url+=$c; else url+=$(printf '%%%02X' "'$c"); fi
    done
    printf '\e]7;file://%s%s\e\\' "${HOST}" "$url"
}
_zirah_title_idle() { print -Pn '\e]0;%n@%m: %~\a'; _zirah_osc7 }
_zirah_title_busy() { print -rn -- $'\e]0;'"${1[1,80]//[[:cntrl:]]/}"$'\a' }
case $TERM in
    xterm*|foot*|alacritty*|kitty*|tmux*|screen*)
        add-zsh-hook precmd _zirah_title_idle
        add-zsh-hook preexec _zirah_title_busy ;;
esac

# ---- command blocks: where each prompt, command and output starts and ends ----------
# Zirah Terminal marks each command with these (OSC 133, as kitty, WezTerm and
# Ghostty read them): a ✓ or ✗ beside it, how long it took, its output to copy,
# and Ctrl+Shift+Up/Down from one command to the next. The command itself goes
# with the "ran" mark, percent-encoded.
if [[ $TERM_PROGRAM == zirah-terminal ]]; then
    _zirah_mark_done() { local st=$?; print -n "\e]133;D;$st\a"; return $st }
    _zirah_mark_ran() {
        emulate -L zsh
        setopt extendedglob
        local LC_ALL=C
        print -rn -- $'\e]133;C;cmdline_url='"${${1[1,4000]}//(#m)[^a-zA-Z0-9\/._~-]/%${(l:2::0:)$(( [##16] #MATCH ))}}"$'\a'
    }
    add-zsh-hook preexec _zirah_mark_ran
    PROMPT=$'%{\e]133;A\a%}'"$PROMPT"$'%{\e]133;B\a%}'
fi

# ---- yours, from Control Panel › Environment & Aliases ------------------------------
# No folder twice in the search path, however often this file is read.
typeset -U path PATH
# (in the path even before the folder is there, so a Terminal already open
# finds a command as soon as it's put in it)
path=($HOME/.local/bin $path)
[[ -r ${XDG_CONFIG_HOME:-$HOME/.config}/zirah/environment.zsh ]] && source ${XDG_CONFIG_HOME:-$HOME/.config}/zirah/environment.zsh
[[ -r ${XDG_CONFIG_HOME:-$HOME/.config}/zirah/aliases.zsh ]] && source ${XDG_CONFIG_HOME:-$HOME/.config}/zirah/aliases.zsh

# ---- commands from your Linux boxes (Lockers) -----------------------------------------
# What Zirah doesn't have itself, and a box does: a link for each, last in the
# search path, so Tab, scripts and "which" find them too. The link asks which
# box if two have it, and lets the box see this project while it runs.
if [[ -x /usr/libexec/zirah/zirah-box-commands ]]; then
    path+=($_zirah_box_links)
    # Not there either: installed a moment ago, or one a box can get
    command_not_found_handler() { exec /usr/libexec/zirah/zirah-box-commands cmd "$@" }
    # The first time, and after an update: what the boxes have
    if [[ ! -d $_zirah_box_links && -d $HOME/.local/share/containers/storage ]]; then
        ( /usr/libexec/zirah/zirah-box-commands index >/dev/null 2>&1 </dev/null & )
    fi
    # A program built in a box may need newer parts than Zirah has: when one
    # named by its path ends at once, see if that's why, and offer the box
    _zirah_ran=()
    _zirah_note_run() {
        emulate -L zsh
        _zirah_ran=()
        local -a words=(${(z)1})
        [[ ${words[1]} == */* ]] || return 0
        # With variables, patterns or pipes the words here aren't what it got
        if [[ $1 == *[\$\*\?\|\&\;\<\>\(\)\{\}\[\`]* ]]; then _zirah_ran=(--tell ${(Q)words[1]}); else _zirah_ran=("${(@Q)words}"); fi
    }
    _zirah_missed() {
        local st=$?
        if (( $#_zirah_ran && (st == 1 || st == 127) )); then
            /usr/libexec/zirah/zirah-box-commands missed "${_zirah_ran[@]}"
        fi
        _zirah_ran=()
    }
    add-zsh-hook preexec _zirah_note_run
    precmd_functions=(_zirah_missed $precmd_functions)
    # New commands since the last prompt
    zmodload -F zsh/stat b:zstat 2>/dev/null
    _zirah_box_links_time=
    _zirah_box_rehash() {
        local -a t
        zstat -A t +mtime -- $_zirah_box_links 2>/dev/null
        [[ $t[1] == $_zirah_box_links_time ]] || { _zirah_box_links_time=$t[1]; rehash }
    }
    add-zsh-hook precmd _zirah_box_rehash
    # Tab after "box"
    _zirah_box_words() {
        local -a found
        local tool=/usr/libexec/zirah/zirah-box-commands
        if (( CURRENT == 2 )); then
            found=(${(f)"$($tool words)"}); compadd -J boxes -X 'Your boxes' -a found
            found=(use see help); compadd -J words -a found
        elif [[ $words[2] == use ]]; then
            found=(${(f)"$($tool words)"} usual); compadd -a found
        elif [[ $words[2] == see ]]; then
            _files -/
        elif (( CURRENT == 3 )); then
            found=(${(f)"$($tool words $words[2])"}); compadd -a found
        else
            words=("${(@)words[3,-1]}"); (( CURRENT -= 2 )); _normal
        fi
    }
    compdef _zirah_box_words box
fi

# ---- suggestions and highlighting (from Debian's packages) ----------------------------
if [[ -r /usr/share/zsh-autosuggestions/zsh-autosuggestions.zsh ]]; then
    ZSH_AUTOSUGGEST_STRATEGY=(history completion)
    ZSH_AUTOSUGGEST_HIGHLIGHT_STYLE='fg=8'
    source /usr/share/zsh-autosuggestions/zsh-autosuggestions.zsh
fi
# Highlighting goes last, so it sees every widget defined above
if [[ -r /usr/share/zsh-syntax-highlighting/zsh-syntax-highlighting.zsh ]]; then
    source /usr/share/zsh-syntax-highlighting/zsh-syntax-highlighting.zsh
fi
unset _zirah_cache

# The "done" mark goes first of the prompt's hooks: it needs the command's own
# exit status, before any hook runs a command of its own
(( $+functions[_zirah_mark_done] )) && precmd_functions=(_zirah_mark_done ${precmd_functions:#_zirah_mark_done})
