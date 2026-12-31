<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Settings and appearance

This page tells users where Afterglow reads its settings, which launch options change them, and how to set fonts, colors, themes, transparency and motion.

## Configuration file

Afterglow reads `$XDG_CONFIG_HOME/phosphor-works/afterglow/config.json`.
The usual path is `~/.config/phosphor-works/afterglow/config.json`.
Afterglow reloads this file when it changes.
A file that cannot be read, does not parse or does not hold a JSON object keeps the current settings.
At the start there are no current settings to keep. Afterglow then uses the defaults, with one difference.
`Scripts.enabled` and `Control.enabled` stay off, because the file can turn them off.
They come on when the file holds a JSON object that does not turn them off. A `-o` option that gives one of them a boolean value still applies.
A file that becomes empty in the meantime keeps them off, because an editor that saves in place empties the file first.
A configuration file that is a symbolic link to a file that does not exist counts as a file that cannot be read.
A file that holds `Terminal.fileTransferPassword` and that other users can read gives a warning. Let only your user read it (`chmod 600`).
A deleted file gives every setting its default one second later, because some editors remove the file before they write it.
A file that becomes empty keeps the current settings, because an editor that saves in place empties the file first.
An empty file counts as a file that cannot be read, also at the start and after `touch`.
Afterglow does not save to it until it holds a JSON object or you delete it.
Delete the file to go back to the defaults.

### A mistake in the file

Each save with a mistake gives one notice with the name of the file and the reason.
For a file that Afterglow cannot read, the notice also gives the line:

`config.json, line 12: a comma is missing. Keeping the current settings.`

This notice comes when the file did not change for one second.
A save in two steps thus gives no notice.

A wrong value keeps the value that is in use, and every other change counts.
At the start there is no value in use, so Afterglow uses the default:

`config.json: Window.padding must be a whole number from 0 to 200. Using the default.`

Afterglow leaves the wrong entry in the file until you correct it or change that setting in Afterglow.
`Scripts.enabled` and `Control.enabled` turn off for a wrong value. Each has a notice of its own, which ends with `It is off now.`
A wrong value of a `-o` option uses the default, but these two turn off.

Reload Config (`reload_config`) shows the notice again.

A second notice lists the parts that Afterglow does not use, such as unknown keys and wrong entries of a list.
The log has all of them.

While the session is locked, both notices wait. After the unlock, they come only for what is still there.

### What the file holds

The file holds only the values that differ from the defaults.
Afterglow does not create it on the first start.
Afterglow creates it when it saves a setting for the first time, for example the shaders that a script package suggests.
The `open_config` action creates a file that holds an empty JSON object if there is no file.
The `open_settings` action, **Open Settings** in the command palette, shows the pages of **Terminal** in Facet, the settings app. Without Facet, it opens the file as `open_config` does.
Only your user can read the file that Afterglow creates.

The [configuration reference](CONFIGURATION.md) lists all keys, defaults and ranges.
Group names and key names are case-sensitive.

```json
{
  "Font": {"size": 12, "antialiasing": "grayscale"},
  "Colors": {"theme": "afterglow-dark"},
  "Terminal": {"shellIntegration": "enabled", "scrollback": 10000},
  "Window": {"padding": 8}
}
```

## Launch options

| Option | Function |
| --- | --- |
| `-o Group.key=value` | Changes one setting for this launch |
| `--config` | Reads another configuration file. Its directory then holds the `themes`, `shaders`, `shader-presets` and `scripts` directories |
| `--class` | Sets the Wayland application ID for window rules |
| `--title` | Sets a fixed window title. Change Window Title (`rename_window`) and `afterglow ctl set-window-title` change it later. |
| `--hold` | Keeps the window open after an `-e` program stops |
| `-e`, `--execute` | Runs the rest of the command line instead of the shell |
| `-d`, `--working-directory` | Starts in the given directory |
| `--quick-terminal` | Shows or hides the quick terminal |
| `--profile NAME` | Opens the window with the [profile](PROFILES.md) `NAME` |
| `--split DIRECTION` | Splits a pane in the running Afterglow (`left`, `right`, `up`, `down` or `auto`). `auto` splits right when the pane is at least as wide as tall, or down otherwise. |
| `--target PANE_ID` | With `--split`, splits pane `PANE_ID` instead of the current or focused pane. |

```sh
afterglow -o Font.size=14 -o Colors.theme=afterglow-light
```

The first three options apply to the complete process.
A launch with these options starts a separate process.
Other launches can use an existing process that runs the same executable file.
A development build or a replacement executable starts a separate process.

## Desktop controls

Tabs, menus, prompts and search use `Phosphor.Style` with colors from `Window.colorScheme`.
By default (`theme`), the window chrome takes the colors of the terminal theme of each window. The chrome and the terminal look like one piece.
When the terminal has the [colors of the shell](#the-default-colors), the chrome takes the same palette from the shell, also with `theme`.
When the terminal has the default colors of KDE Plasma, the chrome follows the Qt platform palette, which has the same color scheme. When a Qt platform theme gives another background, the chrome takes the colors of the terminal.
Two windows with two themes or profiles show two looks at the same time, and a change of the theme changes the chrome at once.
The chrome starts from the [theme roles](SCRIPTING.md#theme-roles) that Agent Fleet uses too. Each text has a contrast of at least 4.5 to 1 on the surface or the row that it sits on.
The focus ring is the cyan of the theme. It has a contrast of at least 3 to 1 on each ground, and it moves until it looks different from the accent and from the red of errors. A tab that you drag over a window shows a color that starts from the magenta of the theme and moves until it looks different from the accent and the focus.
In a dark theme each ground in front is lighter. In a light theme a card is the background of the theme, and the grounds behind it are darker.
In a theme whose foreground has little contrast on its background, the muted text can have the color of the text.
Set `Window.colorScheme` to `system` to follow the active Qt platform palette, which updates when the desktop color scheme changes.
Set it to `auto` to follow the shell of the session. Lambent is a shell that publishes its colors. Under such a shell the chrome takes the palette, the mode and the focus color of the shell. It changes when you apply a new appearance there. With no such shell it takes the default colors of KDE Plasma, as `theme` does. Otherwise it follows the dark or light preference of the system with the built-in Phosphor palettes.
Set it to `dark` or `light` to use a built-in palette directly. The `system`, `dark` and `light` values do not follow the shell, and they keep the default colors of the terminal from it too.
Choose Color Scheme (`choose_color_scheme`) lets you pick one from the command palette and writes `Window.colorScheme` to the configuration file.
What is new (`whats_new`) opens the bundled release notes (`data/whatsnew.json`) in a dialog. On the first start after an update, a non-modal toast announces the new version without taking keyboard focus. `What is new` keeps a `New` detail in the command palette until you open it. Afterglow stores seen and notified versions in `$XDG_STATE_HOME/phosphor-works/afterglow/whatsnew.json`.

### Interface font

The tabs, menus, prompts and search use the interface font of your desktop. Afterglow has no setting for it. The font comes from the first of these that gives one:

1. The shell of the session. Lambent publishes its interface font.
2. The desktop: the general font of KDE Plasma, or the font that the platform theme of Qt gives.
3. Manrope, which Afterglow brings.

Afterglow skips a family that is not installed or that has no letters, such as an icon font. All windows follow a change of the font at once, also with a color theme of your own. After you install a new font, start Afterglow again before it can use the font.

The terminal has separate settings for its [fonts](#fonts) and colors.

### Corners, density, animations and text size

The tabs, menus, prompts and search also take their corner radius, their density, their animations and their text size from your desktop. Afterglow has no settings for them. All windows follow a change at once, also with a color theme of your own.

| Value | From the shell of the session | With KDE Plasma and no such shell | With neither |
| --- | --- | --- | --- |
| Corner radius | The radius of the bar. The corners of the smaller parts follow it | The default | 16 pixels |
| Density | Comfortable or compact. The rows of a menu keep their height | The default | Comfortable |
| Animations | On or off | Off when the animation speed is set to instant | On |
| Text size | The text size of the shell, from 90 to 115 percent | The size of the general font. 10 points are 100 percent, and the limits are the same | 100 percent |

With the animations off, the tabs and the menus move to their places at once. Colors and opacities still fade.
The `Animation` settings are separate. They control the terminal itself, such as the cursor, the scrolling and the transitions of the panes and the tabs. `Window.tabBarHeight` sets the height of the tab bar in each density.

## Fonts

| Setting | Default | Function |
| --- | --- | --- |
| `Font.family` | empty | Font family of regular text. Empty uses the desktop's fixed-width font. |
| `Font.size` | 0 | Size in points, from 4 to 96. 0 uses the size of the desktop's fixed-width font. |
| `Font.features` | `calt`, `liga` | OpenType features in HarfBuzz syntax |
| `Font.fallbackFamilies` | empty | Families that supply missing characters before the system fallback |
| `Font.symbolMap` | empty | Families for codepoint ranges, such as Nerd Font symbols |

If the family is not installed, fontconfig selects the nearest match.
Without a desktop font setting, Afterglow uses the `monospace` alias at 11 points.
A [profile](PROFILES.md) can give its windows other Font keys, such as another family.

### Font size of a window

The font size actions change one window, as in Kitty, Ghostty and WezTerm. Separate actions change every window.

| Action | Default keys | Result |
| --- | --- | --- |
| `font_bigger`, `font_smaller` | Ctrl+= or Ctrl++, Ctrl+- | Changes the size of the focused window by `Font.sizeStep` points |
| `font_reset` | Ctrl+0 | Gives the focused window the size of all windows again |
| `font_bigger_all`, `font_smaller_all` | Ctrl+Alt+= or Ctrl+Alt++, Ctrl+Alt+- | Changes the size of every window by `Font.sizeStep` of the configuration file. A window that opens later takes the new size. |
| `font_reset_all` | Ctrl+Alt+0 | Gives every window `Font.size` again |

A window that you did not change follows the size of all windows.
A change of `Font.size` in the configuration file changes the size of all windows, and a window with a size of its own keeps that size.
A window whose [profile](PROFILES.md) sets `Font.size` has that size of its own. `font_reset` and `font_reset_all` give it the size of its profile again. `font_bigger_all` and `font_smaller_all` change it from its own size.
The size actions never change the font family of a window.
`afterglow ctl set-font-size` changes the window of a pane, and `afterglow ctl set-font-size --all` changes every window.
Afterglow draws the characters in the table below itself, so that they fill the cell and join the next cell.
`Font.symbolMap` does not change these characters.
The font draws the other characters of these blocks, such as the pictures and the digits.

| Characters | Code points |
| --- | --- |
| Box drawing and block elements | U+2500 to U+259F |
| Braille patterns | U+2800 to U+28FF |
| Powerline separators | U+E0B0 to U+E0BF |
| Sextants, smooth mosaics and triangles | U+1FB00 to U+1FB6F, U+1FB9A to U+1FB9F |
| Eighth blocks, quarter blocks, third blocks and half shades | U+1FB70 to U+1FB92, U+1FB94, U+1FBCE, U+1FBCF, U+1FBE4 to U+1FBE7 |
| Diagonal box drawing | U+1FBA0 to U+1FBAE, U+1FBD0 to U+1FBDF |
| Separated quadrants and sextants | U+1CC21 to U+1CC2F, U+1CE51 to U+1CE8F |
| Octants | U+1CD00 to U+1CDE5 |
| Sixteenth blocks and partial quarter blocks | U+1CE90 to U+1CEAF |

## Font rendering

| Setting | Values | Default |
| --- | --- | --- |
| `Font.antialiasing` | `desktop`, `grayscale`, `none`, `rgb`, `bgr` | `desktop` |
| `Font.hinting` | `desktop`, `none`, `light`, `full` | `desktop` |
| `Font.gamma` | 0.5–3.0 | 1.0 |

The value `desktop` follows the configuration of fontconfig, which the font settings of KDE Plasma write.
Without a setting there, Afterglow uses grayscale edges and light hinting. Only a change of `~/.config/fontconfig/fonts.conf` applies at once.
`Font.antialiasing=none` gives monochrome glyph edges.
Light hinting aligns glyphs vertically. Full hinting aligns both axes.
RGB and BGR refer to the horizontal order of display subpixels.
Select the order that agrees with your display.

```sh
afterglow -o Font.antialiasing=rgb -o Font.gamma=1.2
```

Subpixel modes use separate filtered coverage for each color channel.
When shaders are active or the window is transparent, Afterglow changes to grayscale text automatically.
Pane effects are shaders. They run while a pane is remote (`afterglow ssh`) or in another context.
Such a pane makes all text in its window grayscale.
Overlay fades are also shaders. While an overlay fades in or out, all text in its window is grayscale.
A transparent pane background also uses grayscale text.
An opaque window without shaders can use subpixel text again.
Grayscale can give better results when the compositor scales or rotates the output.

Gamma changes glyph coverage with `coverage^(1/gamma)`.
It does not change display gamma or scene color space.
Higher values make antialiased edges stronger. A value of 1.0 keeps the standard coverage.
Monochrome edges remain binary. Color emoji keep their original pixels.
Procedural box and powerline shapes use their own antialiasing with coverage gamma.
Qt Quick renders the controls separately from terminal cells.

## Themes

### The default colors

With an empty `Colors.theme`, the colors of the terminal follow the desktop. Afterglow uses the first of these sources that is available:

1. The colors that the shell of the session publishes, such as Lambent. The terminal changes when the shell changes between light and dark, and programs keep running.
2. The color scheme of KDE Plasma, such as Breeze Dark. The terminal changes when you select another scheme, and programs keep running.
3. The light or dark preference of the system, on another desktop or when Afterglow cannot read the color scheme. The colors are those of `afterglow-light`, with a palette that is easier to read, or of `afterglow-dark`. A system with no preference gets the dark colors.

These are the colors that come from the shell:

| Color | From the shell |
| --- | --- |
| Background, text | The background and the text of a window, as in the title bars of Phosphor |
| Cursor | The focus color |
| Selection | A tint of the accent color, with the text color |
| Frame of the active pane | The accent color |
| Palette entries 0 to 15 | The palette of `phosphor-dark` or `phosphor-light` |

These are the colors that come from the color scheme of KDE Plasma:

| Color | From the color scheme |
| --- | --- |
| Background, text, cursor, selection | The colors of a [`plasma` theme](#the-desktop-color-scheme) |
| Frame of the active pane | The accent color |
| Palette entries 0 to 15 | The palette of `afterglow-dark` or `afterglow-light`, after the brightness of the background |

Afterglow takes them when `XDG_CURRENT_DESKTOP` names KDE and the color scheme sets a background and a text color.

A palette color that has too little contrast on the background moves toward white or black. This applies to the colors of the shell, of KDE Plasma and to the light default colors.
Each color then has a contrast of at least 4.5 to 1. The gray for hints has 3 to 1. This gray is bright black on a dark background, and bright white on a light one.
Black stays as it is on a dark background, because programs use it as a background.
When the shell takes its colors from the wallpaper, the terminal has those colors too.

Your choices win over the desktop, in this order:

1. The colors that a program or `afterglow ctl set-colors` gives a pane. Each one stays until a program, `afterglow ctl set-colors --reset` or a reset of the terminal gives back the configured color.
2. `Colors.focusFrame`, for the frame of the active pane. It also wins over a theme.
3. The theme in `Colors.theme`, from the command line, the [profile](PROFILES.md) or the configuration file. Nothing comes from the shell then.
4. Your own `background`, `foreground` or `palette` in `Colors`. One of them turns off the colors of the desktop, because the other colors need not suit yours. The built-in dark colors fill the rest.
5. Your other colors in `Colors`, one by one. The two cursor colors go together. The two selection colors do too, and so do the three search colors.
6. The shell.
7. The color scheme of KDE Plasma.
8. The light or dark preference of the system.

`Window.colorScheme` also decides about the default colors:

| Value | Default colors of the terminal |
| --- | --- |
| `theme`, `auto` | The shell, then KDE Plasma, then the preference of the system |
| `system` | KDE Plasma, then the preference of the system |
| `dark`, `light` | The dark or the light colors |

To keep the dark colors on each desktop, set `Colors.theme` to `afterglow-dark`.
To go back to the default colors, choose Desktop colors in Choose Theme, or remove `Colors.theme`.
A profile with an empty `Colors.theme` uses the default colors, also when the configuration file has a theme.
A [mux session](MUX.md) that `afterglow mux new` or `afterglow mcp` starts has the dark colors until a window shows it. It then takes the colors of the window.

### Theme files

`Colors.theme` selects a theme. A theme replaces each color that it sets, except `Colors.focusFrame`.
Colors that it leaves out keep their `Colors` values, except the divider and popup border colors.
A theme without a divider color gets one a fifth of the way from its background color to its text color.
A theme without a popup border color gets the color halfway from its background color to its text color.
A theme that sets `focusFrame` gives the [active pane](#the-active-pane) that color. Of the supplied themes, only the Afterglow and Phosphor themes set it.
With a theme, `Colors.divider` and `Colors.popupBorder` are not used.
Without a theme file, Afterglow derives an empty `Colors.divider` and `Colors.popupBorder` in the same way, from `Colors.background` and `Colors.foreground`.

Afterglow first searches the `themes` directory beside the configuration file, normally `$XDG_CONFIG_HOME/phosphor-works/afterglow/themes`.
With `--config DIR/config.json`, it searches `DIR/themes` instead.
It then searches `phosphor-works/afterglow/themes` in each XDG data directory, starting with `~/.local/share`.
It then searches the supplied themes in the table below.
Last, it searches the themes that other terminals installed:

| Terminal | Directories | File |
| --- | --- | --- |
| Ghostty | `~/.config/ghostty/themes`, then `ghostty/themes` in each XDG data directory | `NAME` |
| Kitty | `~/.config/kitty/themes` | `NAME.conf` |
| Konsole | `konsole` in each XDG data directory | `NAME.colorscheme` |

An installed theme works by its name alone, for example `"Catppuccin Mocha"` from Ghostty or `Breeze` from Konsole.
An Afterglow theme with the same name comes first.

Choose Theme (`choose_theme`) lists Desktop colors, the [default](#the-default-colors), and then the themes of these directories by name. The current one is marked, and you can type to filter the list.
It is in the Config submenu of the context menu and in the command palette, and it has no default key.
The theme that you choose replaces `Colors.theme` in the configuration file, also a `light:NAME,dark:NAME` value, and every window takes it.
A `-o Colors.theme=NAME` option on the command line keeps winning over the file.
The list has the files that end in `.json`, `.conf` or `.colorscheme`, and the files with no ending, as Ghostty names its themes.
An `afterglow` binary in a build directory searches the themes of its source tree before the XDG data directories.

| Family | Themes |
| --- | --- |
| Afterglow | `afterglow-dark`, `afterglow-light` |
| Phosphor | `phosphor-dark`, `phosphor-light` |
| Ayu | `ayu-dark`, `ayu-mirage`, `ayu-light` |
| Catppuccin | `catppuccin-mocha`, `catppuccin-macchiato`, `catppuccin-frappe`, `catppuccin-latte` |
| Dracula | `dracula` |
| Everforest | `everforest-dark`, `everforest-light` |
| GitHub | `github-dark`, `github-light` |
| Gruvbox | `gruvbox-dark`, `gruvbox-light` |
| Kanagawa | `kanagawa-wave`, `kanagawa-dragon`, `kanagawa-lotus` |
| Monokai | `monokai` |
| Nord | `nord`, `nord-light` |
| One | `one-dark`, `one-light` |
| Rosé Pine | `rose-pine`, `rose-pine-moon`, `rose-pine-dawn` |
| Solarized | `solarized-dark`, `solarized-light` |
| Tokyo Night | `tokyonight-night`, `tokyonight-storm`, `tokyonight-moon`, `tokyonight-day` |

The third-party palettes come from [iTerm2-Color-Schemes](https://github.com/mbadolato/iTerm2-Color-Schemes) under the MIT license.
Supported formats are Afterglow JSON, Ghostty themes, Kitty themes and Konsole color schemes.
Afterglow reads its `Foreground`, `Background`, `Color0` to `Color7` and `Color0Intense` to `Color7Intense` colors.
The intense colors are palette entries 8 to 15.
Afterglow has no counterpart for the faint and intense text colors, the wallpaper or the opacity of a Konsole color scheme.
An Afterglow JSON theme is one object with color keys.
The keys are `foreground`, `background`, `cursor`, `cursorText`, `selectionForeground`, `selectionBackground`, `divider`, `popupBorder` and `focusFrame`.
`searchMatch`, `searchCurrentMatch`, `searchMatchText`, `visualBell`, `visualBellIntensity` and `palette` are also keys.
A color key can have `-` or `_` between its words, in any mix of upper and lower case.
An example is `popup-border` in a Ghostty theme.
Afterglow logs other keys in a JSON theme.
The colors in a theme have the forms of [color values](#color-values).

Use a value like this to follow the desktop preference with two themes of your own:

```json
{"Colors": {"theme": "light:afterglow-light,dark:nord"}}
```

### The desktop color scheme

Use `plasma:NAME` to take colors from the desktop color scheme:

```json
{"Colors": {"theme": "plasma:nord"}}
```

| Color | From the Plasma color scheme |
| --- | --- |
| Background | View background (`[Colors:View] BackgroundNormal`) |
| Text | View text (`[Colors:View] ForegroundNormal`) |
| Selection | Selection background and text (`[Colors:Selection]`) |
| Cursor | Focus decoration, the accent color (`[Colors:View] DecorationFocus`) |
| Text under the cursor | View background |
| Divider | Derived from the background and the text |
| Popup border | Derived from the background and the text |
| Frame of the active pane | Theme `NAME` |
| Palette entries 0 to 15 | Theme `NAME` |

`plasma` without a name takes the palette and the frame color from `afterglow-dark` for a dark color scheme, and from `afterglow-light` for a light one.
Afterglow reads `kdeglobals` in the XDG configuration directories, as Plasma does.
When `kdeglobals` names a color scheme and does not set a color, the color comes from the file `color-schemes/NAME.colors` in the XDG data directories.
On another desktop, or for a color that neither file sets, the colors come from the application palette.
`afterglow mux new` has no application palette. There, such a color stays the color of the theme (see [the mux daemon](MUX.md#environment)).
Afterglow applies a new color scheme while it runs.
Each half of a `light:` and `dark:` value can also be a `plasma:` value.

A theme value can also be a file path. Either half of a `light:` and `dark:` value can be a path.
A relative path starts at the directory of the configuration file.
Afterglow monitors that path for changes, including deletion and replacement.
A theme file that does not parse keeps its last colors until it parses again.

## Color values

A color in `Colors` or in a theme has one of these forms:

| Form | Example | Values |
| --- | --- | --- |
| A hexadecimal color | `#1e1e2e`, `#fff` | `#rgb`, `#rrggbb`, `#rrrgggbbb` or `#rrrrggggbbbb`. `#fff` is white. A theme, but not `Colors`, can leave out the `#` of six digits. |
| An X11 color name | `red`, `dark slate gray` | A name from the X11 color list that Kitty reads, in any mix of upper and lower case. Newer CSS names, such as `teal` and `lime`, are not in it. |
| `rgb:r/g/b` | `rgb:ff/80/00` | 1 to 4 hexadecimal digits for each channel. |
| `rgbi:r/g/b` | `rgbi:1/0.5/0` | A number from 0 to 1 for each channel. |
| `oklch(L C H)` | `oklch(0.7 0.1 200)` | L is the lightness, C is the chroma and H is the hue. |
| `lab(L a b)` | `lab(50 60 40)` | CIE LAB with a D50 white point. L is the lightness. a goes from green to red, and b from blue to yellow. |

A Konsole color scheme or `kdeglobals` can also write `R,G,B`, with each part from 0 to 255.
A part outside this range makes the color invalid. Afterglow ignores a fourth part, which is an alpha.
Afterglow ignores spaces before and after a color.

[OKLCH](https://www.w3.org/TR/css-color-4/#ok-lab) and [CIE LAB](https://www.w3.org/TR/css-color-4/#cie-lab) are color spaces from CSS Color 4.
A step of the same size in their values looks like a change of about the same size.
The chroma is how much color there is.
The three values of `oklch` and `lab` can have spaces or commas between them. The value `none` is 0.
These are the ranges of the values:

| Value | Range | Outside the range |
| --- | --- | --- |
| `rgbi` channel | 0 to 1 | The nearest limit. |
| `oklch` L | 0 to 1, or 0% to 100% | The nearest limit. |
| `oklch` C | 0 to about 0.4, or a percentage of 0.4 | A negative C is 0. A C larger than 4 is 4. |
| `oklch` H | Degrees, or a number with the unit `deg`, `rad`, `grad` or `turn` | H counts modulo 360 degrees. |
| `lab` L | 0 to 100, or 0% to 100% | The nearest limit. |
| `lab` a and b | About -125 to 125, or a percentage of 125 | If a or b is outside -1000 to 1000, Afterglow decreases both until the larger is 1000, and keeps their ratio. |

Afterglow converts an OKLCH or LAB color to sRGB with 8 bits for each channel.
A color outside sRGB gets the [gamut mapping of CSS Color 4](https://www.w3.org/TR/css-color-4/#css-gamut-mapping).
This mapping decreases the chroma of the color, and it keeps almost the same lightness and hue.
Kitty themes that use these forms work in Afterglow.
Some of their colors are not the same as in Kitty. See [color escape codes](COMPATIBILITY.md#color-escape-codes-and-pointer-shapes).

A color in `Colors` or in a theme has no alpha. Afterglow does not accept an eight-digit value such as `#1e1e2eff`.
It also does not accept `transparent`, in any spelling.
Afterglow ignores an alpha in an OKLCH or LAB color, written as `/ 0.5` or as a fourth value, as Kitty does.

## Transparency

| Setting | Default | Function |
| --- | --- | --- |
| `Window.backgroundOpacity` | 1.0 | Opacity of the default background, from 0.05 to 1.0. Text stays opaque. |
| `Window.blur` | `false` | Blurs the content behind a translucent background. This needs a compositor with the `ext-background-effect-v1` protocol, for example KWin 6.7 or later, or Phosphor. On other compositors, the background stays translucent and has no blur. Afterglow does not use the older `org_kde_kwin_blur` protocol. |

## Motion

| Setting | Default | Function |
| --- | --- | --- |
| `Animation.cursor` | `true` | The cursor glides between cells |
| `Animation.scroll` | `true` | Scrolling eases instead of jumping by rows |

`Animation.cursorCurve` and `Animation.scrollCurve` take a Phosphor curve spec, as `Animation.splitCurve` does.

An [overlay](SCRIPTING.md#overlays), a program that runs over a pane, fades in and out through `Shaders.overlayTransition`.
`Animation.overlayCurve` and `Animation.overlayDuration` set the fade.
The fade stops the first time that it reaches its target. A curve that overshoots, such as a spring, does not bounce back.

## The active pane

In a tab that shows two or more panes, two marks show which pane takes the keys. A frame is around the active pane, and the other panes are faded.

| Setting | Default | Function |
| --- | --- | --- |
| `Window.focusFrameWidth` | 2 | Width of the frame in logical pixels, from 0 to 20. A value of 0 shows no frame. |
| `Colors.focusFrame` | `""` | Color of the frame. It replaces the color of the theme. |
| `Colors.unfocusedDim` | -1 | Opacity of the layer that fades the other panes, from 0 to 1. The default of -1 uses 0.25 with a limit. A value of 0 turns the fade off. |

With an empty `Colors.focusFrame`, the colors of the terminal decide the color of the frame:

| Colors | Frame |
| --- | --- |
| The colors of the shell | The accent color of the shell |
| The colors of KDE Plasma, with an empty `Colors.theme` | The accent color of the color scheme |
| The dark default colors, `afterglow-dark` or `phosphor-dark` | `#3b82f6` |
| The light default colors, `afterglow-light` or `phosphor-light` | `#2563eb` |
| Another theme that sets `focusFrame` | The color of the theme |
| Another theme without `focusFrame`, or no theme and your own `background`, `foreground` or `palette` in `Colors` | The accent color of the window chrome, which `Window.colorScheme` selects |

A `plasma:NAME` theme uses the frame color of the theme `NAME`.
`plasma` alone uses the frame color of `afterglow-dark` or `afterglow-light`.

The frame is in the padding of the pane. It covers no text, and it does not change the number of columns or rows.
For this reason, it is never wider than `Window.padding`. With a padding of 0, no frame shows.
A pane that shows alone has no frame. A zoomed pane shows alone.
A window without the keyboard focus shows no frame. The frame fades out while the pane overview opens.
With `Window.paneTitles`, the edge of the title of the active pane has the color of the frame.

The layer over the other panes has the color behind everything in the window chrome, which `Window.colorScheme` selects.
With the default `theme`, this color comes from the terminal theme. The panes of a light theme stay light.
With a dark theme, it is the background color of the theme, so only the text fades.
If that color is closer to the text of a pane than to its background, the layer has the background color of the pane.
This occurs with a light chrome over a dark pane, or with a dark chrome over a light pane. Then only the text fades.
The layer also makes a translucent pane more opaque (`Window.backgroundOpacity`).

The fade decreases the contrast of the text, so the default has a limit.
If normal text in a faded pane would have a contrast of less than 3:1 with its background, Afterglow makes the fade weaker.
Solarized Light and Tokyo Night Day are such themes. If a theme gives normal text less than 3:1, the pane does not fade.
The limit applies to normal text, not to text in the colors of the palette. It does not include the transparency of a pane.
A value from 0 to 1 in `Colors.unfocusedDim` applies exactly, with no limit.

A pane effects shader draws its line for a remote host, another user or a container over the frame.
If a pane shader marks the active pane, set `Window.focusFrameWidth` to 0. Then only the mark of the shader shows.

## Pane headers and drag transitions

`Window.paneHeaders` shows a compact header bar above each visible pane.

| Setting | Default | Function |
| --- | --- | --- |
| `Window.paneHeaders` | `never` | When compact pane header bars show: `auto` for tabs with two or more panes, `always` for every tab, or `never` to hide them. |
| `Window.paneHeaderHeight` | 30 | Height of compact pane header bars in logical pixels, from 24 to 48. |

When a pane shows a header bar, its floating `Window.paneTitles` title stays hidden.
Pane Headers (`toggle_pane_headers`) shows or hides header bars for the current window.

Each header shows the active marker, status or terminal icon, title, working directory, context chip, and maximized chip.
Header buttons run `split_auto`, `toggle_pane_zoom`, `move_pane_to_tab`, `move_pane_to_window`, and `close_pane`.
Click a header to focus its pane. Double-click a header to rename its pane.
Drag a header over another pane to split beside it or swap panes in the same tab.
Drag a header to a tab bar to make it a tab, or outside the window to detach it.
Drag a non-current single-pane tab over the pane area to dock it beside a pane in the current tab.
Drag a single-pane tab onto another window's pane area to dock it as a split.
Drag a tab onto another window's tab bar to insert it at that slot.

## Popup overlays

A [popup overlay](SCRIPTING.md#popups) takes a part of the pane, and the pane stays visible around it.

| Setting | Default | Function |
| --- | --- | --- |
| `Colors.popupDim` | 0.35 | Opacity of a black layer over the pane around a popup, from 0 to 1. A value of 0 turns the darkening off. |
| `Colors.popupBorder` | `""` | Color of the popup's border line. An empty value uses the color halfway from the background color to the text color. A theme replaces it, as described in [Themes](#themes). |
| `Window.popupCorners` | `rounded` | Corners of the popup's border: `rounded` or `square`. |

The title in the border uses the text color.

## See also

- [Shaders](SHADERS.md) for audio, history and visual effects.
- [Bidirectional text](BIDI.md) for text direction settings.
