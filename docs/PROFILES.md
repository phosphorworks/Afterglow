<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Profiles

This page tells users how a profile gives one window settings of its own, and which settings it can change.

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
`afterglow ctl profiles` lists the names.

A window with a profile reads its settings in this order. Each one replaces the one before it.

1. The configuration file.
2. The profile file.
3. The `-o` options of the process.
4. The changes of the window at run time: `afterglow ctl set-colors`, `set-opacity` and `set-font-size`, and the font size actions.

A reload of the configuration file or of the profile keeps the opacity of `set-opacity`.
`afterglow ctl set-colors --reset`, `set-opacity --reset` and `font_reset` give back the values of the profile.

A map or a list in a profile replaces the value of the configuration file. It does not merge with it.
A profile that sets `Terminal.env`, `Shaders.params` or `Keybinds.bindings` must repeat the entries of the configuration file that it keeps.

All windows with the same profile share one set of settings.
A window without a profile uses the configuration file alone.

## Settings that a profile can set

The Scope column of the [configuration reference](CONFIGURATION.md) gives the scope of each key.
A profile can set the keys with the scope `window`.
A key with the scope `app` has one value for all windows.
The table gives examples.

| Scope | Example keys |
| --- | --- |
| `window` | `Colors.theme`, `Font.family`, `Font.size`, `Window.padding`, `Terminal.env`, `Mouse.momentumScroll`, `Keybinds.bindings`, `Shaders.window` |
| `app` | `Window.profile`, `Window.restoreAfterLogout`, `Terminal.sshControlPersist`, `Shaders.compute`, the `Control`, `Mcp`, `Notifications` and `QuickTerminal` keys |

| A profile sets | Result |
| --- | --- |
| A key with the scope `window` | The windows of the profile use the value of the profile. |
| A key with the scope `app` | Afterglow ignores it, and the problem list names it. |
| `Scripts.config` or `Scripts.packages` | Afterglow ignores it, and the problem list names it. |
| An unknown key or a value that is not valid | Afterglow ignores it, as in the configuration file, and the problem entry starts with `Profile NAME`. |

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
`--profile` is not for `--quick-terminal` or for the window of a mux session.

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

A window keeps its profile until it closes.
A pane that moves to another window takes the settings of that window.
The environment variable `AFTERGLOW_PROFILE` of a new pane holds the name of the profile of its window. A pane that moves keeps the value of its start.
A window without a profile gives its panes no `AFTERGLOW_PROFILE`.
The pane objects of `afterglow ctl ls --json` and of the control socket have the field `profile`, which is empty for no profile.
The window objects of the state of scripts have it too.

Afterglow saves the profile of each window in a project and in the restore after a logout.
A window of a mux session uses the configuration file, and keeps the profile of its project for the next save.

## Change a profile

Open Profile File (`open_profile`) in the Config submenu of the context menu opens the profile file of the window.
When the file does not exist, Afterglow makes a file with an empty JSON object.
Only your user can read the file that Afterglow makes.

Afterglow reloads a profile file when it changes, as it does for the configuration file.
Reload Config (`reload_config`) reads the profile files too.

Choose Theme… and Use Package Shaders write to the file that gives the key for the window.
When the profile file sets the key, they write to the profile file. Else they write to the configuration file.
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

## Limits

| Item | Limit |
| --- | --- |
| A profile name | 1 to 64 letters, digits, underscores or hyphens |
| Levels | One. A profile cannot name another profile. |
| Fonts | Each different font in use takes about 3 MiB of memory and 2 MiB of GPU memory, and more when its windows show many different characters. Afterglow frees a font that no window uses after 30 seconds. |
| Packages | A profile cannot turn packages on or off, or give them a config. |
| Mux sessions | The window of a mux session uses the configuration file. |

## Troubleshooting

| Problem | Cause and fix |
| --- | --- |
| A notice says `Profile NAME has no file` | A project, `Window.profile` or `QuickTerminal.profile` names a profile that has no file. The window uses the configuration file. Make the file. The window takes the profile when the file is there. |
| A notice says `Keeping the last settings of profile NAME` | The profile file does not parse. Correct the JSON. The windows keep the last values that parsed. |
| A notice says that the profile sets a key `which has one value for all windows` | Move the key to the configuration file. |

## See also

- [Settings and appearance](APPEARANCE.md)
- [Configuration reference](CONFIGURATION.md)
- [Panes and projects](PROJECTS.md)
