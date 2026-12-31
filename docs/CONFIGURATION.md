<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Configuration reference

This reference lists each configuration key of Afterglow with its default, its range or choices and its meaning, for users who edit the configuration file. `tools/generate-reference.py` generates this document from the runtime Phosphor schema. Group and key names are case-sensitive. See [appearance](APPEARANCE.md) for configuration loading and examples.

## Values

A number outside the listed range, a fraction for an integer key, text that is not a number and an invalid enum choice are [wrong values](APPEARANCE.md#a-mistake-in-the-file). The description of Font.size gives 0 or less a meaning of its own. The description of Colors.unfocusedDim does the same for -1 or less. Where an empty string has a special meaning, the description says so. Omitted values use defaults.

A color in `Colors` and in `Mux.agentColor` has one of the forms of [color values](APPEARANCE.md#color-values), such as `#1e1e2e`, `red` or `oklch(0.7 0.1 200)`.

## Scope

The Scope column tells where a key applies. A `window` key has a value for each window, and a [profile](PROFILES.md) can set it. An `app` key has one value for all windows of an Afterglow process, and only the configuration file and `-o` set it. A profile that sets an `app` key gets an entry in the problem list, and Afterglow ignores the key.

A map or a list in a profile replaces the value of the configuration file. It does not merge with it. A profile that sets `Terminal.env`, `Shaders.params`, `Keybinds.bindings`, `Scripts.config` or `Scripts.packages` must repeat the entries of the configuration file that it keeps.

A profile reads only `enabled` from each entry of `Scripts.packages`. Only the configuration file approves the permissions of a package. A `permissions` field in a profile gets an entry in the problem list.

## Animation

| Key | Default | Range or choices | Scope | Meaning |
| --- | --- | --- | --- | --- |
| `bellCurve` | `"spring:14,1"` |  | window | Curve of the visual bell fade, in the splitCurve format. |
| `bellDuration` | `150` | 16–5000 | window | Duration of the visual bell fade in milliseconds for curves other than springs. |
| `contextDuration` | `1000` | 16–5000 | window | Milliseconds that Shaders.paneEffects takes to show that the shell of a pane moved to another host, user or container. |
| `cursor` | `true` |  | window | Animate cursor movement between cells. |
| `cursorCurve` | `"spring:48,1"` |  | window | Curve of cursor motion between cells, in the splitCurve format. |
| `cursorDuration` | `150` | 16–5000 | window | Duration of cursor motion in milliseconds for curves other than springs. |
| `overlayCurve` | `"0.4,0,0.2,1"` |  | window | Curve of the fade of an overlay over its pane (Shaders.overlayTransition), in the splitCurve format. The fade stops the first time that it reaches its target. A curve that overshoots does not bounce back. |
| `overlayDuration` | `180` | 16–5000 | window | Duration of the fade of an overlay (Shaders.overlayTransition) in milliseconds for curves other than springs. |
| `overviewCurve` | `"spring:12,0.82"` |  | window | Curve of the pane overview motion, in the splitCurve format. The default spring overshoots slightly. |
| `overviewDuration` | `450` | 16–5000 | window | Duration of pane overview motion in milliseconds for curves other than springs. |
| `paneEffectDuration` | `420` | 16–5000 | window | Milliseconds that a pane takes to open or close in Shaders.paneEffects. |
| `scroll` | `true` |  | window | Animate scrolling between rows. |
| `scrollCurve` | `"spring:26,1"` |  | window | Curve of scroll motion, in the splitCurve format. |
| `scrollDuration` | `150` | 16–5000 | window | Duration of scroll motion in milliseconds for curves other than springs. |
| `splitCurve` | `"spring:22,1"` |  | window | Curve of split animations, as a Phosphor curve spec. Use a spring such as spring:22,1 (angular frequency, damping ratio), a cubic Bezier such as 0.2,0,0,1, or a named easing such as elastic-out. An invalid spec is a wrong value, which keeps the curve in use. |
| `splitDuration` | `250` | 16–5000 | window | Duration of split animations in milliseconds for curves other than springs, which settle by themselves. |
| `splits` | `true` |  | window | Animate split opening, closing and resizing. It also controls the open and close animations and the mark of a pane that is away from here in Shaders.paneEffects. |
| `tabCurve` | `"spring:13,0.9"` |  | window | Curve of tab switches (Shaders.tabTransition), in the splitCurve format. |
| `tabDuration` | `400` | 16–5000 | window | Duration of tab switches in milliseconds for curves other than springs. |

## Audio

| Key | Default | Range or choices | Scope | Meaning |
| --- | --- | --- | --- | --- |
| `enabled` | `true` |  | app | Analyze system playback through PipeWire when a visible shader requests audio. |
| `extraSmoothing` | `0.2` | 0–0.95 | app | Part of the previous spectrum kept on each update, after noise reduction. A value of 0 turns it off. |
| `framerate` | `60` | 30–144 | app | Spectrum updates per second. |
| `higherCutoff` | `10000` | 1000–20000 | app | Highest analyzed frequency in hertz. |
| `inputSource` | `"auto"` |  | app | PipeWire node name or serial for capture. The auto value, or an empty value, follows the default output. |
| `lowerCutoff` | `50` | 20–500 | app | Lowest analyzed frequency in hertz. |
| `smoothing` | `65` | 0–100 | app | Noise reduction of the spectrum analyzer. A value of 0 is fast and jumpy. 100 is slow and smooth. |

## Colors

| Key | Default | Range or choices | Scope | Meaning |
| --- | --- | --- | --- | --- |
| `background` | `"#1c1c1c"` |  | window | Default background color. An empty value uses the default. With an empty Colors.theme, a color here turns off the colors of the desktop. |
| `boldIsBright` | `false` |  | window | Use bright colors 8–15 for bold text with colors 0–7. |
| `cursor` | `""` |  | window | Cursor color. An empty value uses the foreground. |
| `cursorText` | `""` |  | window | Text color under a block cursor. An empty value uses the background. |
| `divider` | `""` |  | window | Color of the dividers between panes. An empty value uses the color a fifth of the way from the background color to the text color. A theme replaces it. A theme without a divider color gets the color a fifth of the way from its background color to its text color. |
| `focusFrame` | `""` |  | window | Color of the frame around the active pane of a split, and of the edge of its title. It replaces the color of the theme and of the shell. An empty value uses the color of the theme, the accent of the shell with the colors of the shell, or blue with the default colors. Other colors without a frame color use the accent color of the window chrome (see Window.colorScheme). Window.focusFrameWidth sets the width. |
| `foreground` | `"#d8d8d8"` |  | window | Default text color. An empty value uses the default. With an empty Colors.theme, a color here turns off the colors of the desktop. |
| `minimumContrast` | `1` | 1–21 | window | Minimum contrast ratio between text and its background. Afterglow changes the color of text with less contrast. A value of 1 keeps every color. A value of 4.5 is the WCAG AA level for normal text. |
| `palette` | `["#1c1c1c", "#cc5555", "#55cc55", "#cdcd55", "#5455cb", "#cc55cc", "#7acaca", "#cccccc", "#555555", "#ff5555", "#55ff55", "#ffff55", "#5555ff", "#ff55ff", "#55ffff", "#ffffff"]` |  | window | The 16 ANSI colors, from black to bright white. With fewer than 16, the others use the default. With more, Afterglow uses the first 16. An entry that is not a color uses the default. With an empty Colors.theme, a color here turns off the colors of the desktop. |
| `popupBorder` | `""` |  | window | Color of the border around a popup overlay. An empty value uses the color halfway from the background color to the text color. A theme replaces it. A theme without a popup border color gets the color halfway from its background color to its text color. |
| `popupDim` | `0.35` | 0–1 | window | Opacity of a black layer over the pane around a popup overlay. The popup and its border stay as they are. A value of 0 turns the darkening off. |
| `searchCurrentMatch` | `"#ff8c42"` |  | window | Background color of the current search match. An empty value uses the default. |
| `searchMatch` | `"#e5c07b"` |  | window | Background color of search matches. An empty value uses the default. |
| `searchMatchText` | `"#101010"` |  | window | Text color of search matches. An empty value uses the default. |
| `selectionBackground` | `""` |  | window | Selection background color. An empty value reverses the cell colors. |
| `selectionForeground` | `""` |  | window | Selected text color. An empty value reverses the cell colors. |
| `theme` | `""` |  | window | Theme name or file path. With an empty value, the colors follow the desktop: the colors that the shell of the session publishes, such as the shell Lambent, else the color scheme of KDE Plasma, else afterglow-dark or afterglow-light after the color preference of the system. Window.colorScheme can turn the shell off or set the mode. Your own background, foreground or palette turns this off, and your other colors win over the colors of the desktop. Afterglow searches the themes directory beside the config file (~/.config/phosphor-works/afterglow/themes), then phosphor-works/afterglow/themes in each XDG data directory. Then it searches the bundled themes, such as nord and afterglow-light, and the themes of Ghostty, Kitty and Konsole. Use light:NAME,dark:NAME to follow the desktop. Use plasma:NAME for the background, text, selection and cursor colors of the desktop color scheme over theme NAME. Use plasma alone for these colors over afterglow-dark or afterglow-light, after the brightness of the color scheme. A session that afterglow mux new or afterglow mcp starts has no desktop. It takes the dark NAME, and plasma takes only the colors that the color scheme file sets. A window that shows the session gives it the colors of the window. A theme replaces each color and the visual bell intensity that it sets. It also replaces the divider and popup border colors. Colors.focusFrame replaces the frame color of the theme. Afterglow reads its own JSON themes, Ghostty themes, Kitty themes and Konsole color schemes. A value with a slash is a file path. A path can start with ~/ for the home directory. A relative path starts at the directory of the config file. |
| `unfocusedDim` | `-1` | 0–1 | window | Opacity of the layer that fades unfocused panes, from 0 to 1. The default, -1 or less, uses 0.25, or a smaller opacity where normal text needs it to keep a contrast of 3:1 with its background. Normal text with less contrast than that does not fade. Afterglow uses a value from 0 to 1 exactly, with no limit. A value of 0 turns the fade off. The layer has the color behind everything in the window chrome (see Window.colorScheme). If this chrome color is closer to the text of the pane than to its background, the layer has the background color of the pane. The layer also makes a translucent pane more opaque. |
| `visualBell` | `"#ffffff"` |  | window | Color of the visual bell flash. An empty value uses the default. A color that a program sets with OSC 21 replaces it. |
| `visualBellIntensity` | `0.18` | 0–1 | window | Opacity of the visual bell flash when it starts. A value of 0 hides the flash. A theme that sets it replaces it. |

## Control

| Key | Default | Range or choices | Scope | Meaning |
| --- | --- | --- | --- | --- |
| `allowAdopt` | `false` |  | app | Allow afterglow mcp --adopt to make an agent session of a mux session that you started. The session needs Control.enabled too. This is a guard against a mistake, not a security boundary: any program of your user can attach to a session and read its panes. When you turn it off, a session that an agent adopted stays an agent session. |
| `allowReadText` | `false` |  | app | Allow control clients, such as afterglow ctl, to read pane text, including scrollback, the commands that run and the values of user variables. It also allows screenshots of panes, tabs and windows. A script command that runs for a client, such as aglow run or afterglow run, reads pane text only when Scripts.allowReadText is on too. The panes of an agent session always have read access through the control calls of the session. |
| `allowRemoteReadText` | `false` |  | app | Allow a script command that runs from a remote host to read pane text. Such a command runs with aglow run in an afterglow ssh session, or in a pane of a mux session of another host. Any process of the remote user, and the remote root user, can run such a command and read its output. Scripts.allowReadText and Control.allowReadText must be on too. While this is off, only the handler of the run writes to its output. |
| `enabled` | `true` |  | app | Allow other programs, such as afterglow ctl and aglow run, to control Afterglow through its socket. The aglow run command also needs Scripts.enabled. Later launches of Afterglow use the socket also when this is off. A value other than true, false, yes, no, on, off, 1 or 0 turns it off. A mux session follows Control.enabled, Control.allowReadText, Control.eventInterval and Control.allowAdopt of the window that showed it last, else of the program that started it. A change reaches a session only through a window that shows the session. This also applies to an agent session. |
| `eventInterval` | `100` | 0–10000 | app | Shortest time in milliseconds between two events of one kind for one pane, for titles, status, context, bells, text changes and each user variable. A newer event replaces one that waits, and the bells and text changes in between become one. A text change comes when a program writes cells, also with the text that they had. It also comes when the cursor moves, the view scrolls or a new width wraps the lines again. A value of 0 sends every event. |

## Font

| Key | Default | Range or choices | Scope | Meaning |
| --- | --- | --- | --- | --- |
| `antialiasing` | `"desktop"` | `"desktop"`, `"grayscale"`, `"none"`, `"rgb"`, `"bgr"` | window | How Afterglow smooths glyph edges. The rgb and bgr values use grayscale while transparency or shaders are active. Pane effects and overlay fades count as shaders. Pane effects also run while a pane shows a shell on another host, as another user or in a container. The desktop value follows fontconfig, and is grayscale when fontconfig sets nothing. |
| `boldFamily` | `""` |  | window | Font family of bold text. An empty value uses family. |
| `boldItalicFamily` | `""` |  | window | Font family of bold italic text. An empty value uses the italic family. |
| `boldWeight` | `700` | 100–900 | window | Weight of bold text. It selects a static font and sets the weight axis of a variable font. |
| `cellHeight` | `1` | 0.5–3 | window | Row-height multiplier relative to font metrics. A value of 1.2 adds 20 percent to the row height. |
| `cellWidth` | `1` | 0.5–3 | window | Column-width multiplier relative to font metrics. |
| `fallbackFamilies` | `[]` |  | window | Fallback families in priority order. These supply missing characters before system fallback. |
| `family` | `""` |  | window | Font family of regular text. An empty value uses the desktop's fixed-width font. |
| `features` | `["calt", "liga"]` |  | window | OpenType features in HarfBuzz syntax, such as calt, liga, ss01, cv01=2 or -liga. |
| `gamma` | `1` | 0.5–3 | window | Glyph coverage gamma. A value of 1 preserves coverage. Higher values increase edge coverage. |
| `hinting` | `"desktop"` | `"desktop"`, `"none"`, `"light"`, `"full"` | window | How glyph outlines align to the pixel grid. The none value keeps the outlines as designed. The light value aligns vertical positions only. The full value aligns both axes. The desktop value follows fontconfig, and is light when fontconfig sets nothing. |
| `italicFamily` | `""` |  | window | Font family of italic text. An empty value uses family. |
| `italicSlant` | `-11` | -90–90 | window | Slant of italic text in degrees, for variable fonts with a slant axis. |
| `size` | `0` | 4–96 | window | Size in points, from 4 to 96. A value of 0 or less uses the size of the desktop's fixed-width font. |
| `sizeStep` | `1` | 0.1–12 | window | Points that the font_bigger and font_smaller actions add or remove. |
| `symbolMap` | `{}` |  | window | Preferred families for codepoint ranges, such as { "U+E000-U+F8FF,U+F0000-U+FFFFD": "Symbols Nerd Font Mono" }. Afterglow draws box drawing, block elements, Braille and the Powerline separators U+E0B0 to U+E0BF itself. It also draws the block shapes of Symbols for Legacy Computing. This setting does not change them. |
| `weight` | `400` | 100–900 | window | Weight of regular text. It selects a static font and sets the weight axis of a variable font. |
| `width` | `100` | 50–200 | window | Width axis of variable fonts. A value of 100 is the normal width. Each font limits it to its own range. |

## Graphics

| Key | Default | Range or choices | Scope | Meaning |
| --- | --- | --- | --- | --- |
| `quota` | `320` | 16–4096 | window | Mebibytes of images (Kitty graphics, sixel, iTerm2 and sideband media) that each screen of a pane keeps, at 4 bytes for each pixel. A pane has a main and an alternate screen. When a screen is full, images without a placement go first: those sent with the transient hint (N=1), then the oldest. An iTerm2 image decodes at its own size within the larger of this quota and 320 MiB. Once it is scaled to its cells, it keeps at most this quota. |

## Hints

| Key | Default | Range or choices | Scope | Meaning |
| --- | --- | --- | --- | --- |
| `alphabet` | `"asdfjklghqweruiopzxcvbnmty"` |  | window | Letters that label hints and URL hints, the easiest to reach first. It needs two or more letters, each one time. |
| `patterns` | `[{"action": "copy", "pattern": "(?:(?:~\|\\.{1,2})?/(?:[\\w.@+-]+/)*[\\w.@+-]*[\\w@+-]/?\|(?:[\\w.@+-]+/)+(?:[\\w.@+-]*[\\w@+-]/?)?\|[\\w.@+-]*\\.(?=[\\w+-]*[^\\W\\d])[\\w+-]+\|(?=[\\w.@+-]*[^\\W\\d_])[\\w.@+-]*[\\w@+-](?=:\\d))(?::\\d+){0,2}"}]` |  | window | Up to 16 hints. Each is an object with a regular expression in pattern and an action: copy, open or command. An entry without an action copies. A command action also needs command, a list of 1 to 32 arguments. The first argument names the program. |

## Keybinds

| Key | Default | Range or choices | Scope | Meaning |
| --- | --- | --- | --- | --- |
| `bindings` | [default bindings](#default-bindings) |  | window | Map each action to a key combination or a list of them. An empty string removes the binding. Besides actions, the map can bind script:ID.COMMAND to run a script command, text:BYTES to send text and table:NAME to open a key table. |
| `leader` | `""` |  | window | Key that Leader stands for in sequences, such as Ctrl+Space. It can be a sequence of up to 4 keys. With an empty value, a binding that uses Leader is an error. Afterglow reports a value that is not a key sequence, or whose first key has a single-key binding, and the bindings that use Leader then do nothing. Scripts get the leader in ev.keybinds.leader, empty when it does not work. |
| `remapModifiers` | `""` |  | window | Modifiers that act as other modifiers, as in Kitty. Each rule is a modifier, a colon and one or more modifiers joined by +, from shift, ctrl, alt and super. Spaces separate the rules. For example, ctrl:super super:ctrl swaps Ctrl and Super. Key bindings, the link modifier, mouse selection and programs see the modifier that a key becomes. Key bindings write super as Meta. QuickTerminal.shortcut and the desktop keep the modifiers of the keys. An empty value remaps nothing. A value with an error keeps the remap in use. |
| `sequenceTimeout` | `1000` | 100–10000 | window | Milliseconds before Afterglow cancels an incomplete sequence. |
| `tableTimeout` | `5000` | 100–60000 | window | Idle milliseconds before leaving a key table. |
| `tables` | `{}` |  | window | Named key tables, each a map of actions to keys as in bindings. A binding to table:NAME opens one. Its actions keep it open. The pop_key_table action leaves every open table, and so does Keybinds.tableTimeout. |

## Links

| Key | Default | Range or choices | Scope | Meaning |
| --- | --- | --- | --- | --- |
| `detectPaths` | `true` |  | window | Detect file paths in the text, such as src/main.cpp:12, as links. A path is a link only when the file or directory exists. Paths in a pane whose shell runs on another host or in a container, and in a pane of a mux session on another host, are not links. |
| `detectUrls` | `true` |  | window | Detect plain-text URLs in addition to application-provided OSC 8 links. |
| `modifier` | `"ctrl"` | `"ctrl"`, `"shift"`, `"alt"`, `"super"`, `"none"` | window | Modifier for link highlighting and activation. With none, a plain click opens the link. super is the key that key bindings call Meta. |
| `openFilesWith` | `[]` |  | window | Program and arguments that open a file link, a list of 1 to 32 strings such as ["kate", "--line", "{line}", "{file}"]. {file} is the absolute path. {line} and {column} come from a :LINE or :LINE:COLUMN after the path, and are 1 when the text has none. Directories open in the file manager. An empty list opens files as other links open, with Links.openWith or the desktop application. |
| `openWith` | `""` |  | window | Command for opening links. Afterglow splits it into words, adds the URL as the last argument and runs it without a shell. Quotes keep spaces in one word. An empty value uses the desktop browser. |
| `remoteClients` | `["ssh", "mosh-client", "et", "telnet", "rlogin"]` |  | window | Names of programs that connect to another host. While one of them runs in a pane, paths in that pane are not links. A pane compares the name of its foreground process, of which Linux keeps the first 15 characters. A mux session pane compares the first word of the command line that its shell reported. An empty list turns this check off. |
| `schemes` | `["http", "https", "mailto", "ftp", "file"]` |  | window | URL schemes that open without a prompt. Links with other schemes ask first. |
| `searchUrl` | `"https://duckduckgo.com/?q=%s"` |  | window | The web search that Search the Web in the context menu opens for the selected text. %s stands for the text, encoded for a URL. Afterglow opens it as other links open, only when you choose the item. An empty value removes the item. |

## Mcp

| Key | Default | Range or choices | Scope | Meaning |
| --- | --- | --- | --- | --- |
| `endSessionOnExit` | `true` |  | app | End the session of afterglow mcp when the server exits, also when it crashes. A session ends when the last connection that bound it closes. A server binds a session only while this is on, so a server with this off does not keep a session running. When this is off, the session keeps running, and a new server can use it again with --session. A session of afterglow mux new --agent that a server uses with --session also ends with the server. A session that a server adopted with --adopt never ends with the server. The server reads this from the default config file when it starts, and the -o option of Afterglow does not change it. |
| `maxWaitTimeout` | `3600000` | 1000–86400000 | app | The longest time in milliseconds that a call of the run, wait and run_script_command tools of afterglow mcp can ask for. A longer timeout uses this value. After the time of run or wait, the command continues, and the agent calls wait again. After the time of run_script_command, the command stops. The server reads this from the default config file when it starts, and the -o option of Afterglow does not change it. |
| `outputLimit` | `65536` | 1024–1048576 | app | The most bytes of UTF-8 text that one result of the run, wait, read and run_script_command tools of afterglow mcp carries. A longer text loses its start, and the result says that it was cut. The server reads this from the default config file when it starts, and the -o option of Afterglow does not change it. |
| `screenshotMaxSize` | `2048` | 64–16384 | app | The longest side in pixels of a screenshot that the screenshot tool of afterglow mcp returns. Afterglow scales a larger image down. The server reads this from the default config file when it starts, and the -o option of Afterglow does not change it. |
| `tailLines` | `200` | 1–1000000 | app | The number of lines at the end of the output that the run and wait tools of afterglow mcp return. A call can give another number in tail_lines. The server reads this from the default config file when it starts, and the -o option of Afterglow does not change it. |
| `waitTimeout` | `120000` | 1000–86400000 | app | Milliseconds that the run, wait and run_script_command tools of afterglow mcp wait when the call gives no timeout. A value above Mcp.maxWaitTimeout uses Mcp.maxWaitTimeout. The server reads this from the default config file when it starts, and the -o option of Afterglow does not change it. |

## Media

| Key | Default | Range or choices | Scope | Meaning |
| --- | --- | --- | --- | --- |
| `enabled` | `true` |  | app | Accept images over the sideband media socket (afterglow.media.v1). Programs use this socket to show images without Base64 escape sequences. A change to off closes active media uploads and sockets. |
| `sshForward` | `true` |  | window | Forward a sideband media socket over afterglow ssh. Remote programs can show images without Terminal.sshRemoteCommands, Control.enabled or Scripts.enabled. It needs Media.enabled. A change to on applies to the ssh sessions that start after it. A change to off closes the forwarded media sockets. |

## Mouse

| Key | Default | Range or choices | Scope | Meaning |
| --- | --- | --- | --- | --- |
| `autoScrollInterval` | `50` | 10–1000 | window | Milliseconds between the rows that a selection scrolls while you extend it past the top or bottom of a pane. |
| `clickMovesCursor` | `true` |  | window | Move the cursor of a shell to a click on its command line. It works in a shell with shell integration, which marks where its prompt starts. |
| `commandOutputClick` | `"pager"` | `"pager"`, `"select"`, `"none"` | window | What a right-click with Mouse.commandOutputModifier on a command does, in a shell with shell integration. The pager value opens the output of the command in Terminal.pager, in a new tab. The select value selects its output. The none value makes it a plain right-click. |
| `commandOutputModifier` | `"ctrl+shift"` |  | window | The modifiers to hold, and no others, for Mouse.commandOutputClick. Write one or more of ctrl, shift, alt and super, joined with +. super is the key that key bindings call Meta. |
| `dragSelection` | `false` |  | window | Allow a single press without Alt inside the selection to drag its text to another pane or another desktop application. A click there without a move clears the selection, and other presses there select as they do elsewhere. |
| `middleClick` | `"primary"` | `"primary"`, `"clipboard"`, `"none"` | window | What a middle click pastes. The none value turns middle-click paste off. |
| `momentumScroll` | `0.96` | 0–1 | window | Part of the speed of a finger scroll that the scroll keeps every 8 milliseconds after the last finger lifts. It applies to touchpads and touchscreens. A higher value scrolls further. A value of 0 stops the scroll when the finger lifts. A value of 1 does not slow the scroll, which goes on until a click, a key or a touch stops it. |
| `rightClick` | `"menu"` | `"menu"`, `"paste"`, `"copy-or-paste"`, `"extend"` | window | What a right click does. The menu value opens the context menu. The paste value pastes the clipboard. The copy-or-paste value copies an existing selection, or else pastes. The extend value extends the selection. |
| `touchScrollMultiplier` | `1` | -10–10 | window | Multiplier for the distance of a finger scroll on a touchpad or a touchscreen. A negative value scrolls the other way. A program that reads the mouse gets the direction only. |
| `touchSelectHold` | `400` | 100–2000 | window | Milliseconds that a finger holds still on a touchscreen before a move selects text. A finger that moves sooner scrolls. |

## Mux

| Key | Default | Range or choices | Scope | Meaning |
| --- | --- | --- | --- | --- |
| `agentColor` | `""` |  | window | The color of the badge of an agent session. An empty value uses color 13 of the palette, which is bright magenta. The theme or Colors.palette sets that color. |
| `agentLabel` | `"agent"` |  | window | The text of the badge at the start of the tab bar of a window that shows an agent session. The title of the window starts with it too, such as [agent]. Afterglow removes the spaces at the ends, the control characters and the invisible characters that change the direction or the look of text. Then it keeps the first 32 UTF-16 units. An empty value shows no badge and no prefix. An agent session is a session that afterglow mcp makes or adopts, or that afterglow mux new --agent makes. |
| `eventQueue` | `4` | 1–64 | app | Most mebibytes of requests, such as bells, notifications and clipboard requests, that wait while the window of a session is slow. The session keeps one queue of this size, and each pane keeps another. A request that does not fit gets the answer of a session that no window shows. A request that finds the queue of its pane empty always fits. A change applies when Afterglow next attaches to a session. |
| `historyWait` | `50` | 0–1000 | window | Most milliseconds that a pane of a session waits for the lines of history that its view shows and that the window does not keep (Mux.windowHistory). Meanwhile the pane shows what it showed before. After this time, the lines show blank until they come. A value of 0 shows them blank at once. |
| `keptNotifications` | `8` | 0–100 | app | The largest number of notifications that each pane of a mux session keeps while no window shows the session. The next window that shows the session shows them, oldest first. Notifications.enabled and Notifications.rateLimit apply to them, so a value above the rate limit only drops the newest. Notifications.filters applies when a window shows them, so a filtered notification also takes a place. When a pane has more, the oldest goes. The notifications of a pane take at most 256 KiB, and a larger one keeps no icon. A pane also keeps a bell and a flash, whatever this value. The session does not keep clipboard writes. The value 0 keeps no notifications. A change applies at once to a session that a window shows. |
| `onClose` | `"kill"` | `"kill"`, `"detach"` | window | What closing the window of a mux session, or its last tab or pane, does. With kill, the session and its programs end, as in a window outside a session. With detach, the session keeps running with its tabs and splits, and afterglow mux attach shows it again. Closing another tab or pane of the window ends only the programs of that tab or pane. With either value, the session keeps running after afterglow mux detach or a takeover by another window. It also keeps running after a quit of Afterglow, a crash or a lost connection. The window of a project that opens into a session always keeps its session. So does the window of an agent session. |
| `remoteCommand` | `"aglow-mux"` |  | app | Command that ssh runs on another host for the mux sessions of that host, such as those of afterglow mux new --ssh. Your login shell there reads it as a command line, with the arguments of the proxy after it. Use a name that that shell finds, or a path there. An empty value uses the default. |
| `sessionInTitle` | `true` |  | window | Add the name of the mux session to the end of the title of a window that shows a session, as in vim — work. A title that the afterglow --title option sets stays as it is. |
| `signInTimeout` | `120` | 5–600 | app | Seconds that the afterglow mux commands wait for the first answer of the mux daemon of another host. In that time, ssh can ask for a password or a passphrase. The window of a session of another host waits 5 seconds, and ssh asks for nothing there. |
| `startTimeout` | `15` | 1–120 | app | Seconds that Afterglow waits for the mux daemon of this computer to answer after it started the daemon: for afterglow mux new, a project with a session, and afterglow mcp. The wait ends when the daemon answers, so a longer value only delays the message about a daemon that does not start. On a busy computer, the start can take some seconds. |
| `updateEnvironment` | `["DISPLAY", "WAYLAND_DISPLAY", "XAUTHORITY", "SSH_AUTH_SOCK", "SSH_AGENT_PID", "SSH_CONNECTION", "SSH_ASKPASS", "KRB5CCNAME"]` |  | app | Environment variables that a session of this computer takes from Afterglow when a window shows it. An example is a new SSH_AUTH_SOCK after you log in again. Afterglow's value replaces the session's. A variable that Afterglow does not have leaves the session. Only the panes that start after that get the new values. A change of the list applies at once to a session that a window shows. A name that leaves the list keeps its value in the session. A session of another host keeps its own. A name has ASCII letters, digits and underscores, and does not start with a digit. Afterglow ignores TERM, which Terminal.term sets, and the names that start with AFTERGLOW_, except AFTERGLOW_SHELL_INTEGRATION. Afterglow uses the first 256 names. An empty list takes no variables. |
| `windowHistory` | `5000` | 0–1000000 | window | Most lines of history of each pane of a session that the window keeps in its memory. The session keeps the lines of Terminal.scrollback, and the window gets the older ones from the session when it shows, searches or copies them. A value of Terminal.scrollback or more keeps every line in the window too. A change applies at once to the sessions that the window shows. |

## Notifications

| Key | Default | Range or choices | Scope | Meaning |
| --- | --- | --- | --- | --- |
| `enabled` | `true` |  | app | Show desktop notifications that programs send with OSC 9, OSC 99 and OSC 777, and program status notifications (OSC 7501). Afterglow's own notifications show also when this is off. |
| `filters` | `[]` |  | app | Rules for notifications that programs send and that Afterglow does not show, as filter_notification in Kitty. An empty list shows every notification. A rule has terms of the form field:pattern. The field is title, body, app or type. The pattern is a regular expression that can match any part of the field. A pattern without quotes ends at a space or at a parenthesis that it does not open. Put a pattern with spaces in double quotes. In quotes, a backslash makes the next quote or backslash a plain character. Join terms with and, or and not, and group them with parentheses. Terms side by side join with and. The rule all matches every notification. An example is app:"[ng]?vim" and not body:"(?i)update". OSC 9 and OSC 777 notifications and program status notifications (OSC 7501) have no app and no type. The title field is the title that the program sends. An OSC 9 notification has an empty title, and it shows the title of its pane. |
| `rateLimit` | `20` | 0–1000 | app | Desktop notifications that the programs of one pane can show in Notifications.rateWindow seconds. Afterglow drops the notifications over the limit. A value of 0 removes the limit. Updates of a shown notification do not count. The notifications of Afterglow itself do not count, such as those of afterglow ctl notify and of the notify effect of scripts. The notification at the end of a script command run without a client counts against the limit of its pane. Such notifications of runs without a pane share one limit. |
| `rateWindow` | `10` | 1–3600 | app | Seconds over which Notifications.rateLimit counts the notifications of one pane. |
| `statusInterval` | `3000` | 0–600000 | app | Shortest time in milliseconds between two program status notifications (OSC 7501) of one pane. A value of 0 shows each one. |

## Privacy

| Key | Default | Range or choices | Scope | Meaning |
| --- | --- | --- | --- | --- |
| `enabled` | `false` |  | window | Start windows with text redaction active. Toggle it at any time with the toggle_redaction action or afterglow ctl redaction. Redaction changes only what Afterglow draws and keeps terminal buffers and clipboard text unchanged. |
| `maskChar` | `"•"` |  | window | Set one visible character that replaces redacted cells when Privacy.mode is mask. An empty value uses the bullet character. Whitespace, a control character and a zero-width character are not possible. |
| `mode` | `"block"` | `"block"`, `"blur"`, `"mask"` | window | Set how Afterglow hides redacted text. block draws a solid bar. blur draws a frosted mosaic. mask replaces each cell with Privacy.maskChar. |
| `patterns` | `[]` |  | window | List up to 256 PCRE2 regular expressions whose matches Afterglow redacts in panes, titles and script docks. Afterglow ignores empty, non-string or invalid patterns and reports them as configuration problems. Afterglow ignores entries past 256 and reports the limit as a configuration problem. |
| `presets` | `["username", "home", "email", "ip", "tokens"]` |  | window | List built-in redaction rule sets to apply with Privacy.patterns. Known presets are username, home, email, ip and tokens. Afterglow ignores unknown presets and reports them as configuration problems. Set an empty list to use only Privacy.patterns. |
| `redactChrome` | `true` |  | window | Apply redaction rules to script dock cells while redaction is active. |
| `redactTitles` | `true` |  | window | Apply redaction rules to window titles, tab labels, split titles and popup borders while redaction is active. |

## QuickTerminal

| Key | Default | Range or choices | Scope | Meaning |
| --- | --- | --- | --- | --- |
| `animate` | `true` |  | app | Animate quick-terminal opening and closing. |
| `curve` | `"spring:22,1"` |  | app | Curve of the quick terminal slide, in the Animation.splitCurve format. |
| `duration` | `150` | 16–5000 | app | Duration of the quick terminal slide in milliseconds for curves other than springs. |
| `height` | `0.4` | 0.1–1 | app | Height as a fraction of the screen. |
| `position` | `"top"` | `"top"`, `"bottom"` | app | Screen edge the quick terminal slides from. |
| `profile` | `""` |  | app | Profile of the quick terminal: profiles/NAME.json beside this file. An empty value uses this file alone. A name with no file uses this file alone until the file appears, and the problem list names it. |
| `screen` | `""` |  | app | Screen that shows the quick terminal, by its output name such as DP-1. With current, the compositor chooses the screen, which usually is the one that you use. An empty or unknown name uses the primary screen. |
| `shortcut` | `` "Meta+`" `` |  | app | Global shortcut to show or hide the quick terminal. An empty value turns the shortcut off. A value that is not a key combination is a wrong value, which keeps the shortcut in use. |

## Scripts

| Key | Default | Range or choices | Scope | Meaning |
| --- | --- | --- | --- | --- |
| `allowAgentSessions` | `false` |  | app | Allow Luau scripts to start agent sessions with afterglow.mux_new and agent set to true. The clients of an agent session can read the text of its panes, also while Control.allowReadText is off. While this is off, such an effect fails, and mux_new without agent still works. A change applies to the next effect. |
| `allowReadText` | `true` |  | app | Allow Luau scripts to read pane text, selections and semantic regions, and to run actions that read pane text. In a script command that runs for a client, such as aglow run or afterglow run, read_text, read_region and semantic_regions also need Control.allowReadText. |
| `commandOutputLimit` | `16384` | 64–262144 | app | Kibibytes of UTF-8 text that one run of a script command can write to standard output and standard error together. A run that writes more ends, and aglow run exits with status 1. A run from a key, a menu or the palette counts only its standard error. |
| `commandRunLimit` | `16` | 1–16 | app | Runs of the commands of one script at the same time. A run over the limit fails, and aglow run exits with status 1. Each run that waits uses one of the 16 waiting handlers of its script. |
| `commandStdinLimit` | `1024` | 0–4096 | app | Kibibytes of standard input that a script command can get from aglow run. A run with more input fails, and aglow run exits with status 2. A value of 0 refuses any input that is not empty. |
| `commandTimeout` | `600000` | 1000–3600000 | app | Longest time in milliseconds that one run of a script command can take. This includes runs from a key, a menu or the palette. The time that the run waits for a task, a dialog, an overlay or a slow reader of its output counts. The wait for standard input before the run starts does not count. At the limit the run ends, and aglow run exits with status 124. A change applies to the runs that start after it. |
| `config` | `{}` |  | window | Options for scripts and packages. Each key is a script or package ID, and its value is an object of options. An option replaces the option of the same name in the package's package.json and config.json. It replaces an object option completely, and does not merge into it. The script gets the result in ev.config of on_load and on_config_changed. A change does not load the script again. An entry that is not an object, or that has more than 64 KiB of JSON, is ignored. A null option is ignored, so the package's own value stays. afterglow ctl scripts reports an ID that names no loaded script. Windows whose profiles give a package the same other options, leader or command key bindings share an instance of their own. So do windows whose profiles turn on a package that the configuration file turns off. A change of these options, of the leader or of the command key bindings of a profile gives its windows another instance, which starts with no stored state. A change of the configuration file can do the same for a profile that takes them from it. |
| `cpuBudget` | `250` | 10–1000 | app | Milliseconds of CPU time that the handlers of one script can use in each second. Time that the system gives to other programs does not count. Past the budget, Afterglow drops most of the script's events. It delays its results, timers, keys and command runs, and the events whose news no later event tells, such as on_config_changed. Each second in which a call of the script waits counts. After 5 such seconds, each less than 3 seconds after the one before, Afterglow disables the script. Dropped events do not count. |
| `enabled` | `true` |  | app | Run Luau scripts from the scripts directory beside the config file and from phosphor-works/afterglow/scripts in each XDG data directory. The aglow run command also needs Control.enabled. A value other than true, false, yes, no, on, off, 1 or 0 turns it off. |
| `graphCacheEntries` | `256` | 0–4096 | app | Compiled shader stages of script render graphs that Afterglow keeps in ~/.cache/phosphor-works/afterglow/script-shaders. It keeps the stages that were used last. The folder is apart from the folder of shader packs, so the graphs of a script do not push the stages of packs out. With 0, Afterglow keeps none, and each graph compiles each time. |
| `graphCompileTime` | `10` | 1–60 | app | Seconds that the shaders of one script render graph can take to compile. Script graphs compile on a thread of their own, one graph of each script at a time. Past the limit the graph fails, and the thread stays busy until the compiler returns. |
| `graphGpuBudget` | `8` | 1–100 | app | Milliseconds of GPU time that the frames of a window with script render graphs can take on average over one second. Above it, Afterglow suspends every graph of the window, when the window was below it in the second before its newest graph started. A suspended graph shows its input and keeps its state until its script updates it. A graph that is suspended 3 times in 60 seconds ends. |
| `graphGpuFrameLimit` | `100` | 20–5000 | app | Milliseconds of GPU time that one frame of a window can take while script render graphs run in it. A slower frame suspends every graph of the window at once. All windows share the GPU, so a slow frame delays each of them. |
| `graphLoopLimit` | `4096` | 1–65536 | app | Loop iterations that one invocation of a shader of a script render graph can run, in all its loops together. At the limit, each loop of the invocation ends, so a loop that never ends cannot stop the GPU. A change applies to the graphs that compile after it. |
| `packageIndexes` | `[{"name": "official", "url": "https://raw.githubusercontent.com/phosphorworks/afterglow-packages/main/index.json"}]` |  | app | The package indexes, in the order that Afterglow reads them. Each entry is an object with a name and the https or file URL of its index.json, such as {"name": "official", "url": "https://raw.githubusercontent.com/phosphorworks/afterglow-packages/main/index.json"}. A name is 1 to 32 lowercase letters, digits and -, and does not start with -. An entry with a name or URL that is not valid, or that another entry has too, is left out. afterglow pkg add ID installs a package of an index by its ID, and afterglow pkg add NAME/ID names the index when several list the ID. afterglow pkg search searches every index. A package from an index installs only at the versions that the index lists. An empty list uses no index. afterglow pkg index add, remove and list change and show it. |
| `packages` | `{}` |  | window | Turns scripts and packages on and off. Each key is a script or package ID, and its value is an object with enabled set to true or false, such as {"agent-fleet": {"enabled": true}}. A bundled or installed package in the package library loads only when its entry is on, and when permissions lists every permission that it declares: the permissions that you approved when you turned it on with afterglow pkg enable or Packages…. A script or package in a scripts directory loads unless its entry is off. A change loads or stops the script at once. afterglow ctl scripts lists the packages that are off as available, and those that need approval as needs-approval. It reports an entry that turns on an ID that no script or package has as unused-package. An entry with only permissions approves them and does not turn the package on. A profile turns packages on and off for its windows. It reads only enabled, and the permissions are those of the configuration file. |

## Shaders

| Key | Default | Range or choices | Scope | Meaning |
| --- | --- | --- | --- | --- |
| `background` | `[]` |  | window | Shaders run over each pane's background layer alone: cell backgrounds and images under the text. |
| `compute` | `true` |  | app | Lets render graphs use compute: compute passes, and buffers that clear each frame. Turn it off for a GPU or a driver whose compute is slow or has bugs. Then a graph that uses compute does not run, and its step shows its input unchanged. |
| `cursor` | `[]` |  | window | Shaders run over each pane's cursor layer alone. |
| `graphMemory` | `256` | 16–4096 | app | MiB of GPU memory that the render graphs of scripts can take together, in all windows: their targets, and each storage buffer 3 times, for the buffer and the 2 copies that Qt keeps for its writes. A graph that does not fit is not made. A graph that no longer fits after a resize stops, and starts again when it fits. |
| `overlayTransition` | `"overlay-fade"` |  | window | Shader that blends a pane and the overlay that runs over it, as the overlay opens and closes. An empty value, or a pack that does not load, switches at once. |
| `overview` | `"phosphor-overview"` |  | window | Shader that draws the pane overview (pane_overview). An empty value turns the overview off. |
| `pane` | `[]` |  | window | Shaders run over each pane. Name a pack by its directory name, which is normally its id, such as cursor-trail or bloom. Name a pack of a package as <package>.<pack>, such as my-extension.wall. |
| `paneEffects` | `"phosphor-panes"` |  | window | Shader that animates panes as they split open and close. It also marks a pane when its shell moves to another host, user or container, and while the shell stays there. Animation.splits off turns these off too. An empty value turns it off. |
| `params` | `{}` |  | window | Parameter values for each shader reference, such as { "bloom": { "strength": 0.5 } }. The value of each reference must be an object. |
| `tabTransition` | `"phosphor-tabs"` |  | window | Shader that animates switching tabs. An empty value switches at once. |
| `text` | `[]` |  | window | Shaders run over each pane's text layer alone: glyphs, decorations and images over the text. |
| `window` | `[]` |  | window | Shaders run over the whole window, across panes, after the pane shaders. |

## Terminal

| Key | Default | Range or choices | Scope | Meaning |
| --- | --- | --- | --- | --- |
| `allowScreenReadback` | `false` |  | window | Answer DECRQCRA checksum requests. These let any program in the pane read the screen back. |
| `ambiguousWide` | `false` |  | window | Use two cells for East Asian Ambiguous characters, including Greek, Cyrillic and some symbols. |
| `bell` | `"attention"` | `"desktop"`, `"none"`, `"attention"`, `"visual"`, `"both"` | window | Response to the bell. The none value does nothing. The attention value marks the window urgent while it is not active. The visual value flashes the pane. The both value does both. These three also play Terminal.bellSound. The desktop value rings the bell of the desktop, which decides about sound and flash. It does nothing on a compositor that has no bell (xdg-system-bell). |
| `bellSound` | `""` |  | window | Bell sound. An empty value turns the bell sound off, and so do the values none and desktop of Terminal.bell. The value "default" plays the bell of the desktop sound theme with canberra-gtk-play. Any other value is a sound file that pw-play plays, or paplay when pw-play is missing. Give an absolute path or a path that starts with ~/. |
| `bellSoundInterval` | `250` | 0–10000 | window | Shortest time in milliseconds between two bell sounds. Bells in between make no sound. A value of 0 plays every bell. The interval also limits the desktop value of Terminal.bell. |
| `bidi` | `"off"` | `"off"`, `"auto"`, `"ltr"`, `"rtl"` | window | Bidirectional layout of the main screen. The off value keeps text in logical order. The auto value finds the direction of each paragraph. The ltr and rtl values set it. The alternate screen keeps logical order, and so does a screen while a program reads the mouse. |
| `clipboardRead` | `"ask"` | `"allow"`, `"ask"`, `"deny"` | window | Programs reading the clipboard (OSC 52, OSC 5522). The ask value shows a prompt for each read. |
| `clipboardWrite` | `"allow"` | `"allow"`, `"ask"`, `"deny"` | window | Programs writing the clipboard (OSC 52, OSC 5522). The ask value shows a prompt for each write. |
| `confirmClose` | `true` |  | window | Ask before closing a pane, tab or window where a program is running. The command afterglow mux kill asks too, before it ends a session where a program is running. Without a terminal on its input, it refuses until you give --force. With Mux.onClose detach, a window of a mux session keeps the session when it closes. The window of a project that opens into a session keeps it too, and so does the window of an agent session. Closing such a window, or its last tab or pane, asks nothing about the programs of the session. They keep running. |
| `confirmUnsafePaste` | `true` |  | window | Ask before pasting or dropping text that holds a line break, unless the program uses bracketed paste. A line break could run a command. |
| `copyOnSelect` | `"primary"` | `"primary"`, `"clipboard"`, `"off"` | window | Where Afterglow copies a new selection. The primary value copies it to the primary selection. The clipboard value copies it to the clipboard too. The off value does not copy it. |
| `cursorBlink` | `true` |  | window | Make the cursor blink. |
| `cursorBlinkInterval` | `530` | 100–5000 | window | Duration in milliseconds for each visible and hidden cursor phase. |
| `cursorShape` | `"block"` | `"block"`, `"underline"`, `"bar"` | window | Shape of the cursor until a program sets another one with DECSCUSR. |
| `downloadDirectory` | `""` |  | window | The directory for the files that programs send (Terminal.downloads). The path must be absolute, ~, or start with ~/. An empty value, or a path of another form, uses the download directory of the desktop. |
| `downloads` | `"ask"` | `"allow"`, `"ask"`, `"deny"` | window | Files that programs send with the iTerm2 protocol (OSC 1337), as it2dl does. The ask value shows a prompt with the name and the size of each file before its data comes. The program waits for the answer. The allow value saves each file in Terminal.downloadDirectory. The deny value refuses each file. |
| `dragAnswerWait` | `100` | 0–1000 | window | Milliseconds that Afterglow waits for the answer of a program that uses Kitty drag and drop. It waits when a drag over the pane shows the program new types. The window does not draw while it waits. A value of 0 does not wait. |
| `dragTreeLifetime` | `10` | 1–1440 | app | Minutes that Afterglow keeps the files of a Kitty drag from another host after the drop. A drop target such as a file manager can copy them after the drag ends. A change applies to the drops that come after it. |
| `env` | `{}` |  | window | Variables that Afterglow adds to the environment of the shell, such as { "EDITOR": "nvim" }. Each value must be a string. A variable here replaces the value that Afterglow gives, such as COLORTERM. Afterglow ignores TERM, AFTERGLOW_SSH_HELPER and AFTERGLOW_SSH_TERMINFO here. Terminal.term, Terminal.sshIntegration and Terminal.sshTerminfo set them. Afterglow also ignores the other names that start with AFTERGLOW_, such as AFTERGLOW_PANE_ID and AFTERGLOW_SOCKET, which it sets or removes for each pane. AFTERGLOW_SHELL_INTEGRATION is not ignored: set it to 0 to turn off shell integration. New panes and new mux sessions use this value. A session of another host does not use it. |
| `fileTransferDeltaLimit` | `64` | 0–1048576 | window | Gibibytes that a Kitty delta or compressed file transfer can write when the program does not give the file size. A larger file fails with EFBIG. A value of 0 sets no limit. |
| `fileTransferPassword` | `""` |  | window | Shared secret for Kitty file-transfer approval. An empty value always asks for approval. |
| `graphicsFileTransfer` | `"allow"` | `"allow"`, `"deny"` | window | Images that programs send with the Kitty graphics protocol as a file, a temporary file or shared memory. Images sent inline always work. |
| `hideMouseWhileTyping` | `false` |  | window | Hide the pointer while typing. Pointer movement shows it again. |
| `pager` | `"less -R"` |  | window | Command that shows the output of a command. The pager actions give it the last output, the first output on the screen, the last visited output or a clicked command's output. Afterglow splits it into words and runs it without a shell. An empty value turns the pager off. |
| `pagerOutputLimit` | `1024` | 1–65536 | window | Kibibytes of command output that the pager (Terminal.pager) gets. For longer output, the pager gets the start and a note. |
| `paneMemoryMax` | `0` | 0–1048576 | window | Mebibytes of memory that the programs of one pane may use together, with no swap. Past it, the kernel ends the program of that pane that uses the most memory, and the shell usually goes on. 0 sets no limit. It needs Terminal.paneScopes. A change applies to the panes that start after it. |
| `paneScopes` | `true` |  | window | Run the program of each pane in a systemd scope of its own, also in a mux session. When a program fills the memory, systemd-oomd then ends that pane, not every window or every session. It needs a systemd user manager. Without one, the panes start as before, with a warning. A change applies to the panes that start after it. |
| `pasteReadTimeout` | `10` | 1–600 | window | Seconds after a paste in which the program can read the clipboard with the password of the paste event (OSC 5522). |
| `scrollLines` | `3` | 1–50 | window | Rows that each notch of the mouse wheel scrolls. |
| `scrollOnInput` | `true` |  | window | Scroll to the bottom on typing or paste. |
| `scrollOnOutput` | `false` |  | window | Scroll to the bottom when new output arrives. |
| `scrollback` | `10000` | 0–1000000 | window | Lines of history that each pane keeps. A value of 0 keeps no history. |
| `shell` | `""` |  | window | Program that new panes and new mux sessions run, as a name or a path. It gets no arguments. An empty value starts your login shell. A session of another host runs your login shell there. |
| `shellIntegration` | `"enabled"` |  | window | Integrate Bash, Zsh and Fish in new panes and new mux sessions automatically, as in Kitty. The value is enabled, disabled, or a list of switches with spaces between them. Each switch turns off one part. The no-prompt-mark switch turns off the prompt and command marks. The no-cwd switch turns off the working directory. The no-cursor switch turns off the bar cursor at the prompt. The no-title switch turns off the title at the prompt and while a command runs. The no-sudo switch turns off TERM for sudo and run0. The no-rc switch sets the environment of the integration but does not load its script, as in Kitty. Your startup files then load it. The no-complete switch is accepted, as in Kitty, and changes nothing, because the scripts load no completions. An empty value is enabled. A session of another host does not use it. |
| `silenceSeconds` | `10` | 1–86400 | window | Seconds without new text in a pane after which Monitor for Silence (monitor_silence) tells of the pane. A change applies when you turn the monitor on. |
| `sshControlPersist` | `10` | 1–3600 | app | Seconds that the ssh connection of Afterglow for the mux sessions of another host stays open with no command on it. The afterglow mux commands with --ssh and the windows of those sessions use this connection. A command in that time does not sign in again. afterglow ssh makes a connection of its own, which this setting does not change. A change applies to the connections that start after it. |
| `sshIntegration` | `true` |  | window | Run ssh through afterglow ssh in integrated shells. The pane label then shows the host, and afterglow ssh offers COLORTERM and TERM_PROGRAM to the server. New panes and new mux sessions use this value. A session of another host does not use it. |
| `sshRemoteCommands` | `false` |  | window | Allow the script commands that are marked remote to run from aglow run on another host. This applies to the hosts that afterglow ssh connects to, and to the panes of a mux session of another host. Every process of the remote user, and the remote root user, can then run those commands. It needs Control.enabled and Scripts.enabled. A change to on applies to the ssh sessions that start after it. A change to off closes the sockets of the running ssh sessions. A mux session follows this setting of the window that showed it last. |
| `sshTerminfo` | `"install"` | `"install"`, `"fallback"` | window | What to do when TERM is afterglow: install its terminfo entry on each ssh host, or use xterm-256color there instead. New panes and new mux sessions use this value. A session of another host does not use it. |
| `term` | `"xterm-256color"` |  | window | Value of TERM for the programs in the panes. An empty value uses the default. New panes and new mux sessions use this value. A session of another host keeps the value that afterglow mux new --ssh gave it. |
| `textBlinkInterval` | `500` | 100–5000 | window | Duration in milliseconds for each visible and hidden phase of blinking text (SGR 5). |
| `uploadLimit` | `16` | 1–23 | window | Mebibytes of the largest upload after compression (Terminal.uploads). The program reads the upload as typed input, which holds 32 MiB. Send larger files with aglow transfer. |
| `uploads` | `"ask"` | `"ask"`, `"deny"` | window | Files that programs ask for with the iTerm2 protocol (OSC 1337 RequestUpload), as it2ul does. The ask value asks you first, and then shows a picker for files or for a folder. The program gets the files that you choose. The deny value refuses each request. |
| `wordSeparators` | `` "`\"'│\|:;,()[]{}<>" `` |  | window | Characters that end a word for double-click selection, besides spaces. With an empty value, only spaces end a word. |

## Window

| Key | Default | Range or choices | Scope | Meaning |
| --- | --- | --- | --- | --- |
| `backgroundOpacity` | `1` | 0.05–1 | window | Opacity of the default background. Text stays opaque. |
| `balancePadding` | `false` |  | window | Distribute unused cell space between opposite edges. Otherwise, space remains at the right and bottom. |
| `blur` | `false` |  | window | Blur content behind translucent backgrounds where the compositor supports it. |
| `colorScheme` | `"theme"` | `"theme"`, `"system"`, `"auto"`, `"dark"`, `"light"` | app | Color scheme of the window chrome (tabs, menus, prompts and search). The theme value takes the colors of the terminal theme of each window, so that the chrome and the terminal look like one piece. When the terminal has the colors of the shell or of KDE Plasma, the chrome has them too. The system value follows the active Qt platform palette. The auto value takes the colors that the shell of the session publishes, such as the shell Lambent. With no such shell, it takes the default colors of KDE Plasma as the theme value does, else it picks the built-in dark or light palette after the color preference of the system. The dark and light values pick one of those palettes directly. With an empty Colors.theme, they also pick the default colors of the terminal. The system, dark and light values do not follow the shell. |
| `decorations` | `true` |  | window | Show the compositor's title bar and borders on new windows. |
| `focusFrameWidth` | `2` | 0–20 | window | Width of the frame around the active pane of a split, in logical pixels. The frame shows while the window has the focus and the tab shows two or more panes. It is in the padding, so it covers no text and is never wider than Window.padding. A value of 0 shows no frame. Colors.focusFrame sets the color. |
| `initialColumns` | `100` | 10–1000 | window | Columns of a new window, and of a new session that afterglow mux new, afterglow mcp or a project starts. |
| `initialRows` | `30` | 4–500 | window | Rows of a new window, and of a new session that afterglow mux new, afterglow mcp or a project starts. |
| `padding` | `6` | 0–200 | window | Space around the grid in logical pixels. |
| `paneHeaderHeight` | `30` | 24–48 | window | Height of compact pane header bars, in logical pixels. |
| `paneHeaders` | `"never"` | `"auto"`, `"always"`, `"never"` | window | When compact pane header bars show. The auto value shows headers in tabs with two or more panes. The always value shows them in single-pane tabs too. The never value hides them. When a pane shows a header bar, its floating pane title stays hidden. |
| `paneTitles` | `false` |  | window | Show pane titles in tabs with two or more panes. |
| `popupCorners` | `"rounded"` | `"rounded"`, `"square"` | window | Corners of the border around a popup overlay. The rounded value curves each corner. The square value makes each corner a right angle. |
| `profile` | `""` |  | app | Profile of a new window that opens from outside Afterglow or from the quick terminal, such as a launch from a desktop launcher or a shell. The profile is profiles/NAME.json beside this file. An empty value uses this file alone. A name with no file uses this file alone until the file appears, and the problem list names it. It is also the profile of a new mux session that names no profile. |
| `resizeStepCells` | `2` | 1–10000 | window | Cells that the resize actions (resize_left, resize_right, resize_up and resize_down) move a split edge by. |
| `restoreAfterLogout` | `false` |  | app | Save the windows when you log out, restart or shut down, and open them again at the next start with no command and no project. Each pane gets its text and a shell in its last directory. A pane of a mux session shows that session again. Other programs do not start again. It needs the Inhibit portal, else Afterglow saves when it gets SIGTERM or SIGHUP. |
| `restoreScrollback` | `10000` | 0–1000000 | app | Rows of history of each pane that Window.restoreAfterLogout saves, with the screen. 0 saves no text: the panes get only a shell. The panes of mux sessions save none, as the session keeps them. |
| `scrollbar` | `"auto"` | `"auto"`, `"always"`, `"never"` | window | When the history scrollbar shows. The auto value shows the scrollbar while the view scrolls or the pointer is over it, then fades it out. |
| `scrollbarHideDelay` | `1200` | 0–60000 | window | Milliseconds an auto scrollbar stays visible after the last scroll or after the pointer leaves. A value of 0 starts the fade at once. |
| `scrollbarWidth` | `12` | 4–48 | window | Width of the history scrollbar, in logical pixels. |
| `startMode` | `"normal"` | `"normal"`, `"maximized"`, `"fullscreen"` | window | How new windows open. The normal value opens them at Window.initialColumns and Window.initialRows. The maximized value fills the screen beside the panels. The fullscreen value covers the whole screen. |
| `tabBar` | `"auto"` | `"auto"`, `"always"`, `"never"` | window | When the tab bar shows. The auto value shows it while there are two or more tabs. |
| `tabBarHeight` | `38` | 20–64 | window | Height of the tab bar, in logical pixels. |
| `workingDirectory` | `"inherit"` |  | window | Starting directory for new tabs, panes and windows. Use inherit, home or a path. The inherit value, or an empty value, uses the focused pane's directory, or for a launch the directory of the launcher. When the pane's directory is not known, it uses the home directory. A path must be absolute, ~, or start with ~/. A path that is not a directory uses inherit. The afterglow -d option overrides this setting. A session of afterglow mux new or afterglow mcp starts in its --cwd or in the current directory. With --ssh, it starts in its --cwd or in the home directory on that host. In a session of another host, a new tab or pane starts in the directory of the pane that it opens from. |

## Default bindings

| Action | Keys |
| --- | --- |
| `cancel_overlay` | `"Ctrl+Shift+Alt+Escape"` |
| `choose_color_scheme` | `[]` |
| `choose_tab_color` | `[]` |
| `choose_theme` | `[]` |
| `clear_screen` | `"Ctrl+Shift+K"` |
| `clear_scrollback` | `[]` |
| `close_other_panes` | `[]` |
| `close_other_tabs` | `[]` |
| `close_pane` | `"Ctrl+Shift+W"` |
| `close_tab` | `"Ctrl+Shift+Q"` |
| `close_tabs_left` | `[]` |
| `close_tabs_right` | `[]` |
| `close_window` | `[]` |
| `command_palette` | `"Ctrl+Shift+P"` |
| `copy` | `"Ctrl+Shift+C"` |
| `copy_html` | `[]` |
| `copy_mode` | `"Ctrl+Shift+Space"` |
| `detach_session` | `[]` |
| `detach_tab` | `[]` |
| `detach_tab_background` | `[]` |
| `edit_profile` | `[]` |
| `end_script_key_mode` | `"Ctrl+Shift+Escape"` |
| `equalize_splits` | `"Ctrl+Shift+Alt+="` |
| `focus_down` | `"Ctrl+Shift+Down"` |
| `focus_left` | `"Ctrl+Shift+Left"` |
| `focus_right` | `"Ctrl+Shift+Right"` |
| `focus_up` | `"Ctrl+Shift+Up"` |
| `font_bigger` | `["Ctrl+=", "Ctrl++"]` |
| `font_bigger_all` | `["Ctrl+Alt+=", "Ctrl+Alt++"]` |
| `font_reset` | `"Ctrl+0"` |
| `font_reset_all` | `"Ctrl+Alt+0"` |
| `font_smaller` | `"Ctrl+-"` |
| `font_smaller_all` | `"Ctrl+Alt+-"` |
| `goto_tab_1` | `"Alt+1"` |
| `goto_tab_2` | `"Alt+2"` |
| `goto_tab_3` | `"Alt+3"` |
| `goto_tab_4` | `"Alt+4"` |
| `goto_tab_5` | `"Alt+5"` |
| `goto_tab_6` | `"Alt+6"` |
| `goto_tab_7` | `"Alt+7"` |
| `goto_tab_8` | `"Alt+8"` |
| `goto_tab_9` | `"Alt+9"` |
| `jump_prompt_down` | `"Ctrl+Shift+X"` |
| `jump_prompt_up` | `"Ctrl+Shift+Z"` |
| `last_tab` | `[]` |
| `manage_packages` | `[]` |
| `monitor_activity` | `[]` |
| `monitor_silence` | `[]` |
| `move_pane_to_tab` | `[]` |
| `move_pane_to_window` | `[]` |
| `move_tab_left` | `"Ctrl+Shift+Alt+PgUp"` |
| `move_tab_right` | `"Ctrl+Shift+Alt+PgDown"` |
| `new_profile` | `[]` |
| `new_tab` | `"Ctrl+Shift+T"` |
| `new_window` | `"Ctrl+Shift+N"` |
| `new_window_with_profile` | `[]` |
| `next_tab` | `["Ctrl+Tab", "Ctrl+PgDown"]` |
| `notify_on_finish` | `[]` |
| `open_config` | `"Ctrl+Shift+,"` |
| `open_file_manager` | `[]` |
| `open_profile` | `[]` |
| `open_settings` | `[]` |
| `pane_overview` | `"Ctrl+Shift+D"` |
| `paste` | `"Ctrl+Shift+V"` |
| `previous_tab` | `["Ctrl+Shift+Tab", "Ctrl+PgUp"]` |
| `reload_config` | `"Ctrl+Shift+R"` |
| `remove_profile` | `[]` |
| `rename_pane` | `[]` |
| `rename_session` | `[]` |
| `rename_tab` | `[]` |
| `rename_window` | `[]` |
| `reset` | `[]` |
| `resize_down` | `"Ctrl+Shift+Alt+Down"` |
| `resize_left` | `"Ctrl+Shift+Alt+Left"` |
| `resize_right` | `"Ctrl+Shift+Alt+Right"` |
| `resize_up` | `"Ctrl+Shift+Alt+Up"` |
| `rotate_panes_clockwise` | `"Ctrl+Shift+]"` |
| `rotate_panes_counterclockwise` | `"Ctrl+Shift+["` |
| `save_project` | `[]` |
| `save_scrollback` | `[]` |
| `scroll_bottom` | `"Shift+End"` |
| `scroll_page_down` | `"Shift+PgDown"` |
| `scroll_page_up` | `"Shift+PgUp"` |
| `scroll_top` | `"Shift+Home"` |
| `search` | `"Ctrl+Shift+F"` |
| `select_all` | `"Ctrl+Shift+A"` |
| `show_first_output_on_screen` | `[]` |
| `show_hints` | `"Ctrl+Shift+H"` |
| `show_last_output` | `[]` |
| `show_last_visited_output` | `[]` |
| `show_menu` | `[]` |
| `show_tab_menu` | `[]` |
| `show_urls_copy` | `"Ctrl+Shift+Y"` |
| `show_urls_open` | `"Ctrl+Shift+G"` |
| `split_auto` | `[]` |
| `split_down` | `"Ctrl+Shift+O"` |
| `split_left` | `[]` |
| `split_right` | `"Ctrl+Shift+E"` |
| `split_up` | `[]` |
| `swap_down` | `[]` |
| `swap_left` | `[]` |
| `swap_right` | `[]` |
| `swap_up` | `[]` |
| `switch_profile` | `[]` |
| `switch_project` | `[]` |
| `switch_session` | `[]` |
| `toggle_fullscreen` | `"F11"` |
| `toggle_pane_headers` | `[]` |
| `toggle_pane_zoom` | `"Ctrl+Shift+Return"` |
| `toggle_read_only` | `[]` |
| `toggle_redaction` | `[]` |
| `toggle_redaction_bar` | `[]` |
| `toggle_sync_input` | `[]` |
| `unicode_input` | `"Ctrl+Shift+U"` |
| `use_package_shaders` | `[]` |
| `whats_new` | `[]` |
