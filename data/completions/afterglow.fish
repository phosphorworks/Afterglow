# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Fish completion for afterglow, for Fish 4 or later. Script IDs and their
# commands come from the running Afterglow, through the aglow that afterglow
# runs (aglow run --complete).
#
# One function prints the candidates for the word at the cursor, so that the
# position of a word decides what it is, as it does for afterglow.

# The keybind actions that ctl action runs (afterglow/src/config/Keybinds.cpp).
set -g __afterglow_actions swap_left swap_right swap_up swap_down rotate_panes_clockwise \
    rotate_panes_counterclockwise pane_overview use_package_shaders move_pane_to_tab move_pane_to_window \
    detach_tab detach_tab_background save_project switch_project rename_session detach_session switch_session end_script_key_mode cancel_overlay split_right split_down split_left \
    split_up split_auto rename_pane close_pane close_other_panes new_window new_tab close_tab close_other_tabs close_tabs_left close_tabs_right open_file_manager rename_tab choose_tab_color rename_window move_tab_left move_tab_right \
    goto_tab_1 goto_tab_2 goto_tab_3 goto_tab_4 goto_tab_5 goto_tab_6 goto_tab_7 goto_tab_8 goto_tab_9 \
    close_window toggle_fullscreen toggle_redaction toggle_redaction_bar next_tab previous_tab last_tab show_hints show_last_output show_first_output_on_screen \
    show_last_visited_output copy_mode copy copy_html paste \
    select_all clear_screen clear_scrollback save_scrollback reset notify_on_finish monitor_activity monitor_silence toggle_read_only focus_left focus_right focus_up focus_down equalize_splits \
    toggle_pane_zoom toggle_pane_headers toggle_sync_input resize_left resize_right resize_up resize_down font_bigger font_smaller font_reset font_bigger_all font_smaller_all font_reset_all \
    scroll_page_up scroll_page_down scroll_top scroll_bottom jump_prompt_up jump_prompt_down search \
    command_palette show_menu show_tab_menu reload_config open_config open_settings open_profile new_window_with_profile switch_profile \
    new_profile edit_profile remove_profile choose_theme choose_color_scheme whats_new manage_packages show_urls_open show_urls_copy unicode_input

# Prints the arguments, one on each line, and nothing when there are none.
function __afterglow_print
    string join \n -- $argv
end

# Prints the names of the profiles: the files profiles/NAME.json beside the
# config file $argv[1], by default beside
# $XDG_CONFIG_HOME/phosphor-works/afterglow/config.json (~/.config when
# XDG_CONFIG_HOME is not set). A link to a file counts, and
# a name that no profile can have does not. With $argv[2], for the name that
# follows the command, a name that starts with - does not either: it follows --.
function __afterglow_profiles
    set -l base $HOME/.config
    test -n "$XDG_CONFIG_HOME"; and set base $XDG_CONFIG_HOME
    set -l dir $base/phosphor-works/afterglow
    test -n "$argv[1]"; and set dir (path dirname -- $argv[1])
    for file in $dir/profiles/*.json
        test -f $file; or continue
        set -l name (path change-extension '' -- (path basename -- $file))
        string match -q -r -- '^[A-Za-z0-9_-]{1,64}$' $name; or continue
        set -q argv[2]; and string match -q -- '-*' $name; and continue
        echo $name
    end
end

# Prints the value of the option $argv[1] in the words $argv[2..], as
# --option VALUE or --option=VALUE.
function __afterglow_value
    set -l option $argv[1]
    set -e argv[1]
    set -l value
    set -l n (count $argv)
    set -l i 1
    while test $i -le $n
        if test "$argv[$i]" = $option; and test $i -lt $n
            set value $argv[(math $i + 1)]
        else if string match -q -- "$option=*" $argv[$i]
            set value (string replace -- "$option=" '' $argv[$i])
        end
        set i (math $i + 1)
    end
    set -q value[1]; and echo $value
end

# Prints the aglow that afterglow runs: the one in the directory of its
# executable, with symbolic links resolved. aglow starts faster than
# afterglow, which loads Qt. An afterglow with no path (a function of that
# name) gets the aglow on PATH.
function __afterglow_aglow
    set -l exe (commandline -xpc)[1]
    string match -q -- '*/*' $exe; or set exe (command -s -- $exe)
    if not set -q exe[1]
        echo aglow
        return
    end
    set exe (path resolve -- $exe)
    printf '%s/aglow\n' (path dirname -- $exe)
end

function __afterglow_window
    set -l cur (commandline -ct)
    set -l n (count $argv)
    set -l i 1
    while test $i -le $n
        switch $argv[$i]
            case -e --execute
                # The rest is the program and its arguments. Not
                # __fish_complete_subcommand: it would read the word after an
                # --option=value as that option's value.
                set -l rest (string escape -- $argv[(math $i + 1)..])
                complete -C (string join ' ' -- $rest "$cur")
                return
            case -d --working-directory --title --profile --config -o --override --class --split --target
                if test $i -eq $n
                    # The cursor is at the option's value.
                    switch $argv[$i]
                        case -d --working-directory
                            __fish_complete_directories "$cur"
                        case --config
                            __fish_complete_path "$cur"
                        case --profile
                            __afterglow_profiles (__afterglow_value --config $argv)
                        case --split
                            __afterglow_print left\t'Split to the left' right\t'Split to the right' \
                                up\t'Split above' down\t'Split below' auto\t'Split along the longer side'
                    end
                    return
                end
                set i (math $i + 1)
            case --config-reference -h --help --help-all -v --version
                # Each of these is the whole command line.
                return
        end
        set i (math $i + 1)
    end
    if test $n -eq 0; and not string match -q -- '-*' "$cur"
        __afterglow_print ctl\t'Drive a running Afterglow' mux\t'Keep terminal sessions running, and show them in windows' \
            mcp\t'Give an agent a terminal session of its own (MCP server)' \
            pkg\t'List the packages, and turn them on and off' \
            profile\t'List, make, open and remove the profiles' \
            run\t'Run a command of a script' \
            ssh\t'ssh with the remote side prepared' \
            transfer\t'Copy files to and from the computer of the terminal' \
            dnd\t'Drag files and data out of the terminal, and drop them in' \
            icat\t'Show images in the terminal' \
            media\t'Stream local video into Afterglow over the sideband socket' \
            clipboard\t'Read and write the clipboard, with any MIME type'
        return
    end
    set -l offer
    if test $n -eq 0
        set -a offer --config-reference\t'Print the configuration reference as JSON' \
            -h\t'Show the help' --help\t'Show the help' --help-all\t'Show the help, with the options of Qt' \
            -v\t'Show the version' --version\t'Show the version'
    end
    # The options without their values, for --title=x.
    set -l given (string replace -r -- '=.*' '' $argv)
    # --quick-terminal takes no -e, -d, --title, --hold, --profile or --split.
    # --split takes no --quick-terminal, --profile, --config, -o or --class.
    set -l quick (contains -- --quick-terminal $given; and echo 1)
    set -l split (contains -- --split $given; and echo 1)
    set -l window (string match -r -- '^(-d|--working-directory|--title|--hold|--profile|--split|--target)$' $given)
    set -l no_split (string match -r -- '^(--quick-terminal|--profile|--config|-o|--override|--class)$' $given)
    if test -z "$quick"
        contains -- -d $given; or contains -- --working-directory $given
        or set -a offer -d\t'Start in the directory' --working-directory\t'Start in the directory'
        set -a offer -e\t'Run the rest of the command line instead of the shell' \
            --execute\t'Run the rest of the command line instead of the shell'
        contains -- --title $given; or set -a offer --title\t'Give the window a title'
        contains -- --hold $given; or set -a offer --hold\t'Keep the window open after the program exits'
        if test -z "$split"
            contains -- --profile $given; or set -a offer --profile\t'Open the window with the profile'
        else
            contains -- --target $given; or set -a offer --target\t'Split pane with this ID'
        end
    end
    test -z "$split" -a -z "$no_split"; and set -a offer --split\t'Split an existing pane in the running Afterglow'
    test -z "$quick" -a -z "$window"; and set -a offer --quick-terminal\t'Show or hide the quick terminal'
    if test -z "$split"
        contains -- --config $given; or set -a offer --config\t'Read settings from the file'
        set -a offer -o\t'Override a setting (Group.key=value)' --override\t'Override a setting (Group.key=value)'
        contains -- --class $given; or set -a offer --class\t'Wayland app id for window rules'
    end
    __afterglow_print $offer
end

# The options of a launch that $argv does not give yet; --env and --var can come again.
function __afterglow_launch_offer
    printf '%s\n' --env\t'A variable for the program' --var\t'A user variable of the pane'
    contains -- --hold $argv; or printf '%s\n' --hold\t'Keep the pane after the program exits'
    contains -- --no-focus $argv; or printf '%s\n' --no-focus\t'Keep the focus where it is'
    contains -- --stdin-text $argv; or printf '%s\n' --stdin-text\t'Pane text as standard input'
    contains -- --stdin-ansi $argv; or printf '%s\n' --stdin-ansi\t'With its styles'
end

# Completes a generic command, $argv being the words from it on. afterglow
# knows its options, and asks the running Afterglow for the targets, functions
# and values.
function __afterglow_ctl_candidates
    set -l exe (commandline -xpc)[1]
    # Without that afterglow, fish would print "Unknown command" on the line.
    command -q -- $exe; or return
    set -l cur (commandline -ct)
    for line in ($exe ctl completion --candidates fish -- $argv "$cur" 2>/dev/null)
        set -l parts (string split -m 2 \t -- $line)
        if test "$parts[1]" = files
            set -l start (string length -- "$parts[2]")
            for path in (__fish_complete_path (string sub -s (math $start + 1) -- "$cur"))
                echo -- $parts[2]$path
            end
            return
        end
        printf '%s\t%s\n' $parts[2] "$parts[3]"
    end
end

function __afterglow_ctl
    set -l cur (commandline -ct)
    set -l options -h\t'Show the usage' --help\t'Show the usage' --session\t'Act on a mux session' \
        --socket\t'Talk to the Afterglow at this socket'
    # The generic commands of the suite's clients (PhosphorIpcCli). They take no --session.
    set -l generic call\t'Call a function of a target' list\t'List the targets of the socket' \
        schema\t'Print the JSON Schema of a target' subscribe\t'Print the events of a signal' \
        batch\t'Make the call of each line of standard input' help\t'Describe a target, a function or an event'
    # --session NAME comes before the command. afterglow mux ls lists the
    # names, but no completion asks it. In a
    # pane of a session, the commands act on it as with --session.
    set -l session (set -q AFTERGLOW_SESSION; and test -n "$AFTERGLOW_SESSION"; and echo 1)
    set -l socket
    if test "$argv[1]" = --session
        set -q argv[2]; or return
        set -e argv[1..2]
        set session given
        # The usage only comes first: a command follows.
        set options
        set generic
    else if test "$argv[1]" = --socket
        if not set -q argv[2]
            __fish_complete_path "$cur"
            return
        end
        set socket $argv[1..2]
        set -e argv[1..2]
        set options
    end
    if not set -q argv[1]
        if string match -q -- '-*' "$cur"
            __afterglow_print $options
        else
            __afterglow_print ls\t'List panes' run\t'Run a command at the shell prompt of the pane' \
                wait\t'Wait for the command, text, quiet or the end of the pane' send-text\t'Type text into the pane' paste\t'Paste text into the pane' get-text\t'Print pane text' \
                split\t'Split the pane' move-pane\t'Move or swap the pane' \
                detach-tab\t"Move the pane's tab to a new window or to the background" \
                attach-tab\t"Move the pane's tab into another window" \
                move-tab\t"Move the pane's tab to an index" zoom\t"Query or change pane zoom in the pane's tab" \
                new-tab\t'Open a tab' new-window\t'Open a window' \
                focus\t'Focus the pane' close\t'Close the pane' set-title\t"Set the pane's title" \
                set-tab-title\t"Set the title of the pane's tab" set-window-title\t"Set the title of the pane's window" resize\t'Move an edge of the pane' \
                send-key\t'Type keys by name' scroll\t'Scroll the pane' \
                colors\t"Print the pane's colors" set-colors\t'Set colors of the pane' \
                set-font-size\t'Set the font size' set-opacity\t"Set the window's background opacity" \
                redaction\t'Query or change render-pass text redaction' \
                pane-headers\t'Query or change compact pane header bar visibility' \
                set-profile\t"Give the pane's window a profile" set-user-var\t'Set user variables of the pane' \
                signal-program\t'Send a signal to the program in the foreground' \
                rename-session\t'Give the mux session of the pane a new name' window\t"Change the pane's window" \
                signal\t'Set a shader signal' notify\t'Show a desktop notification' \
                scripts\t'Show script diagnostics' open-directory\t'Open a directory' \
                projects\t'List saved projects' profiles\t'List the profiles' save-project\t'Save the window layout' \
                open-project\t'Open a saved project' action\t'Run a keybind action or start a script command' \
                watch\t'Print events' overlay\t'Run a command over the pane and print its result' \
                screenshot\t'Save the pane, its tab or its window as PNG'
            __afterglow_print $generic
        end
        return
    end
    if contains -- $argv[1] call list schema subscribe batch help
        # They take no --session.
        test "$session" = given; or __afterglow_ctl_candidates $socket $argv
        return
    end
    set -l command $argv[1]
    set -e argv[1]
    set -l n (count $argv)
    set -l positional 0
    set -l first_pos ''
    set -l i 1
    while test $i -le $n
        switch $argv[$i]
            case --
                # A command to run follows, or text, or nothing that ctl takes.
                if contains -- $command split new-tab new-window overlay
                    set -l rest (string escape -- $argv[(math $i + 1)..])
                    complete -C (string join ' ' -- $rest "$cur")
                end
                return
            case --pane --cwd --layout --direction --cells --pages --prompt --env --var --stdin-text --size --timeout --tail --until --pattern --quiet-ms --wait-text --profile --swap --to --index --capture --title --footer -w --width -h --height --max-width --max-height --position
                # The options after --layout are those of overlay. Elsewhere they are no option of ctl.
                if test $command = overlay; or not contains -- $argv[$i] --capture --title --footer -w --width -h --height --max-width --max-height --position
                    if test $i -eq $n
                        # The cursor is at the option's value.
                        test $argv[$i] = --cwd; and __fish_complete_directories "$cur"
                        test $argv[$i] = --profile; and __afterglow_profiles
                        test $argv[$i] = --capture; and __afterglow_print stdout file none
                        test $argv[$i] = --direction; and __afterglow_print left right up down
                        test $argv[$i] = --until; and __afterglow_print finished text quiet closed
                        test $argv[$i] = --stdin-text; and __afterglow_print screen scrollback selection last-output first-output-on-screen last-visited-output
                        test $argv[$i] = --position
                        and __afterglow_print center top bottom left right top-left top-right bottom-left bottom-right
                        return
                    end
                    set i (math $i + 1)
                else if contains -- $argv[$i] -w -h
                    # Words outside overlay, as -x.png is.
                    test $positional -eq 0; and set first_pos $argv[$i]
                    set positional (math $positional + 1)
                end
            case '-'
                # A lone - is a word for every command: the standard output of
                # screenshot, text for send-text.
                test $positional -eq 0; and set first_pos $argv[$i]
                set positional (math $positional + 1)
            case '--*'
            case '-*'
                # -x.png is a word too, except where overlay takes -n, -w and -h.
                if test $command != overlay
                    test $positional -eq 0; and set first_pos $argv[$i]
                    set positional (math $positional + 1)
                end
            case '*'
                test $positional -eq 0; and set first_pos $argv[$i]
                set positional (math $positional + 1)
        end
        set i (math $i + 1)
    end
    if not string match -q -- '-*' "$cur"
        switch $command:$positional
            case open-directory:0
                __fish_complete_directories "$cur"
                return
            case screenshot:0
                __fish_complete_path "$cur"
                return
            case redaction:0
                __afterglow_print on off toggle reset status bar add remove clear
                return
            case redaction:1
                test "$first_pos" = bar; and __afterglow_print on off toggle
                return
            case pane-headers:0
                __afterglow_print on off toggle reset status
                return
            case zoom:0
                __afterglow_print on off toggle status
                return
            case move-pane:1
                contains -- --swap $argv; or __afterglow_print left right up down swap new-tab new-window
                return
            case detach-tab:0
                __afterglow_print new-window background
                return
            case signal:0
                __afterglow_print 0 1 2 3 4 5 6 7
                return
            case set-profile:0
                # --none takes no profile name.
                contains -- --none $argv; or __afterglow_profiles '' positional
                return
            case signal-program:0
                __afterglow_print INT TERM HUP KILL QUIT USR1 USR2 STOP CONT TSTP WINCH
                return
            case 'send-key:*'
                # Of the many names that send-key takes.
                __afterglow_print enter escape tab backspace space up down left right home end page_up page_down \
                    insert delete f1 f2 f3 f4 f5 f6 f7 f8 f9 f10 f11 f12 ctrl+c ctrl+d ctrl+l ctrl+z
                return
            case action:0
                __afterglow_print $__afterglow_actions
                # The word at the cursor is text, not a pattern: compared, not matched.
                if string match -q -- 'script:*' "$cur"
                    or test "$cur" = "$(string sub -l (string length -- "$cur") -- script:)"
                    # Without that aglow, fish would print "Unknown command" on the line.
                    set -l aglow (__afterglow_aglow)
                    command -q -- $aglow; or return
                    # One connection: ID<TAB>COMMAND<TAB>SUMMARY lines.
                    for entry in ($aglow run --complete --all 2>/dev/null)
                        set -l fields (string split -m 2 \t -- $entry)
                        test -n "$fields[1]" -a -n "$fields[2]"; or continue
                        # printf, not string replace: a '$' in the id would be a group in the replacement.
                        printf 'script:%s.%s\t%s\n' $fields[1] $fields[2] "$fields[3]"
                    end
                end
                return
        end
    end
    set -l offer
    # set-colors --all sets every pane: no --pane with it.
    if not contains -- $command ls watch scripts projects profiles open-directory open-project new-window
        contains -- --pane $argv; or begin; test $command = set-colors; and contains -- --all $argv; end
        or set -a offer --pane\t'The pane'
    end
    switch $command
        case ls
            contains -- --json $argv; or set -a offer --json\t'Print JSON'
        case watch
            contains -- --text-changes $argv; or set -a offer --text-changes\t'Print textChanged too'
        case scripts
            contains -- --clear-strikes $argv; or set -a offer --clear-strikes\t'Remove the render graph strikes'
        case run
            for flag in --timeout --tail --json
                contains -- $flag $argv; or set -a offer $flag
            end
        case wait
            for flag in --until --pattern --quiet-ms --timeout --tail --json
                contains -- $flag $argv; or set -a offer $flag
            end
        case send-text paste send-key
            # --stdin takes no text, and the text takes no --stdin.
            if test $command != send-key; and not contains -- --stdin $argv
                contains -- --raw $argv; or set -a offer --raw\t'Send the text as it is'
                test $positional -eq 0; and not contains -- --raw $argv
                and set -a offer --stdin\t'Send standard input'
            end
            # Then a wait for the answer.
            for flag in --wait-text --timeout --tail --json
                contains -- $flag $argv; or set -a offer $flag
            end
        case get-text
            string match -q -r -- '^--(screen|scrollback|selection|last-output|first-output-on-screen|last-visited-output)$' $argv
            or set -a offer --screen\t'The screen' --scrollback\t'The scrollback' --selection\t'The selection' \
                --last-output\t'The output of the last command' \
                --first-output-on-screen\t'The first command output on the screen' \
                --last-visited-output\t'The output that a prompt jump visited last'
            for flag in --ansi --cursor --wrap-markers
                contains -- $flag $argv; or set -a offer $flag
            end
        case screenshot
            string match -q -r -- '^--(tab|window)$' $argv
            or set -a offer --tab\t'The panes of its tab' --window\t'The whole window'
            contains -- --redact $argv; or set -a offer --redact\t'Apply Privacy redaction rules for this capture'
        case split
            string match -q -r -- '^--(left|right|up|down|auto)$' $argv
            or set -a offer --left --right --up --down --auto
            set -a offer (__afterglow_launch_offer $argv)
            # A pane of a mux session takes only --env: its daemon starts the program.
            test -n "$session"; and set offer (string match -v -r -- '^--(var|hold|no-focus|stdin-text|stdin-ansi)' $offer)
        case new-tab new-window
            contains -- --cwd $argv; or set -a offer --cwd\t'Working directory'
            set -a offer (__afterglow_launch_offer $argv)
            # new-window reads no pane, and takes the focus.
            test $command = new-window; and set offer (string match -v -r -- '^--(no-focus|stdin-text|stdin-ansi)' $offer)
            test $command = new-window; and not contains -- --profile $argv; and set -a offer --profile\t'The profile of the window'
            test $command = new-tab; and test -n "$session"
            and set offer (string match -v -r -- '^--(var|hold|no-focus|stdin-text|stdin-ansi)' $offer)
        case focus
            contains -- --direction $argv; or set -a offer --direction\t'Focus the pane on that side'
        case colors
            contains -- --json $argv; or set -a offer --json\t'Print JSON'
        case set-font-size
            contains -- --all $argv; or set -a offer --all\t'Every window'
        case set-opacity
            # --reset takes no opacity.
            test $positional -eq 0; and not contains -- --reset $argv; and set -a offer --reset\t'The configured opacity'
        case move-pane
            test $positional -eq 0; and not contains -- --swap $argv; and set -a offer --swap\t'Swap with a pane in the same tab'
        case attach-tab
            contains -- --to $argv; or set -a offer --to\t'Pane ID in the destination window'
            contains -- --index $argv; or set -a offer --index\t'Tab position in the destination window'
        case zoom redaction pane-headers
            contains -- --json $argv; or set -a offer --json\t'Print JSON'
        case set-profile
            # --none takes no profile name.
            test $positional -eq 0; and not contains -- --none $argv; and set -a offer --none\t'The config file alone'
        case set-colors
            contains -- --all $argv; or contains -- --pane $argv; or set -a offer --all\t'Every pane'
            contains -- --reset $argv; or set -a offer --reset\t'The configured colors first'
        case window
            string match -q -r -- '^--(fullscreen|maximized|normal)$' $argv
            or set -a offer --fullscreen --maximized --normal
            contains -- --size $argv; or set -a offer --size\t'The cells of one pane'
        case resize
            contains -- --direction $argv; or set -a offer --direction\t'The edge that moves'
            contains -- --cells $argv; or set -a offer --cells\t'Cells to move it (2)'
        case scroll
            # LINES or one of the options.
            if test $positional -eq 0; and not string match -q -r -- '^--(pages|prompt|top|bottom)$' $argv
                set -a offer --pages\t'Pages down, up when negative' --prompt\t'Prompts down, up when negative' \
                    --top\t'To the top' --bottom\t'To the bottom'
            end
        case overlay
            contains -- --capture $argv; or set -a offer --capture\t'Where the result comes from'
            contains -- --cwd $argv; or set -a offer --cwd\t'Working directory'
            contains -- --title $argv; or set -a offer --title\t"The pane's title while the command runs"
            contains -- --footer $argv; or set -a offer --footer\t'The text in the bottom edge of a popup border'
            contains -- -n $argv; or contains -- --no-stdin $argv
            or set -a offer -n\t'Keep standard input from the command' \
                --no-stdin\t'Keep standard input from the command'
            contains -- -w $argv; or contains -- --width $argv
            or set -a offer -w\t'A popup this wide, in cells, N% or fit' --width\t'A popup this wide, in cells, N% or fit'
            contains -- -h $argv; or contains -- --height $argv
            or set -a offer -h\t'A popup this tall, in cells, N% or fit' --height\t'A popup this tall, in cells, N% or fit'
            contains -- --max-width $argv; or set -a offer --max-width\t'The most width, in cells or N%'
            contains -- --max-height $argv; or set -a offer --max-height\t'The most height, in cells or N%'
            contains -- --position $argv; or set -a offer --position\t'Where the popup sits'
            contains -- --border $argv; or contains -- --no-border $argv
            or set -a offer --border\t'Draw a border' --no-border\t'Draw no border'
            contains -- --stdin-text $argv; or set -a offer --stdin-text\t'Pane text as standard input'
            contains -- --stdin-ansi $argv; or set -a offer --stdin-ansi\t'With its styles'
        case open-directory
            contains -- --layout $argv; or set -a offer --layout\t'A saved layout'
        case save-project
            contains -- --overwrite $argv; or set -a offer --overwrite\t'Replace a project with the name'
        case open-project
            contains -- --new $argv; or set -a offer --new\t'Launch the layout again'
            if not contains -- --into-session $argv; and not contains -- --no-session $argv
                set -a offer --into-session\t'Open into a mux session' --no-session\t'Open into a window'
            end
    end
    __afterglow_print $offer
end

function __afterglow_mux
    set -l cur (commandline -ct)
    if not set -q argv[1]
        if string match -q -- '-*' "$cur"
            __afterglow_print -h\t'Show the usage' --help\t'Show the usage'
        else
            __afterglow_print server\t'Run aglow-mux in the foreground' new\t'Create a session' \
                attach\t'Show a session in a window' detach\t'Close the window of a session, and keep the session' \
                rename\t'Give a session a new name' ls\t'List the sessions' \
                kill\t'End a session and its programs'
        end
        return
    end
    set -l command $argv[1]
    set -e argv[1]
    set -l n (count $argv)
    set -l i 1
    while test $i -le $n
        switch $argv[$i]
            case --
                if test $command = new
                    set -l rest (string escape -- $argv[(math $i + 1)..])
                    complete -C (string join ' ' -- $rest "$cur")
                end
                return
            case --name --cwd --profile
                if test $command = new
                    if test $i -eq $n
                        # The cursor is at the option's value. With --ssh,
                        # also after the cursor, it is a directory of that host.
                        test $argv[$i] = --cwd
                        and not contains -- --ssh (commandline -xp)
                        and __fish_complete_directories "$cur"
                        test $argv[$i] = --profile; and __afterglow_profiles
                        return
                    end
                    set i (math $i + 1)
                end
            case --ssh
                # server takes no option.
                if contains -- $command new attach detach rename ls kill
                    if test $i -eq $n
                        __fish_print_hostnames
                        return
                    end
                    set i (math $i + 1)
                end
        end
        set i (math $i + 1)
    end
    set -l offer
    switch $command
        case new
            contains -- --name $argv; or set -a offer --name\t'The session name'
            contains -- --cwd $argv; or set -a offer --cwd\t'Start in the directory'
            contains -- --profile $argv; or set -a offer --profile\t'The profile of the session'
            contains -- --detach $argv; or set -a offer --detach\t'Create the session without a window'
            contains -- --agent $argv; or set -a offer --agent\t'Create an agent session'
        case attach
            string match -q -- '-*' "$cur"
            and not contains -- --no-takeover $argv
            and set -a offer --no-takeover\t'Refuse when another window shows the session'
            string match -q -- '-*' "$cur"
            and not contains -- --index $argv
            and set -a offer --index\t'The Nth session of ls, from 0'
            string match -q -- '-*' "$cur"
            and not contains -- --last $argv
            and set -a offer --last\t'The session that a window showed last'
        case kill
            # An empty word is the name of the session.
            string match -q -- '-*' "$cur"
            and not contains -- --force $argv
            and set -a offer --force\t'End it without a question'
            string match -q -- '-*' "$cur"
            and not contains -- --all $argv
            and set -a offer --all\t'End every session'
        case ls
            string match -q -- '-*' "$cur"
            and not contains -- --json $argv
            and set -a offer --json\t'Print a JSON list'
    end
    # A session of another host. An empty word is the name of the session,
    # or nothing for ls.
    if contains -- $command new attach detach rename ls kill; and not contains -- --ssh $argv
        if test $command = new; or string match -q -- '-*' "$cur"
            set -a offer --ssh\t'A session of another host'
        end
    end
    __afterglow_print $offer
end

# afterglow mcp [--session NAME] [--adopt] [--cwd DIR] [--profile NAME]. No
# session name is offered for --session: no completion asks for them.
function __afterglow_mcp
    set -l cur (commandline -ct)
    set -l n (count $argv)
    if test $n -ge 1
        switch $argv[$n]
            case --cwd
                __fish_complete_directories "$cur"
                return
            case --session
                return
            case --profile
                __afterglow_profiles
                return
        end
    end
    # The usage is the whole command line.
    contains -- -h $argv; or contains -- --help $argv; and return
    set -l offer
    test $n -eq 0; and string match -q -- '-*' "$cur"
    and set -a offer -h\t'Show the usage' --help\t'Show the usage'
    contains -- --session $argv; or set -a offer --session\t'Use or create the session'
    contains -- --adopt $argv; or set -a offer --adopt\t'With --session, make your own session an agent session'
    contains -- --cwd $argv; or set -a offer --cwd\t'Start the first pane in the directory'
    contains -- --profile $argv; or set -a offer --profile\t'The profile of the session'
    __afterglow_print $offer
end

# afterglow pkg COMMAND [ID] [--yes] [--profile NAME] [--config FILE]. No package ID is
# offered: no completion asks for them. --profile
# takes the profiles beside the config file.
function __afterglow_pkg
    set -l cur (commandline -ct)
    if not set -q argv[1]
        if string match -q -- '-*' "$cur"
            __afterglow_print -h\t'Show the usage' --help\t'Show the usage'
        else
            __afterglow_print list\t'List the packages' info\t'Show a package' enable\t'Turn a package on' \
                disable\t'Turn a package off' path\t'Print the directory of a package' \
                fork\t'Copy a package into the scripts directory to change it' \
                unfork\t'Remove the copy that fork made' \
                add\t'Install a package by its source or its ID in a package index' \
                update\t'Update the installed packages' remove\t'Remove an installed package' \
                rollback\t'Go back to the packages before the last change' \
                sync\t'Install what packages.lock.json names' \
                verify\t'Check the installed packages against packages.lock.json' \
                search\t'Find packages in the package indexes' \
                index\t'List, add or remove package indexes'
        end
        return
    end
    set -l command $argv[1]
    set -e argv[1]
    if test "$argv[-1]" = --config
        __fish_complete_path "$cur"
        return
    end
    if test "$argv[-1]" = --profile
        __afterglow_profiles (__afterglow_value --config $argv)
        return
    end
    string match -q -- '-*' "$cur"; or return
    set -l offer
    contains -- $command enable unfork add update rollback; and not contains -- --yes $argv
    and set -a offer --yes\t'Do not ask'
    test $command = add; and not contains -- --version $argv
    and set -a offer --version\t'The range of versions'
    test $command = add; and not contains -- --replace $argv
    and set -a offer --replace\t'Replace an installed package of another source'
    contains -- $command enable disable; and not contains -- --profile $argv
    and set -a offer --profile\t'Only for the windows of a profile'
    test $command = index; and not contains -- --first $argv
    and set -a offer --first\t'Put the new index first'
    contains -- --config $argv; or set -a offer --config\t'The config file to read and write'
    __afterglow_print $offer
end

# afterglow profile COMMAND [NAME] [--copy FROM] [--yes] [--config FILE]. edit,
# remove and --copy take the profiles beside the config file. new takes a new
# name.
function __afterglow_profile
    set -l cur (commandline -ct)
    if not set -q argv[1]
        if string match -q -- '-*' "$cur"
            __afterglow_print -h\t'Show the usage' --help\t'Show the usage'
        else
            __afterglow_print list\t'List the profiles' new\t'Make a profile' \
                edit\t'Open the file of a profile in an editor' remove\t'Remove the file of a profile'
        end
        return
    end
    set -l command $argv[1]
    set -e argv[1]
    # The name: the first word that is no option and no value of one.
    set -l named
    set -l skip
    for word in $argv
        if test -n "$skip"
            set skip
        else if contains -- $word --config --copy
            set skip 1
        else if not string match -q -- '-*' $word
            set named 1
        end
    end
    switch "$argv[-1]"
        case --config
            __fish_complete_path "$cur"
            return
        case --copy
            test $command = new; and __afterglow_profiles (__afterglow_value --config $argv)
            return
        case --
            # After --, the name, which can start with -, when none came before.
            test -z "$named"; and contains -- $command edit remove
            and __afterglow_profiles (__afterglow_value --config $argv)
            return
    end
    if not string match -q -- '-*' "$cur"
        test -z "$named"; and contains -- $command edit remove
        and __afterglow_profiles "$(__afterglow_value --config $argv)" positional
        return
    end
    set -l offer
    test $command = new; and not contains -- --copy $argv; and set -a offer --copy\t'A copy of another profile'
    test $command = remove; and not contains -- --yes $argv; and set -a offer --yes\t'Do not ask'
    contains -- --config $argv; or set -a offer --config\t'The config file whose profiles to use'
    __afterglow_print $offer
end

function __afterglow_complete
    set -l words (commandline -xpc)[2..]
    switch "$words[1]"
        case ssh
            # The rest is ssh's command line.
            __fish_complete_subcommand
        case ctl
            __afterglow_ctl $words[2..]
        case mux
            __afterglow_mux $words[2..]
        case mcp
            __afterglow_mcp $words[2..]
        case pkg
            __afterglow_pkg $words[2..]
        case profile
            __afterglow_profile $words[2..]
        case run transfer dnd icat media clipboard
            # These run aglow, which completes the same arguments. Fish loads
            # the completion of aglow only when aglow is on PATH, and afterglow
            # runs the one next to itself: load it here. aglow.fish can load
            # twice, and loads its completions once. The line names that
            # aglow, whose run --complete lists the script commands.
            if not functions -q __aglow_command
                for dir in $fish_complete_path
                    if test -f $dir/aglow.fish
                        source $dir/aglow.fish
                        break
                    end
                end
            end
            if functions -q __aglow_command
                set -l aglow (__afterglow_aglow)
                complete -C "$(string join ' ' -- (string escape -- $aglow $words)) $(commandline -ct)"
            else
                # No completion of aglow: its arguments are files, most likely.
                __fish_complete_path (commandline -ct)
            end
        case '*'
            __afterglow_window $words
    end
end

complete -c afterglow -f -a '(__afterglow_complete)'
