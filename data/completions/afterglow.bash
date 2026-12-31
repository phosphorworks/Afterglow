# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Bash completion for afterglow. Script IDs and their commands come from the
# running Afterglow, through the aglow that afterglow runs (aglow run
# --complete). The words of the generic ctl commands come from afterglow ctl
# completion. It works best with the bash-completion package, which
# completes the commands of -e, ssh, ctl ... -- CMD and mux new -- CMD, and
# the hosts of mux --ssh. afterglow run,
# transfer, dnd, icat, media and clipboard complete as aglow does: bash-completion
# loads the completion of aglow when it is first needed. Without
# bash-completion, source aglow.bash as well.

_afterglow_ctl_commands="ls run wait send-text paste get-text split move-pane detach-tab attach-tab move-tab zoom new-tab new-window focus close set-title
set-tab-title set-window-title resize send-key scroll signal notify scripts open-directory projects profiles save-project open-project action
watch overlay screenshot colors set-colors set-font-size set-opacity redaction pane-headers set-profile set-user-var signal-program rename-session window"
# The generic commands of the suite's clients (PhosphorIpcCli). They take no
# --session.
_afterglow_ctl_generic="call list schema subscribe batch help"
# Key names that ctl send-key takes, of many more.
_afterglow_keys="enter escape tab backspace space up down left right home end page_up page_down insert delete f1 f2 f3
f4 f5 f6 f7 f8 f9 f10 f11 f12 ctrl+c ctrl+d ctrl+l ctrl+z"
# The keybind actions that ctl action runs (afterglow/src/config/Keybinds.cpp).
_afterglow_actions="swap_left swap_right swap_up swap_down rotate_panes_clockwise rotate_panes_counterclockwise
pane_overview use_package_shaders move_pane_to_tab move_pane_to_window detach_tab detach_tab_background save_project switch_project
rename_session detach_session switch_session end_script_key_mode cancel_overlay split_right split_down split_left split_up split_auto rename_pane close_pane close_other_panes new_window
new_tab close_tab close_other_tabs close_tabs_left close_tabs_right open_file_manager rename_tab choose_tab_color rename_window move_tab_left move_tab_right goto_tab_1 goto_tab_2 goto_tab_3 goto_tab_4 goto_tab_5
goto_tab_6 goto_tab_7 goto_tab_8 goto_tab_9 close_window toggle_fullscreen toggle_redaction toggle_redaction_bar next_tab previous_tab last_tab show_hints
show_last_output show_first_output_on_screen show_last_visited_output copy_mode copy copy_html paste select_all clear_screen clear_scrollback save_scrollback reset notify_on_finish monitor_activity monitor_silence toggle_read_only focus_left focus_right focus_up
focus_down equalize_splits toggle_pane_zoom toggle_pane_headers toggle_sync_input resize_left resize_right resize_up resize_down font_bigger font_smaller
font_reset font_bigger_all font_smaller_all font_reset_all scroll_page_up scroll_page_down scroll_top scroll_bottom jump_prompt_up jump_prompt_down search
command_palette show_menu show_tab_menu reload_config open_config open_settings open_profile new_window_with_profile switch_profile new_profile edit_profile
remove_profile choose_theme choose_color_scheme whats_new manage_packages show_urls_open show_urls_copy unicode_input"

# Completes the command line from words[$1] on as a command of its own.
_afterglow_offset()
{
    if declare -F _comp_command_offset >/dev/null; then
        _comp_command_offset "$1"
    elif declare -F _command_offset >/dev/null; then
        # The older helper counts COMP_WORDS, which splits words at = and :.
        local i=0 j word
        for ((j = 0; j < $1; j++)); do
            word=${words[j]}
            while [[ $word && i -lt ${#COMP_WORDS[@]} && $word == *"${COMP_WORDS[i]}"* ]]; do
                word=${word#*"${COMP_WORDS[i++]}"}
            done
        done
        _command_offset "$i"
    fi
}

# The aglow that afterglow runs, in $aglow: the one in the directory of its
# executable, with symbolic links resolved. aglow starts faster than
# afterglow, which loads Qt. The completion of aglow uses it for afterglow
# run.
_afterglow_aglow()
{
    aglow=$self
    [[ $aglow == */* ]] || aglow=$(type -P -- "$aglow")
    [[ $aglow ]] && aglow=$(readlink -f -- "$aglow") && [[ $aglow ]] || return 1
    aglow=${aglow%/*}/aglow
}

# File names, or with -d directory names.
_afterglow_files()
{
    if declare -F _comp_compgen_filedir >/dev/null; then
        _comp_compgen_filedir "$@"
    elif declare -F _filedir >/dev/null; then
        _filedir "$@"
    else
        compopt -o filenames 2>/dev/null
        mapfile -t COMPREPLY < <(compgen "${1:--f}" -- "$cur")
    fi
}

# The words of the arguments that start with $cur. The words come from
# afterglow and are matched as text: compgen -W would expand them.
_afterglow_matching()
{
    local word
    for word; do
        [[ $word == "$cur"* ]] && COMPREPLY+=("$word")
    done
}

# The options in $@ that are not on the command line yet. An argument
# "a|b|c" is a group of options that exclude each other.
_afterglow_unused()
{
    local group option given j
    for group; do
        given=""
        for option in ${group//|/ }; do
            for ((j = start; j < cword; j++)); do
                # --title=x gives --title as well.
                [[ ${words[j]%%=*} == "$option" ]] && given=1
            done
        done
        [[ $given ]] || _afterglow_matching ${group//|/ }
    done
}

# The names of the profiles: the files profiles/NAME.json beside the config
# file $1, by default beside $XDG_CONFIG_HOME/phosphor-works/afterglow/config.json
# (~/.config when XDG_CONFIG_HOME is not set).
# A link to a file counts, and a name that no profile can have does not. With
# $2, for the name that follows the command, a name that starts with - does
# not either: it follows --.
_afterglow_profiles()
{
    local dir=${XDG_CONFIG_HOME:-$HOME/.config}/phosphor-works/afterglow file name
    if [[ $1 == */* ]]; then
        dir=${1%/*}
    elif [[ $1 ]]; then
        dir=.
    fi
    [[ $dir == "~" || $dir == "~/"* ]] && dir=$HOME${dir#"~"}
    for file in "$dir"/profiles/*.json; do
        [[ -f $file ]] || continue
        name=${file##*/}
        name=${name%.json}
        [[ $name =~ ^[A-Za-z0-9_-]{1,64}$ ]] || continue
        [[ $2 && $name == -* ]] && continue
        _afterglow_matching "$name"
    done
}

# The value of the option $1 on the command line before the cursor, as
# --option VALUE or --option=VALUE.
_afterglow_value()
{
    local j
    for ((j = start; j < cword; j++)); do
        if [[ ${words[j]} == "$1" ]]; then
            ((j + 1 < cword)) && REPLY=${words[j + 1]}
        elif [[ ${words[j]} == "$1"=* ]]; then
            REPLY=${words[j]#*=}
        fi
    done
}

# Completes a generic command. afterglow knows its options, and asks the
# running Afterglow for the targets, functions and values. It gets the line
# from ctl on, and the part of the word that readline replaces.
_afterglow_ctl_candidates()
{
    local line=${COMP_LINE:0:COMP_POINT} kind value
    line="ctl ${line#*[[:blank:]]ctl[[:blank:]]}"
    while IFS=$'\t' read -r kind value _; do
        case $kind in
        files)
            [[ $cur == --socket=* ]] && cur=${cur#*=}
            _afterglow_files
            return
            ;;
        part) compopt -o nospace ;;
        esac
        # Quoted for the shell already.
        COMPREPLY+=("$value")
    done < <("$self" ctl completion --candidates bash -- "$line" "$replaced" 2>/dev/null)
}

_afterglow_ctl()
{
    # --session NAME comes before the command. afterglow mux ls lists the
    # names, but no completion asks it, so
    # none is offered. With the cursor on the word --session itself, that
    # word is the one being completed.
    # In a pane of a session, the commands act on it as with --session.
    # --socket PATH comes there too, in place of --session.
    local first=2 session=${AFTERGLOW_SESSION:+1} sessionGiven=""
    if [[ ${words[2]} == --session ]] && ((cword > 2)); then
        ((cword == 3)) && return
        first=4 session=1 sessionGiven=1
    elif [[ ${words[2]} == --socket ]] && ((cword > 2)); then
        if ((cword == 3)); then
            _afterglow_files
            return
        fi
        first=4
    fi
    local command=${words[first]} start=$((first + 1)) i j positional=0 first_pos="" text=""
    if ((cword == first)); then
        if [[ $cur == -* ]]; then
            # The usage only comes first: after --session NAME or --socket
            # PATH a command follows.
            ((first == 2)) && _afterglow_matching -h --help --session --socket
        else
            # shellcheck disable=SC2086 # the list splits into its words
            _afterglow_matching $_afterglow_ctl_commands
            # shellcheck disable=SC2086 # the list splits into its words
            [[ $sessionGiven ]] || _afterglow_matching $_afterglow_ctl_generic
        fi
        return
    fi
    if [[ " $_afterglow_ctl_generic " == *" $command "* ]]; then
        # They take no --session.
        [[ $sessionGiven ]] || _afterglow_ctl_candidates
        return
    fi
    for ((i = start; i < cword; i++)); do
        case ${words[i]} in
        --)
            case $command in
            split | new-tab | new-window | overlay) _afterglow_offset $((i + 1)) ;;
            esac
            # Text follows, or the command takes nothing after it.
            return
            ;;
        --pane | --cwd | --layout | --direction | --cells | --pages | --prompt | --env | --var | --stdin-text | --size | \
            --timeout | --tail | --until | --pattern | --quiet-ms | --wait-text | --profile | --swap | --to | --index)
            ((i++))
            ;;
        --capture | --title | --footer | -w | --width | -h | --height | --max-width | --max-height | --position)
            # The options of overlay. Elsewhere they are no option of ctl,
            # and -w and -h are words, as -x.png is.
            if [[ $command == overlay ]]; then
                ((i++))
            elif [[ ${words[i]} == -[wh] ]]; then
                ((positional == 0)) && first_pos=${words[i]}
                ((positional++))
                text=1
            fi
            ;;
        # A lone - is a word for every command: the standard output of
        # screenshot, text for send-text.
        - | [!-]* | '')
            ((positional == 0)) && first_pos=${words[i]}
            ((positional++))
            text=1
            ;;
        -[!-]*)
            # -x.png is a word too, except where overlay takes -n, -w and -h.
            if [[ $command != overlay ]]; then
                ((positional == 0)) && first_pos=${words[i]}
                ((positional++))
                text=1
            fi
            ;;
        -*) ;;
        esac
    done
    case $prev in
    --pane | --layout | --cells | --pages | --prompt | --env | --var | --size | --timeout | --tail | --pattern | \
        --quiet-ms | --wait-text | --swap | --to | --index) return ;;
    --profile)
        _afterglow_profiles
        return
        ;;
    --until)
        _afterglow_matching finished text quiet closed
        return
        ;;
    --stdin-text)
        _afterglow_matching screen scrollback selection last-output first-output-on-screen last-visited-output
        return
        ;;
    --direction)
        _afterglow_matching left right up down
        return
        ;;
    --cwd)
        _afterglow_files -d
        return
        ;;
    esac
    if [[ $command == overlay ]]; then
        case $prev in
        --title | --footer | -w | --width | -h | --height | --max-width | --max-height) return ;;
        --capture)
            _afterglow_matching stdout file none
            return
            ;;
        --position)
            _afterglow_matching center top bottom left right top-left top-right bottom-left bottom-right
            return
            ;;
        esac
    fi
    local pane=--pane
    case $command in
    ls | watch | scripts | projects | profiles | open-directory | open-project | new-window) pane="" ;;
    esac
    if [[ $cur != -* ]]; then
        case $command:$positional in
        open-directory:0)
            _afterglow_files -d
            return
            ;;
        screenshot:0)
            _afterglow_files
            return
            ;;
        redaction:0)
            _afterglow_matching on off toggle reset status bar add remove clear
            return
            ;;
        redaction:1)
            [[ $first_pos == bar ]] && _afterglow_matching on off toggle
            return
            ;;
        pane-headers:0)
            _afterglow_matching on off toggle reset status
            return
            ;;
        zoom:0)
            _afterglow_matching on off toggle status
            return
            ;;
        move-pane:1)
            _afterglow_given --swap || _afterglow_matching left right up down swap new-tab new-window
            return
            ;;
        detach-tab:0)
            _afterglow_matching new-window background
            return
            ;;
        signal:0)
            _afterglow_matching 0 1 2 3 4 5 6 7
            return
            ;;
        set-profile:0)
            # --none takes no profile name.
            _afterglow_given --none || _afterglow_profiles "" positional
            return
            ;;
        signal-program:0)
            _afterglow_matching INT TERM HUP KILL QUIT USR1 USR2 STOP CONT TSTP WINCH
            return
            ;;
        send-key:*)
            # shellcheck disable=SC2086 # the list splits into its words
            _afterglow_matching $_afterglow_keys
            return
            ;;
        action:0)
            # shellcheck disable=SC2086 # the list splits into its words
            _afterglow_matching $_afterglow_actions
            local aglow
            if [[ script: == "$cur"* || $cur == script:* ]] && _afterglow_aglow && [[ -x $aglow ]]; then
                # One connection: ID<TAB>COMMAND<TAB>SUMMARY lines.
                local id name
                while IFS=$'\t' read -r id name _; do
                    [[ $id && $name ]] && _afterglow_matching "script:$id.$name"
                done < <("$aglow" run --complete --all 2>/dev/null)
                # Readline replaces only the part of the word after its last colon.
                if declare -F _comp_ltrim_colon_completions >/dev/null; then
                    _comp_ltrim_colon_completions "$cur"
                elif declare -F __ltrim_colon_completions >/dev/null; then
                    __ltrim_colon_completions "$cur"
                elif [[ $cur == *:* && $COMP_WORDBREAKS == *:* ]]; then
                    local colon=${cur%"${cur##*:}"}
                    COMPREPLY=("${COMPREPLY[@]#"$colon"}")
                fi
            fi
            return
            ;;
        esac
    fi
    case $command in
    ls) _afterglow_unused --json ;;
    run) _afterglow_unused $pane --timeout --tail --json ;;
    wait) _afterglow_unused $pane --until --pattern --quiet-ms --timeout --tail --json ;;
    send-text | paste)
        # --stdin takes no text, and the text takes no --stdin.
        if _afterglow_given --stdin; then
            _afterglow_unused $pane --wait-text --timeout --tail --json
        elif [[ $text ]] || _afterglow_given --raw; then
            _afterglow_unused $pane --raw --wait-text --timeout --tail --json
        else
            _afterglow_unused $pane --raw --stdin --wait-text --timeout --tail --json
        fi
        ;;
    send-key) _afterglow_unused $pane --wait-text --timeout --tail --json ;;
    get-text)
        _afterglow_unused $pane "--screen|--scrollback|--selection|--last-output|--first-output-on-screen|--last-visited-output" \
            --ansi --cursor --wrap-markers
        ;;
    screenshot) _afterglow_unused $pane "--tab|--window" --redact ;;
    split)
        # --env and --var can come again. A pane of a mux session takes
        # only --env: its daemon starts the program.
        if [[ $session ]]; then
            _afterglow_unused $pane "--left|--right|--up|--down|--auto"
            _afterglow_matching --env
        else
            _afterglow_unused $pane "--left|--right|--up|--down|--auto" --hold --no-focus --stdin-text --stdin-ansi
            _afterglow_matching --env --var
        fi
        ;;
    focus) _afterglow_unused $pane --direction ;;
    colors) _afterglow_unused $pane --json ;;
    # --all sets every pane: no --pane with it.
    set-colors) _afterglow_unused "${pane:+$pane|}--all" --reset ;;
    set-font-size) _afterglow_unused $pane --all ;;
    # --reset takes no opacity.
    set-opacity) if ((positional)); then _afterglow_unused $pane; else _afterglow_unused $pane --reset; fi ;;
    move-pane) if ((positional)); then _afterglow_unused $pane; else _afterglow_unused $pane --swap; fi ;;
    attach-tab) _afterglow_unused $pane --to --index ;;
    zoom) _afterglow_unused $pane --json ;;
    redaction | pane-headers) _afterglow_unused $pane --json ;;
    # --none takes no profile name.
    set-profile) if ((positional)); then _afterglow_unused $pane; else _afterglow_unused $pane --none; fi ;;
    window) _afterglow_unused $pane "--fullscreen|--maximized|--normal" --size ;;
    resize) _afterglow_unused $pane --direction --cells ;;
    scroll)
        # LINES or one of the options.
        if ((positional)); then
            _afterglow_unused $pane
        else
            _afterglow_unused $pane "--pages|--prompt|--top|--bottom"
        fi
        ;;
    new-tab)
        if [[ $session ]]; then
            _afterglow_unused $pane --cwd
            _afterglow_matching --env
        else
            _afterglow_unused $pane --cwd --hold --no-focus --stdin-text --stdin-ansi
            _afterglow_matching --env --var
        fi
        ;;
    new-window)
        _afterglow_unused --cwd --profile --hold
        _afterglow_matching --env --var
        ;;
    overlay) _afterglow_unused $pane --capture --cwd --title --footer "-n|--no-stdin" "-w|--width" "-h|--height" --max-width --max-height --position "--border|--no-border" \
        --stdin-text --stdin-ansi ;;
    open-directory) _afterglow_unused --layout ;;
    save-project) _afterglow_unused $pane --overwrite ;;
    open-project) _afterglow_unused --new "--into-session|--no-session" ;;
    watch) _afterglow_unused --text-changes ;;
    scripts) _afterglow_unused --clear-strikes ;;
    projects | profiles) ;;
    *) _afterglow_unused $pane ;;
    esac
}

# The ssh destinations that bash-completion knows, when it is loaded.
_afterglow_hosts()
{
    if declare -F _comp_compgen_known_hosts >/dev/null; then
        _comp_compgen_known_hosts -- "$cur"
    elif declare -F _known_hosts_real >/dev/null; then
        _known_hosts_real -- "$cur"
    fi
}

# afterglow mux COMMAND ...: the commands, their options, the hosts of
# --ssh, the directory of new --cwd, and after new -- the program and its
# arguments.
_afterglow_mux()
{
    if ((cword == 2)); then
        if [[ $cur == -* ]]; then
            _afterglow_matching -h --help
        else
            _afterglow_matching server new attach detach rename ls kill
        fi
        return
    fi
    local i start=3
    case ${words[2]} in
    new)
        for ((i = 3; i < cword; i++)); do
            case ${words[i]} in
            --)
                _afterglow_offset $((i + 1))
                return
                ;;
            --name | --cwd | --profile | --ssh) ((i++)) ;;
            esac
        done
        case $prev in
        --ssh)
            _afterglow_hosts
            return
            ;;
        --cwd)
            # With --ssh, also after the cursor, it is a directory of that host.
            for ((i = 3; i < ${#words[@]}; i++)); do
                [[ ${words[i]} == -- ]] && break
                [[ ${words[i]} == --ssh ]] && return
            done
            _afterglow_files -d
            return
            ;;
        --name) return ;;
        --profile)
            _afterglow_profiles
            return
            ;;
        esac
        _afterglow_unused --name --cwd --profile --detach --agent --ssh
        ;;
    kill | attach | detach | rename | ls)
        if [[ $prev == --ssh ]]; then
            _afterglow_hosts
            return
        fi
        # The index is a number: nothing to offer.
        [[ $prev == --index ]] && return
        if [[ $cur == -* ]]; then
            case ${words[2]} in
            kill) _afterglow_unused --force --all --ssh ;;
            attach) _afterglow_unused --no-takeover --index --last --ssh ;;
            ls) _afterglow_unused --json --ssh ;;
            *) _afterglow_unused --ssh ;;
            esac
        fi
        ;;
    esac
}

# afterglow mcp [--session NAME] [--adopt] [--cwd DIR] [--profile NAME]: its
# options, the directory of --cwd and the profiles of --profile. No session
# name is offered for --session: no completion asks for them.
_afterglow_mcp()
{
    case $prev in
    --cwd)
        _afterglow_files -d
        return
        ;;
    --session) return ;;
    --profile)
        _afterglow_profiles
        return
        ;;
    esac
    local start=2
    if ((cword == 2)) && [[ $cur == -* ]]; then
        _afterglow_matching -h --help
    fi
    # The usage is the whole command line.
    _afterglow_given -h || _afterglow_given --help || _afterglow_unused --session --adopt --cwd --profile
}

# afterglow pkg COMMAND [ID] [--yes] [--profile NAME] [--config FILE]: its commands, their
# options, the file of --config and the profiles of --profile beside it. No
# package ID is offered: no completion asks for them.
_afterglow_pkg()
{
    if ((cword == 2)); then
        if [[ $cur == -* ]]; then
            _afterglow_matching -h --help
        else
            _afterglow_matching list info enable disable path fork unfork add update remove rollback sync verify search index
        fi
        return
    fi
    if [[ $prev == --config ]]; then
        _afterglow_files
        return
    fi
    local start=3 REPLY=""
    if [[ $prev == --profile ]]; then
        _afterglow_value --config
        _afterglow_profiles "$REPLY"
        return
    fi
    [[ $cur == -* ]] || return
    case ${words[2]} in
    enable) _afterglow_unused --yes --profile --config ;;
    unfork | update | rollback) _afterglow_unused --yes --config ;;
    add) _afterglow_unused --yes --version --replace --config ;;
    disable) _afterglow_unused --profile --config ;;
    list | info | path | fork | remove | sync | verify | search) _afterglow_unused --config ;;
    index) _afterglow_unused --first --config ;;
    esac
}

# afterglow profile COMMAND [NAME] [--copy FROM] [--yes] [--config FILE]: its
# commands, their options, the file of --config, and the profiles beside it
# for edit, remove and --copy. new takes a new name.
_afterglow_profile()
{
    if ((cword == 2)); then
        if [[ $cur == -* ]]; then
            _afterglow_matching -h --help
        else
            _afterglow_matching list new edit remove
        fi
        return
    fi
    if [[ $prev == --config ]]; then
        _afterglow_files
        return
    fi
    local start=3 REPLY="" i named=""
    _afterglow_value --config
    if [[ $prev == --copy ]]; then
        [[ ${words[2]} == new ]] && _afterglow_profiles "$REPLY"
        return
    fi
    # The name: the first word that is no option and no value of one.
    for ((i = 3; i < cword; i++)); do
        case ${words[i]} in
        --config | --copy) ((i++)) ;;
        -*) ;;
        *) named=1 ;;
        esac
    done
    # After --, the name, which can start with -, when none came before.
    if [[ $prev == -- ]]; then
        [[ ! $named && ${words[2]} == @(edit|remove) ]] && _afterglow_profiles "$REPLY"
        return
    fi
    if [[ $cur != -* ]]; then
        [[ ! $named && ${words[2]} == @(edit|remove) ]] && _afterglow_profiles "$REPLY" positional
        return
    fi
    case ${words[2]} in
    new) _afterglow_unused --copy --config ;;
    remove) _afterglow_unused --yes --config ;;
    list | edit) _afterglow_unused --config ;;
    esac
}

# Whether the option $1 is on the command line before the cursor.
_afterglow_given()
{
    local j
    for ((j = start; j < cword; j++)); do
        [[ ${words[j]%%=*} == "$1" ]] && return 0
    done
    return 1
}

_afterglow()
{
    # The part of the word that readline replaces.
    local replaced=$2
    # comp_args and split are what the initializations below set besides.
    local cur prev words cword comp_args split
    if declare -F _comp_initialize >/dev/null; then
        _comp_initialize -n =: -- "$@" || return
    elif declare -F _init_completion >/dev/null; then
        _init_completion -n =: || return
    else
        # COMP_WORDS splits a word at = and :, as readline does. The words of
        # the line before the cursor, split at blanks only, keep script:ID.CMD
        # and --option=value whole, as bash-completion does.
        local line=${COMP_LINE:0:COMP_POINT}
        read -ra words <<<"$line"
        [[ ! $line || $line == *[[:blank:]] ]] && words+=("")
        cword=$((${#words[@]} - 1))
        cur=${words[cword]}
        prev=${words[cword - 1]}
    fi
    COMPREPLY=()
    # The afterglow that is being completed, which need not be the one on PATH. The word is as typed, quotes
    # included: bash-completion 2.12 and later remove them, without running a command substitution.
    local self=${words[0]} REPLY
    declare -F _comp_dequote >/dev/null && _comp_dequote "$self" && self=${REPLY[0]}
    [[ $self == "~/"* ]] && self=$HOME/${self#"~/"}

    if ((cword > 1)); then
        case ${words[1]} in
        ssh)
            # The rest is ssh's command line.
            _afterglow_offset 1
            return
            ;;
        ctl)
            _afterglow_ctl
            return
            ;;
        mux)
            _afterglow_mux
            return
            ;;
        mcp)
            _afterglow_mcp
            return
            ;;
        pkg)
            _afterglow_pkg
            return
            ;;
        profile)
            _afterglow_profile
            return
            ;;
        run | transfer | dnd | icat | media | clipboard)
            # These run aglow, whose completion reads its command at the same
            # position. Its completion is found by the path of that aglow too,
            # as share/bash-completion/completions/aglow beside the bin
            # directory of an afterglow outside PATH. $aglow names that aglow
            # to the completion of aglow, for run --complete.
            local aglow
            _afterglow_aglow || aglow=""
            if ! declare -F _aglow >/dev/null; then
                if declare -F _comp_load >/dev/null; then
                    _comp_load -- "${aglow:-aglow}"
                elif declare -F _completion_loader >/dev/null; then
                    _completion_loader "${aglow:-aglow}"
                fi
            fi
            if declare -F _aglow >/dev/null; then
                _aglow
            else
                # No completion of aglow: its arguments are files, most likely.
                _afterglow_files
            fi
            return
            ;;
        esac
    fi

    # The options of a window, and of -e the program and its arguments.
    local i
    for ((i = 1; i < cword; i++)); do
        case ${words[i]} in
        -e | --execute)
            _afterglow_offset $((i + 1))
            return
            ;;
        -d | --working-directory | --title | --profile | --config | -o | --override | --class | --split | --target) ((i++)) ;;
        # Each of these is the whole command line.
        --config-reference | -h | --help | --help-all | -v | --version) return ;;
        esac
    done
    # --option=value: the value is at the cursor. Readline replaces only the
    # part after the "=".
    if [[ $cur == --*=* ]]; then
        prev=${cur%%=*}
        cur=${cur#*=}
    fi
    case $prev in
    -d | --working-directory)
        _afterglow_files -d
        return
        ;;
    --config)
        _afterglow_files
        return
        ;;
    --title | -o | --override | --class | --target) return ;;
    --split)
        _afterglow_matching left right up down auto
        return
        ;;
    --profile)
        local start=1 REPLY=""
        _afterglow_value --config
        _afterglow_profiles "$REPLY"
        return
        ;;
    esac
    if ((cword == 1)) && [[ $cur != -* ]]; then
        _afterglow_matching ctl mux mcp pkg profile run ssh transfer dnd icat media clipboard
        return
    fi
    local start=1
    if ((cword == 1)); then
        _afterglow_matching --config-reference -h --help --help-all -v --version
    fi
    # --quick-terminal takes no -e, -d, --title, --hold, --profile or --split.
    # --split takes no --quick-terminal, --profile, --config, -o or --class.
    if _afterglow_given --split; then
        _afterglow_unused "-d|--working-directory" "-e|--execute" --title --hold --target
        return
    elif _afterglow_given --quick-terminal; then
        _afterglow_unused --config --class
    elif _afterglow_given --profile || _afterglow_given --config || _afterglow_given -o || _afterglow_given --override \
        || _afterglow_given --class; then
        if _afterglow_given -d || _afterglow_given --working-directory || _afterglow_given --title \
            || _afterglow_given --hold || _afterglow_given --profile; then
            _afterglow_unused "-d|--working-directory" "-e|--execute" --title --hold --profile --config --class
        else
            _afterglow_unused "-d|--working-directory" "-e|--execute" --title --hold --profile --quick-terminal --config --class
        fi
    elif _afterglow_given -d || _afterglow_given --working-directory || _afterglow_given --title \
        || _afterglow_given --hold; then
        _afterglow_unused "-d|--working-directory" "-e|--execute" --title --hold --profile --split --config --class
    else
        _afterglow_unused "-d|--working-directory" "-e|--execute" --title --hold --profile --split --quick-terminal --config --class
    fi
    # Repeatable.
    _afterglow_matching -o --override
}

complete -F _afterglow afterglow
