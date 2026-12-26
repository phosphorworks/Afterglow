<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Profiles

This page tells users how a profile gives one window settings of its own, and which settings it can change. It also tells how to make, edit and remove a profile.

## Profile files

A profile is a file `profiles/NAME.json` beside the configuration file.
The usual directory is `~/.config/phosphor-works/afterglow/profiles`.
With `--config DIR/config.json`, the directory is `DIR/profiles`.
The file has the same form as the [configuration file](APPEARANCE.md#configuration-file), and holds only the keys that the profile changes.

```json
{
  "Font": {"family": "JetBrains Mono", "size": 14},
  "Colors": {"theme": "nord"},
  "Shaders": {"window": ["bloom"]},
  "Window": {"padding": 12}
}
```

The name has 1 to 64 letters, digits, underscores or hyphens, as the name of a project has.
A symbolic link to a file is a profile too.
`afterglow profile list` and `afterglow ctl profiles` list the names, one on each line.

A window with a profile reads its settings in this order. Each one replaces the one before it.

1. The configuration file.
2. The profile file.
3. The `-o` options of the process.
4. The changes of the window at run time: `afterglow ctl set-colors`, `set-opacity`, `redaction` and `set-font-size`, and the font size and redaction actions.

A reload of the configuration file or of the profile keeps the opacity of `set-opacity` and the redaction override of `redaction`.
`afterglow ctl set-colors --reset`, `set-opacity --reset`, `redaction reset` and `font_reset` give back the values of the profile.

A map or a list in a profile replaces the value of the configuration file. It does not merge with it.
A profile that sets `Terminal.env`, `Shaders.params` or `Keybinds.bindings` must repeat the entries of the configuration file that it keeps.

All windows with the same profile share one set of settings.
A window without a profile uses the configuration file alone.

## Make a profile

| Where | How |
| --- | --- |
| Command line | `afterglow profile new NAME` makes a profile with an empty JSON object. `--copy FROM` makes a copy of profile FROM. The command prints the path of the file. `afterglow profile list` lists the names, one on each line. |
| Command palette and the Window submenu of the context menu | New Profile… (`new_profile`) asks for the name. |

New Profile… makes the new profile as a copy of the profile of the window.
For a window with no profile, or with a profile that has no file, the new profile holds an empty JSON object.
The same is true when the file goes while the prompt shows.
Then the window switches to the new profile.
The file opens in the editor of the desktop, as Open Config File opens the configuration file.
The new profile holds what the file of the old one holds, so the window keeps its look after the switch.
Each change that you save in the file shows in the window at once.

`afterglow profile new` and New Profile… refuse a name that is not valid, and a name that a profile already has.
They never replace a file.
Only your user can read the new file.
`afterglow profile` works with no running Afterglow.
A running Afterglow lists the new profile at once in its choosers and in `afterglow ctl profiles`.
The shell completions of `afterglow` offer the profile names too.

To make a profile beside another configuration file, give `--config FILE` to `afterglow profile`.

## Edit or remove a profile

| Where | Edit | Remove |
| --- | --- | --- |
| Command line | `afterglow profile edit NAME` | `afterglow profile remove NAME` |
| Command palette and the Window submenu of the context menu | Edit Profile… (`edit_profile`) lists the profiles. | Remove Profile… (`remove_profile`) lists the profiles, then asks again. |

`afterglow profile edit` opens the file in `$VISUAL`, else in `$EDITOR`, and waits until the editor exits.
Without either variable, it opens the file with `xdg-open`.
Edit Profile… opens the file in the editor of the desktop.

`afterglow profile remove` asks before it removes the file. `--yes` does not ask.
The answer `y` or `yes`, in uppercase or lowercase letters, with or without spaces, removes the file.
Any other answer removes nothing.
Without a terminal to ask on, the command fails unless it has `--yes`.
For a symbolic link, the link goes, not the file that it names.
Remove Profile… lists only the profiles that have a file.
To remove a link whose target is gone, use `afterglow profile remove NAME`.
The windows with the profile keep its name, use the configuration file alone, and show the notice `Profile NAME has no file`.
`afterglow profile remove` writes a note on standard error when `Window.profile` or `QuickTerminal.profile` still names the profile.
Remove Profile… shows the same note in a notice.
When no key names the profile, the notice says that its windows use the configuration file alone.

## Settings that a profile can set

The Scope column of the [configuration reference](CONFIGURATION.md) gives the scope of each key.
A profile can set the keys with the scope `window`.
A key with the scope `app` has one value for all windows.
The table gives examples.

| Scope | Example keys |
| --- | --- |
| `window` | `Colors.theme`, `Font.family`, `Font.size`, `Window.padding`, `Terminal.env`, `Mouse.momentumScroll`, `Keybinds.bindings`, `Shaders.window`, `Scripts.config`, `Scripts.packages` |
| `app` | `Window.profile`, `Window.restoreAfterLogout`, `Terminal.sshControlPersist`, `Shaders.compute`, the `Control`, `Mcp`, `Notifications` and `QuickTerminal` keys |

| A profile sets | Result |
| --- | --- |
| A key with the scope `window` | The windows of the profile use the value of the profile. |
| A key with the scope `app` | Afterglow ignores it, and the problem list names it. |
| `permissions` in an entry of `Scripts.packages` | Afterglow ignores the field, and the problem list names it. Only the configuration file approves permissions. |
| An unknown key | Afterglow ignores it, and the problem entry starts with `Profile NAME`. |
| A wrong value | The windows keep the value that is in use, as with [a mistake in the configuration file](APPEARANCE.md#a-mistake-in-the-file). The notice gives the name of the profile file. When no window of the profile was open, `the default` in the notice is the value of the configuration file. |

## Open a window with a profile

| Where | How |
| --- | --- |
| Command line | `afterglow --profile NAME`. The window opens in the running Afterglow process, or in a new one when none runs. |
| Command palette and the Window submenu of the context menu | New Window with Profile… (`new_window_with_profile`) lists the profiles. |
| `afterglow ctl` | `afterglow ctl new-window --profile NAME` |
| Control socket | The `profile` option of `newWindow`, and of `launch.newWindow` (see [CONTROL.md](CONTROL.md#launch-options)) |
| Luau | The `profile` field of the options of `afterglow.new_window` (see [SCRIPTING.md](SCRIPTING.md)) |
| A project | The `"profile"` key of the project file (see [PROJECTS.md](PROJECTS.md)) |
| Desktop | A `.desktop` file with `Exec=afterglow --profile NAME` (see [DESKTOP.md](DESKTOP.md)) |

A launch from the command line, `afterglow ctl`, the control socket or Luau fails when the profile has no file, and the message lists the profiles.
An empty name from `afterglow ctl`, the control socket or Luau opens a window with no profile.
A project that names a profile with no file opens with the configuration file, and a notice tells it.
`--profile` is not for `--quick-terminal` or for the window of a mux session. The window of a session takes the profile of the session (see [mux sessions](#mux-sessions)).

A window that opens with no profile gets its profile from one of these:

| The window opens from | Its profile |
| --- | --- |
| A window: New Window (`new_window`), Move Pane to New Window, Detach Tab, `afterglow ctl new-window` in a pane, or a script event of a pane | The profile of that window |
| The quick terminal | `Window.profile` |
| Outside Afterglow, for example a desktop launcher | `Window.profile` |
| The quick terminal itself | `QuickTerminal.profile` |

`Window.profile` and `QuickTerminal.profile` are empty by default, which gives no profile.
A change of `Window.profile` applies to the windows that open after it.
A change of `QuickTerminal.profile` applies when the quick terminal opens again, after its shell exits.

## Profile of a window

A window keeps its profile until it closes or you switch it.
A pane that moves to another window takes the settings of that window.
The environment variable `AFTERGLOW_PROFILE` of a new pane holds the name of the profile of its window. A pane that moves keeps the value of its start.
A window without a profile gives its panes no `AFTERGLOW_PROFILE`.
The pane objects of `afterglow ctl ls --json` and of the control socket have the field `profile`, which is empty for no profile.
The window objects of the state of scripts have it too.

Afterglow saves the profile of each window in a project and in the restore after a logout.

## Switch the profile of a window

| Where | How |
| --- | --- |
| Command palette and the Window submenu of the context menu | Switch Profile… (`switch_profile`) lists the profiles. Select one, or No profile. |
| `afterglow ctl` | `afterglow ctl set-profile NAME`, or `afterglow ctl set-profile --none` for the configuration file alone. `--pane N` names a pane of the window. |
| Control socket | `setProfile(pane, profile)`, with `""` for no profile (see [CONTROL.md](CONTROL.md)) |

The window takes the settings of the new profile at once: colors, font, shaders, key bindings and packages.
The opacity of `afterglow ctl set-opacity` and the redaction override of `afterglow ctl redaction` stay, as for a reload of the profile. The font size of the font size actions and the colors that programs set stay too.
The programs that run in the window keep their environment, also `AFTERGLOW_PROFILE`. New panes get the new profile.
`afterglow ctl set-profile` fails when the profile has no file, and the message lists the profiles.
Each change sends `on_window_profile_changed` to the scripts that serve the window after the change (see [events and lifecycle](SCRIPTING.md#events-and-lifecycle)).
A package instance that served the window before the change loses what it showed there: its key mode, shaders, graphs, dialog, menu, overlays and docked areas.

## Mux sessions

A mux session keeps a profile, or no profile for the configuration file.
The window of the session uses the profile of the session.
The programs that start in the session use the settings of the profile, such as `Terminal.shell`, `Terminal.env` and `Terminal.term`, and get `AFTERGLOW_PROFILE`.
This applies to the first pane, to the panes of a window, and to the panes of `afterglow ctl --session` and `afterglow mcp`.

| Where | How the session gets its profile |
| --- | --- |
| `afterglow mux new` | `--profile NAME`. Without it, `Window.profile`. |
| `afterglow mcp` | `--profile NAME` for a new session. Without it, `Window.profile`. A session that runs keeps its profile, and the server writes a warning on standard error when `--profile` names another one. |
| Luau | The `profile` option of `afterglow.mux_new`. Without it, `Window.profile`. An instance that does not see every window uses the profile of the window of the event's pane, else a profile that it serves. `""` gives no profile. |
| A project that opens into a new session | The `"profile"` key of the project. Without it, no profile. |
| A switch of the profile of the window of the session | The session keeps the new profile, for the next window and the next programs. |

A name that `--profile` or the `profile` option gives must have a file. Else `afterglow mux new`, `afterglow mcp` and `mux_new` fail, and the message lists the profiles.
A project that opens into a session that runs keeps the profile of the session, and gives a warning when the project names another one.
A save of the project of a session writes the profile of the session.
Switch Session… opens the other session in a window with the profile of that session.
`afterglow mux ls` shows the profile of each session in the column PROFILE, with `-` for no profile. `afterglow mux ls --json`, `mux_sessions` and `on_mux_changed` give the field `profile`, which is empty for no profile.
A session of another host keeps the name of its profile in the daemon there. The window reads the profile file of this computer. The programs there do not use the shell and environment keys of the profile.

## Change a profile

Open Profile File (`open_profile`) in the Config submenu of the context menu opens the profile file of the window.
When the file does not exist, Open Profile File makes a file with an empty JSON object.
Only your user can read the file that Afterglow makes.
Edit Profile… opens the file of any profile that has a file (see [edit or remove a profile](#edit-or-remove-a-profile)).

Afterglow reloads a profile file when it changes, as it does for the configuration file.
Reload Config (`reload_config`) reads the profile files too.

Choose Theme…, Use Package Shaders and Packages… write to the file that gives the key for the window.
When the profile file sets the key, they write to the profile file. Else they write to the configuration file.
Packages… always writes the permissions that you approve to the configuration file (see [packages](#packages)).
The title of each list names the file.

## Fonts

A window draws with the Font keys of its profile, such as `family`, `features`, `symbolMap` and `size`.
Windows of one Afterglow process can show different font families at the same time.
Here a font is the Font keys of a window with the size of the window and the scale of its screen.
Another family, size or scale is another font.
Afterglow loads each font once, and the windows with that font share it.
When no window uses a font, Afterglow frees it after 30 seconds.

The font size actions work on each window. Each window keeps the font family of its profile.

| Action | Result |
| --- | --- |
| `font_bigger`, `font_smaller`, `font_reset` | Change the size of the focused window, by the `Font.sizeStep` of its profile. `font_reset` gives it the size of its profile. |
| `font_bigger_all`, `font_smaller_all` | Change each window from its own size, by `Font.sizeStep` of the configuration file. |
| `font_reset_all` | Gives each window the size of its profile, or `Font.size` of the configuration file. |

## Packages

A profile can turn packages on and off with `Scripts.packages`, and give them options with `Scripts.config`.
As with every map, the map of the profile replaces the map of the configuration file.
A profile reads only `enabled` from each entry of `Scripts.packages`.
The permissions that a package needs are those that the configuration file approved.

The package settings of a window are the entry of the package in `Scripts.config`, `Keybinds.leader` and the key bindings of the commands of the package.
A package runs one instance for each different set of package settings that the windows give it.
A profile instance is an instance other than the instance of the configuration file.

| Windows | Instance |
| --- | --- |
| Windows without a profile, and windows whose profile gives the package the package settings of the configuration file, while the configuration file turns the package on | The instance of the configuration file. It runs while the configuration file turns the package on, also with no window. |
| Windows whose profiles give the package the same package settings, when these differ from those of the configuration file or the configuration file turns the package off | One shared profile instance. It runs while one of these windows is open, and stops 5 seconds after the last one closes. |
| Windows whose profile turns the package off | No instance. |

Each instance sees only its windows, as if they were the whole terminal:

- `ev.terminal` holds only its windows, and their tabs and panes.
- It gets only the events of the panes of its windows. `on_config_changed` and `on_mux_changed` go to each instance.
- The command palette of a window lists the commands of the instances that serve the window. A command run goes to the instance of the window of its pane. A run without a pane goes to the instance of the configuration file. When that instance does not run, it goes to the instance of one of the profiles.
- An effect on a pane of another window fails with the error code `out_of_scope`.
- `new_window` without a pane opens a window with a profile that the instance serves.
- A pane that moves to a window of another instance belongs to the new instance from then on. The new instance gets `on_pane_moved` and no `on_pane_created`. The old instance gets no event for it, and its status and overrides on the pane go away.
- An instance that stops serving a window that stays open loads again. Its docks, overlays and other output in that window go away. When the new load fails, the instance stops, also for the other windows that it served.
- It keeps its stored state in a file of its own. The instance of the configuration file uses the state file of the package, `state/scripts/<id>.json` beside the configuration file. A profile instance uses `state/scripts/scopes/SCOPE/<id>.json`. `SCOPE` is 16 hexadecimal characters that identify its package settings.

A change of the package settings of a profile gives its windows another instance, with another state file. The new instance starts with no stored state, and the old file stays. A profile takes `Keybinds.leader` and the key bindings that it does not set from the configuration file, so a change of these in the configuration file can also give its windows another instance.
All instances share the mux sessions. `on_mux_changed` and `mux_sessions` give every session, and the `mux_` effects act on every session, also on the sessions that windows of other instances show. `open_project`, `open_directory`, `mux_new` and `mux_attach` open windows as they do for every script, with the profile of the project, of the session or of `Window.profile`. The instance sees such a window only when it serves its profile.

A single-file script runs once, with the settings of the configuration file, and sees every window. `afterglow ctl scripts` reports the entry of a profile in `Scripts.config` for a single-file script as unused.

To turn a package on for the windows of one profile, use `afterglow pkg enable ID --profile NAME`.
The profile file must exist. Else the command fails and lists the profiles.
The command writes `enabled` to the profile file, and the approved permissions to the configuration file.
The approval applies to each window that turns the package on, also to windows of the configuration file.
When the profile does not set `Scripts.packages` yet, the command first copies the states of the configuration file into it.
Packages… in a window lists the states of the profile of the window.
It writes `enabled` to the file that gives `Scripts.packages` for the window, and the permissions that you approve to the configuration file.
`afterglow ctl scripts` gives the profiles of each instance (see [diagnostics](SCRIPTING.md#diagnostics)).

## Limits

| Item | Limit |
| --- | --- |
| A profile name | 1 to 64 letters, digits, underscores or hyphens |
| Levels | One. A profile cannot name another profile. |
| Wayland app id | One for each Afterglow process (`--class`). Qt sets it for each process, not for each window, so windows with different profiles have the same app id. |
| Fonts | Each different font in use takes about 3 MiB of memory and 2 MiB of GPU memory, and more when its windows show many different characters. Afterglow frees a font that no window uses after 30 seconds. |
| Packages | Afterglow sets no limit on the number of instances. Each set of package settings in use adds one profile instance. The configuration file adds one more while it turns the package on. Each instance has a Luau state of its own, with its own 16 MiB of VM memory and its own `Scripts.cpuBudget` (milliseconds of CPU time in each second). At these limits, an instance fails or waits as one script does (see [execution limits](SCRIPTING.md#execution-limits)). |
| Mux sessions | A session keeps one profile. Its windows and its programs use it. |

## Troubleshooting

| Problem | Cause and fix |
| --- | --- |
| A notice says `Profile NAME has no file` | A project, a mux session, `Window.profile` or `QuickTerminal.profile` names a profile that has no file, or someone removed the file. The window uses the configuration file. Make the file with `afterglow profile new NAME`, or switch the window to another profile. The window takes the profile when the file is there. |
| `afterglow profile new` or New Profile… says `profile NAME exists` | A file, a link or a directory has the path of the profile. Choose another name, or edit the profile that is there. A link whose target is gone also blocks the name. Open Profile File in a window of the profile makes the target. `afterglow profile remove NAME` removes the link. |
| `afterglow profile new --copy` or New Profile… says `... does not hold a JSON object` | The file of the profile to copy does not parse, or holds no JSON object. Correct the JSON first. |
| A notice names the profile file and ends with `Keeping the current settings` or `Using the defaults` | Afterglow cannot read the file, or it is empty. Correct the line that the notice gives. The windows keep the last values that Afterglow could read, or use the configuration file when there are none. |
| A notice says that the profile sets a key `which has one value for all windows` | Move the key to the configuration file. |
| A notice says `Profile NAME sets Scripts.packages.ID.permissions` | Only the configuration file approves permissions. Remove the field from the profile file, and approve the permissions with `afterglow pkg enable ID --profile NAME`. |
| An effect of a package fails with `out_of_scope` | The effect acts on a pane of a window that the instance does not serve. The profile of that window, or the configuration file for a window without a profile, gives the package other package settings or turns it off. |
| `afterglow ctl scripts` shows a package as `no-window` | The profile file turns the package on, no window of the profile is open, and the configuration file does not run the package. The instance starts when a window of the profile opens. |

## See also

- [Settings and appearance](APPEARANCE.md)
- [Configuration reference](CONFIGURATION.md)
- [Panes and projects](PROJECTS.md)
