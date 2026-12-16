<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Agent Fleet

This page tells users how to turn on and configure Agent Fleet, the bundled package that manages coding agents across
Git worktrees and mux sessions in Afterglow. It also tells how agents report their state to it.

## Turn on Agent Fleet

Afterglow installs Agent Fleet in `<datadir>/phosphor-works/afterglow/packages/agent-fleet`, in the package library
(see [bundled packages](PACKAGES.md#bundled-packages)). It does not load until you turn it on:

```sh
afterglow pkg enable agent-fleet
```

The command lists the permissions of Agent Fleet and asks first. **Packages…** in the command palette does the same.
Both write this entry in `config.json`, which you can also write yourself.
`permissions` lists the permissions that you approve. Agent Fleet loads only when it lists all seven:

```json
{
  "Scripts": {
    "packages": {
      "agent-fleet": {
        "enabled": true,
        "permissions": ["terminal.read", "terminal.input", "process", "open_url", "mux", "mux.agent", "remote"]
      }
    }
  }
}
```

The left sidebar, the right inspector, the top bar, the footer and the pane headers show. Run
`afterglow pkg disable agent-fleet`, set `"enabled": false`, or remove the entry, to turn Agent Fleet off. Afterglow
unloads the package and removes its docks.

### Agent sessions

The spawn dialog and `spawn-worker --detach` start detached mux sessions. They are plain sessions by default.
To start [agent sessions](MUX.md) instead, set both of these:

```json
{
  "Scripts": {
    "allowAgentSessions": true,
    "config": { "agent-fleet": { "agent_sessions": true } }
  }
}
```

With `agent_sessions` on and `Scripts.allowAgentSessions` off, the start fails with an error that names the setting.

### Shaders

The package has two shader packs. Run **Use Package Shaders…** from the command palette, or
`aglow run agent-fleet use-shaders`, and select them. You can also set them in `config.json`:

```json
{
  "Shaders": {
    "pane": ["agent-fleet.rim"],
    "overview": "agent-fleet.overview"
  }
}
```

| Pack | What it shows |
| --- | --- |
| `agent-fleet.rim` | A line at the edge of each pane in the color of its agent's state. The line is bright when the state changes, then settles. An idle pane has no line. |
| `agent-fleet.overview` | The flat pane overview, with the number of each card at its bottom. Its rim and halo have a gradient from the blue of the theme through its magenta to its cyan. |

The packs show only while the package is loaded.

## Colors

Agent Fleet takes every color from the theme of its window. The theme is `Colors.theme`, or the colors of the
configuration file or of the profile. When the theme of a window changes, its docks change color at
once. Two windows with different profiles can have different colors. The shader packs take the terminal colors of
their pane. These are the theme colors, until a program in the pane changes them with OSC 4, 10 or 11.

A dark theme gives the bright colors of its palette (8-15) and a light theme gives the normal colors (0-7). A
theme is dark when its background has less luminance than its foreground.

| Role | Theme color |
| --- | --- |
| Text | The foreground |
| Strong text | The foreground, 15% farther from the background |
| Muted text | 65% of the way from the background to the foreground |
| Hints and secondary text, such as branch names and the `idle` state | 50% of the way from the background to the foreground |
| Docks and surfaces | 3% (sidebar) to 22% (an item under the pointer) of the way from the background to the foreground |
| Accent, `working` | Blue (color 4 or 12) |
| `blocked` | Yellow (color 3 or 11) |
| `done` | Green (color 2 or 10) |
| `error` | Red (color 1 or 9) |
| `violet`, mux sessions | Magenta (color 5 or 13) |
| Tinted badges | 16% of the way from the background to the color of the state |
| Text on a solid badge | The background or the foreground, the one with more contrast |

Each text keeps a contrast of at least 4.5 to 1 on the surfaces it sits on, including the rows under the pointer
and the focused rows. A hint keeps at least 3 to 1, after [WCAG 2](https://www.w3.org/TR/WCAG21/#contrast-minimum).
The line of `agent-fleet.rim` keeps at least 3 to 1 on the background. A gray text that has less contrast moves
toward the foreground, then past it. A colored text or line gets lighter on a dark theme and darker on a light one
until it has the contrast. At white or black, a color stops there.

## Workspace layout

Agent Fleet arranges each window around Git worktrees and active agent sessions.

- **Left sidebar (`fleet_sidebar`):** Pins panes and detached mux sessions that need attention at the top. Below that,
  it shows the sections of your own commands (see [Sections and top bar items](#sections-and-top-bar-items)). Then
  it groups active panes and linked worktrees by repository and branch, showing PR badges and diff stats. Click the mode
  button (`⎇` / `⊞`) or run `toggle-sidebar-mode` to switch between worktree grouping and flat window view.
- **Right inspector (`fleet_inspector`):** Has four tabs. Three follow the focused pane: **Chg** (changed files in
  Working or Branch-vs-base scope, with quick Diff, Stage All, Commit and Push buttons), **PR** (GitHub pull request
  status, CI checks via `gh`, and actions to send failing CI logs or unresolved PR comments to the agent), and **WT**
  (create, switch, fan out or remove Git worktrees). The **▲** tab is "Needs you": it lists what waits for you in
  all panes (see [Requests that wait for you](#requests-that-wait-for-you)).
- **Top bar (`fleet_topbar`):** Replaces the tab bar with agent status icons, the items of your own commands, a pill
  that counts what needs you, an overview button (`⊞`) and an inspector toggle (`◫`). A click on the pill shows the
  "Needs you" tab. A tab with an agent pane has the `agent_name` of that pane as its label: the active pane first,
  then the first pane of the tab with a name. Agent sessions that no window shows are named at the right, as
  "NAME is hidden", "NAME and NAME are hidden", or "N are hidden" for more than 2.
- **Pane headers (`fleet_pane`):** Show each pane's agent state, the call that waits for you, branch, diff stats, PR
  badge, progress, the extra fields of the pane, active subagents, a meter of the agent's context window, and a
  `diff` button.
- **Footer (`fleet_footer`):** Shows bound fleet shortcuts, active key modes, and hover details for items in both the
  left sidebar and the right inspector. The keys of `allow`, `deny`, `focus-need` and `hide-tab` show only when you
  bind them. The options `footer_hints` and `footer_note` add hints and a note of your own.

## Interactive diff and review

Run `diff`, click `diff` on a pane header, or click any changed file in the right inspector to open the split-pane diff
and review overlay (`tools/diff_review.py`). It loads each file's diff on demand so large change sets stay responsive.

| Key | Action |
| --- | --- |
| `1`, `2`, `3` | Switch between Working Tree, Staged and Branch-vs-base diff modes |
| `Tab` or `f` | Switch focus between the file list and the diff view, or toggle the file panel |
| `j`, `k`, arrows, `]`, `[` | Move by line or file, or jump to the next or previous file |
| `{` or `}` | Jump to the previous or next diff hunk |
| `/` and `n` / `N` | Filter files in the file list, or search inside the diff |
| `v` | Toggle between Unified and Side-by-Side diff views |
| `c`, `C`, `V`, `d` | Add a line comment, add a file note, select a multi-line range, or delete a comment |
| `L` | Open the list of all review comments across files |
| `S` or Ctrl+S | Send all review comments back to the agent pane (submit or paste only) |
| `s`, `a`, `u`, `x` | Stage or unstage the current file, stage all, unstage all, or discard changes |
| `K`, `P`, `R` | Commit staged changes, push the branch, or open or create a pull request |
| `?`, `r`, `q` or Escape | Show help, refresh Git state, or close the viewer |

The viewer supports mouse clicks on tabs, files and diff lines, and mouse wheel scrolling over either panel. Without
`python3`, the `diff` command falls back to `delta` or `less -R`.

## Spawn agents and worktrees

The `spawn` command checks `PATH` and shows the installed coding CLIs (`agy`, `claude`, `codex`, `opencode`, `aider`,
`gemini`) plus `shell` and any custom presets from `agents` whose command is available. You can launch into the current
directory, a new Git worktree branched from a chosen base branch, or an existing worktree of the repository.

The `spawn-fanout` command launches 2 or 3 agents at once into separate Git worktrees created from a shared branch stem
and base branch, with an optional initial prompt passed directly to agents that accept one (such as `agy -i`, `claude`
or `codex`).

The `worktrees` command creates, focuses, opens shells in, diffs or removes linked worktrees. Removing a worktree checks
for uncommitted changes, asks before forcing removal or deleting the local branch, and refuses to remove the primary
checkout.

### Custom agent presets

Add or override agent entries in `Scripts.config.agent-fleet.agents`:

```json
{
  "Scripts": {
    "config": {
      "agent-fleet": {
        "default_agent": "agy-auto",
        "agents": [
          {
            "id": "agy-auto",
            "title": "Antigravity (auto)",
            "argv": ["agy", "--mode", "auto"],
            "prompt_flag": "-i"
          }
        ]
      }
    }
  }
}
```

Set `prompt_flag` to the option before an initial prompt (`"-i"` for `agy`), to `""` for a positional prompt argument,
or omit it when the command takes no initial prompt.

A preset has these fields:

| Field | Value | What it does |
| --- | --- | --- |
| `id` | Required. At most 48 bytes | The ID of the preset. A preset with the ID of a built-in preset replaces it |
| `title` | At most 80 bytes | The text in the list of programs. The default is the ID |
| `argv` | A list of arguments, none empty, or one program name | The command of the agent, with no shell. No `argv` or an empty list starts the shell |
| `prompt_flag` | A text | The option before an initial prompt |
| `env` | A map of at most 16 variable names to texts. A name has at most 64 letters, digits and `_`, with no digit first. A text has at most 4,096 bytes | The environment variables of the agent and of the check |
| `cwd` | An absolute path, `~` or a path that starts with `~/`, at most 4,096 bytes | The directory of the preset. It is the first choice of the directory dialog |
| `check` | A list of 1 to 64 arguments | A command that runs before the agent starts. The agent starts only when it ends with status 0 |
| `open` | `"split"`, `"tab"` or `"detached"` | The default place of the preset. It is the first choice of the place dialog |

This preset starts an agent with another configuration directory, after a check of that directory:

```json
{
  "id": "worker-2",
  "title": "Worker (second configuration)",
  "argv": ["my-agent"],
  "prompt_flag": "",
  "env": { "MY_AGENT_CONFIG_DIR": "/home/me/.config/my-agent-second" },
  "cwd": "~/work",
  "check": ["test", "-d", "/home/me/.config/my-agent-second"],
  "open": "tab"
}
```

- The check runs with no shell and with the `env` of the preset. It has 10 seconds and can print 64 KiB. A check
  over a limit fails.
- The check runs in the directory of the agent. For a new worktree, it runs in the directory of the pane, before
  Agent Fleet makes the worktree.
- A check that fails starts nothing and makes no worktree. The error shows its status and the first 256 bytes of
  what it printed.
- A check that passes shows what it printed in a notice.
- `spawn-fanout` runs the check of each preset one time, in the directory of the pane, before it makes a worktree.
  Its place dialog starts with the `open` of the first preset.
- A detached session takes the `env` through the `env` program. The values are then part of the command of the
  session, so do not put a secret in `env`.
- A preset with `env` cannot start detached when its `argv` is empty or the first argument of its `argv` has `=`.
  It also cannot when its `env` variables and its `argv` together have more than 61 entries. The place dialog of
  `spawn` has no detached session for such a preset.
- `env`, `cwd` and `check` work only in a pane of this computer. In a pane of another host, the preset starts nothing.
- A preset with a field that breaks a rule starts nothing, and the error names the field. It still replaces the
  built-in preset with its ID.

## Hide a tab

The `hide-tab` command takes the tab of a pane out of its window and keeps its programs running. It is for an agent
that works on with nobody watching. The close button of a tab keeps its meaning: it closes the tab.

```sh
aglow run agent-fleet hide-tab            # in a pane: the tab of that pane
aglow run --pane 12 agent-fleet hide-tab  # the tab of pane 12
```

The command is also in the command palette as "Hide the tab in the background", for the tab of the focused pane.

| Tab | What `hide-tab` does | Output |
| --- | --- | --- |
| A tab of a mux session that has other tabs | Moves the tab to a new session that no window shows (`detach_tab` with the placement `background`). The window stays. | The name of the new session |
| The last tab of a mux session | Detaches the session (`detach_session`). Its window closes, and the session keeps running. | The name of the session |
| A tab of a window that shows no mux session | Nothing. The command fails with exit code 1, because no mux daemon keeps the programs of the tab. | None |

`hide-tab` moves a tab, so it uses the limit of structural effects: 3 each 10 seconds for all of Agent Fleet. Over
the limit, a tab that is not the last one stays, and the command fails with exit code 1. It fails in the same way
when the window refuses the move.

For a last tab, the command prints the name and ends with exit code 0 before the window closes. The close would
otherwise take the exit status from a command that runs in that window. So exit code 0 means there that the command
asked the window to detach. When the window still shows the session 1.5 seconds later, a notification says so. This
occurs at the limit, while a prompt has the keyboard, and when the daemon refuses the detach. For a refusal of the
daemon, the window also shows a notice with the reason.
`afterglow mux ls --json` shows `attached` as `false` after the hide.

The programs keep their process IDs. `afterglow mux ls` lists the session, and the sidebar shows it with the detached
sessions. To see the tab again, run `aglow run agent-fleet attach NAME` with the name that `hide-tab` printed.
`afterglow mux attach NAME` does the same. A tab of a session on another host goes to a session on that host. The sidebar and
`attach` do not reach it: run `afterglow mux attach --ssh DESTINATION NAME`. See [move a tab to the background](MUX.md#move-a-tab-to-the-background).

## Keys

The footer shows the keys that you bind to the package's commands, with `Keybinds.leader` as a short label.
The package binds no keys itself. Bind them in `Keybinds.bindings`:

```json
{
  "Keybinds": {
    "leader": "Ctrl+Space",
    "bindings": {
      "script:agent-fleet.menu": "Leader, F",
      "script:agent-fleet.triage": "Leader, A",
      "script:agent-fleet.overview": "Leader, D",
      "script:agent-fleet.spawn": "Leader, G",
      "script:agent-fleet.diff": "Leader, V",
      "script:agent-fleet.toggle-sidebar": "Leader, B",
      "script:agent-fleet.toggle-inspector": "Leader, I",
      "script:agent-fleet.allow": "Leader, Y",
      "script:agent-fleet.deny": "Leader, N",
      "script:agent-fleet.focus-need": "Leader, Space"
    }
  }
}
```

The fleet menu (`menu`) runs each action with one more key:

| Key | Action |
| --- | --- |
| `a` | Start triage |
| `d` or `o` | Open the pane overview |
| `g` or `s` | Spawn an agent |
| `m` | Fan out agents across parallel worktrees |
| `v` | Open the interactive Git diff and review overlay |
| `i` | Show or hide the right inspector |
| `w` | Manage Git worktrees |
| `c` | Open Git and PR actions |
| `p` | Send failing CI logs or PR comments to the agent |
| `n` or Tab | Focus the next agent that needs attention |
| `b` | Show or hide the left sidebar |
| `r` | Switch the left sidebar between worktree grouping and window view |
| `t` | Show or hide the top bar |
| `f` | Show or hide the footer |
| `h` | Show or hide the pane headers |
| `1` to `9` | Focus that pane of the window, in the order of the tabs |
| Escape or `q` | Close the menu |

Triage (`triage`) focuses each pane that needs attention in turn:

| Key | Action |
| --- | --- |
| Enter or Space | Stay in the pane and end triage |
| `y` | Type the approval into a pane with no request, then go to the next pane. For a pane with a permission request, show the "Needs you" tab |
| `n` | Deny the request of the pane, and end triage |
| `v` or `d` | Open the interactive Git diff and review overlay |
| Tab, `j` or Down | Go to the next pane |
| Escape or `q` | End triage and go back to the pane where it started |

`y` and `n` answer only the pane that triage shows, and only while its agent is blocked.
When the pane has a [request](#requests-that-wait-for-you), triage types nothing:

- `n` denies the first request of the pane, which its header shows. The answer goes to that request.
- `y` allows nothing. The header of a pane can cut a call, and you allow only a call that you see whole. `y` shows the
  "Needs you" tab, which has the whole call and **Allow once**.

The keys answer only in a triage that you started with a key, the palette, a menu or a click. Triage that a program
started or moved with `aglow run` answers nothing and types nothing. A key that you hold down answers once.
A question takes no `y` or `n`: answer it in the "Needs you" tab or in the pane.
When the pane has no request, `y` types `approve_text` and `n` types `deny_text` into the pane.

The fleet's overview (`overview`) has its own keys while it is open:

| Key | Action |
| --- | --- |
| `h`, `j`, `k`, `l` or the arrows | Move the highlight to the next card in that direction, also across tabs |
| Tab or Shift+Tab | Move to the next or the previous card |
| `1` to `9` | Choose that card |
| `n` or `!` | Highlight the next card that needs attention |
| `v` or `d` | Close the overview and open the interactive diff of the highlighted pane |
| `a` | Close the overview and start triage |
| `g` or `s` | Close the overview and spawn an agent |
| `x` | Close the highlighted pane |
| Enter or Space | Choose the highlighted pane |
| Leader, then a key | Run a command of the fleet that you bound to "Leader, key" |
| Escape or `q` | Close the overview |

## Mouse

| Where | Left click | Middle click | Right click |
| --- | --- | --- | --- |
| A pane in the sidebar | Focus the pane | Close the pane, after a confirmation | The pane's menu |
| A worktree in the sidebar or inspector | Focus its pane, or spawn an agent there | | The worktree's menu |
| A detached session in the sidebar | Show the session in a window | End the session, after a confirmation | The session's menu |
| A changed file in the inspector | Open the diff overlay on that file | | Stage, unstage, discard or copy path |
| A CI check in the inspector | Send failing logs to the agent, or open the check URL | | Send logs or open in browser |
| A row of the "Needs you" tab | Focus its pane | | |
| The pill of the top bar | Show the "Needs you" tab. A pill that counts only errors focuses the pane | | |
| A tab in the top bar | Focus the tab | Close the tab | The tab's menu |

A right click opens a menu at the pointer, with the same look and keys as the context menu of the terminal.
Drag a pane in the sidebar onto another pane to move it beside that pane.
The mouse wheel scrolls both the left sidebar and the right inspector.

## Options

Set the options in `Scripts.config.agent-fleet` of `config.json`. A change applies without a restart.
A value of the wrong type takes the default, and a number goes into its range.

| Option | Default | Range | What it does |
| --- | --- | --- | --- |
| `sidebar` | `true` | | Shows the left sidebar |
| `sidebar_width` | `30` | 18 to 80 | The columns of the left sidebar |
| `sidebar_mode` | `"worktree"` | `"worktree"`, `"window"` | Groups panes by repository and worktree, or lists them by window |
| `inspector` | `true` | | Shows the right inspector dock |
| `inspector_width` | `32` | 20 to 80 | The columns of the right inspector |
| `inspector_tab` | `"changes"` | `"changes"`, `"pr"`, `"worktrees"`, `"needs"` | The initial tab of the right inspector |
| `topbar` | `true` | | Shows the top bar in place of the tab bar |
| `footer` | `true` | | Shows the footer |
| `pane_headers` | `true` | | Shows a header on each pane |
| `git` | `true` | | Probes Git branches, worktrees and changed files for local panes |
| `git_refresh_seconds` | `15` | 5 to 300 | The seconds between two reads of a directory's Git state |
| `diff_base` | `""` | 64 bytes | Base branch for branch diffs (empty auto-detects `origin/main` or `main`) |
| `diff_side_by_side` | `false` | | Opens the diff overlay in side-by-side mode by default |
| `pr_status` | `true` | | Queries GitHub pull request and CI check state through `gh` |
| `pr_refresh_seconds` | `60` | 15 to 600 | The seconds between two reads of a branch's pull request state |
| `ports` | `true` | | Finds the TCP ports that the programs of the panes listen on, with `ss` |
| `port_poll_seconds` | `10` | 5 to 120 | The seconds between two reads of the ports |
| `subagent_scan` | `true` | | Reads the subagents that Claude Code lists at the bottom of its screen |
| `subagent_scan_seconds` | `3` | 2 to 30 | The seconds between two reads of each Claude Code pane |
| `pulses` | `true` | | Plays a pulse on a pane when its agent becomes blocked, done or fails |
| `leader_label` | `""` | 16 bytes | The text for `Keybinds.leader` in the footer, such as `SPC` |
| `overview_hints` | `true` | | Shows the keys of the fleet's overview in its badge |
| `approve_text` | `"1\n"` | 64 bytes | What `y` types in triage into a pane with no request |
| `deny_text` | Escape (`"\u001b"`) | 64 bytes | What `n` types in triage into a pane with no request. Escape cancels the dialog of Claude Code. A number is not safe: the dialog can have three or four options, and the third is not always "No" |
| `request_wait_seconds` | `300` | 5 to 540 | The seconds that a request waits for your answer in the "Needs you" tab. Keep it below `Scripts.commandTimeout` and below the `timeout` of the hook |
| `held_request_wait_seconds` | `30` | 5 to 120 | The seconds that a request waits when it holds the dialog of its agent back, as a request of Antigravity does. Keep it below the `timeout` of the hook |
| `needs_command` | `[]` | 1 to 64 arguments | A command, as a list of arguments, whose rows show in the "Needs you" tab (see [Rows of a command](#rows-of-a-command)) |
| `needs_refresh_seconds` | `30` | 5 to 300 | The seconds between two runs of `needs_command` |
| `sections` | `[]` | up to 4 sections | The sections of the sidebar that show the rows of a command (see [Sections and top bar items](#sections-and-top-bar-items)) |
| `topbar_items` | `[]` | up to 4 items | The items of the top bar that show the rows of a command |
| `footer_hints` | `[]` | up to 8 hints | Hints of your own in the footer, after the keys of the package. Each hint has `keys` (1 to 16 bytes) and `label` (1 to 24 bytes), with no control characters. A hint of another shape does not show |
| `footer_note` | `""` | 96 bytes | A muted text at the right of the footer, before the count of panes |
| `signal_channel` | `6` | 0 to 7 | The signal channel of the agent states. Set the `channel` parameter of `agent-fleet.rim` to the same value |
| `agent_sessions` | `false` | | Starts detached sessions as agent sessions (see [Agent sessions](#agent-sessions)) |
| `default_agent` | `""` | 64 bytes | Agent preset ID pinned at the top of the spawn list |
| `agents` | `[]` | up to 32 presets | Custom agent presets merged ahead of the built-in presets (see [Custom agent presets](#custom-agent-presets)) |
| `worktree_dir` | `".worktrees"` | 128 bytes | Directory for newly created worktrees (relative to repo root, `~/...`, or absolute) |
| `worktree_setup_cmd` | `""` | 256 bytes | Optional shell command run inside each newly created worktree |
| `review_submit_mode` | `"ask"` | `"ask"`, `"submit"`, `"paste"` | Whether sending review comments or PR feedback asks, submits with Enter, or pastes only |

A dock that a command shows or hides in all windows stays so after a restart. A later change of its option wins over
the command.

## Report the state of an agent

Each pane has a state: working, blocked (it needs input), done, error or idle. An agent reports it in one of these
ways:

| Way | Example |
| --- | --- |
| An OSC 7501 report on its terminal | `printf '\033]7501;state=blocked:msg=%s\007' "$(printf 'Allow ctest' \| base64)"` |
| The `report` command | `aglow run agent-fleet report blocked "Allow ctest"` |
| The user variable `agent_state` | `afterglow ctl set-user-var agent_state=working` |

Other user variables add details:

| Variable | Value | Where it shows |
| --- | --- | --- |
| `agent_name` | The name of the agent | The sidebar and the pane header |
| `agent_task` | The task of the agent | The sidebar and the pane header |
| `agent_progress` | Done and total steps, such as `2/5` | The sidebar and the pane header |
| `agent_step` | The step that the agent works on | The pane header, after the progress |
| `agent_context` | The used part of the agent's context window in percent, 0 to 100 | The meter of the pane header. Another value shows no meter |
| `agent_limits` | The usage windows of the account: `5h:PERCENT:RESET` and `7d:PERCENT:RESET` with a comma between them. `RESET` is in seconds since the epoch | Agent Fleet does not show it. Other packages and programs read it |
| `agent_pr` | A pull request, such as `#42` | The sidebar and the pane header |
| `agent_port` | A TCP port | The pane header |
| `agent_x_NAME`, with a name of your own | A text | The pane header, as an extra field |

The pane header shows the values of the variables whose name starts with `agent_x_`, in the order of their names,
with ` · ` between them. It shows at most 4 values, each cut to 32 columns. A control character shows as a space.
An empty value removes the field. For example, `afterglow ctl set-user-var agent_x_account=second` shows `second`.
Agent Fleet keeps at most 16 `agent_` variables for each pane, each cut to 64 bytes. It does not keep a 17th
variable until another one is empty.

`report` and `subagent` need the pane of the run: run them in a pane of Afterglow, or in a session of it.
An unknown state exits with status 2.

The shell also gives states: a command that runs is working, a failed command is an error, and a bell in a pane
without the focus is blocked. A state from the shell clears when you focus the pane.

### Subagents

`aglow run agent-fleet subagent` tracks the subagents of the agent in the pane:

| Action | Arguments |
| --- | --- |
| `start` | `ID [NAME] [TEXT...]` |
| `update` | `ID STATE [--name NAME] [TEXT...]` |
| `stop` | `ID [done\|error\|idle] [TEXT...]` |
| `finish-all` | `[done\|error\|idle] [TEXT...]` |
| `clear` | none: removes all subagents of the pane |
| `clear-finished` | none: removes the subagents that ended |

A blocked or failed subagent makes its pane need attention. A subagent that ended stays for 20 seconds, 45 after an
error. The subagents of a pane end when its agent program exits.

## Requests that wait for you

The **▲** tab of the inspector is "Needs you". It lists what waits for you in all panes of Afterglow:

| Entry | What it shows | What you can do |
| --- | --- | --- |
| A permission request | The pane, the tool and the whole call, on as many lines as it needs. ` ⏎ ` marks each line break of the call. For a tool that writes a file, the request shows the tool and the path, and not the content | **Allow once** or **Deny**. A click on the row focuses the pane |
| A question | Each question with its options. A question with one answer has `( )` rows, and one with more answers has `[ ]` rows | Choose the options, or **Other…** for a text of your own, then **Submit**. **In the pane** ends the wait, so that you answer in the terminal |
| A permission request of Antigravity | As a permission request. Antigravity asks nothing in its terminal while the request waits | **Allow once**, **Deny**, or **Ask in the terminal**, which ends the wait so that Antigravity makes its own check |
| A blocked pane with no request | The pane and its status text, and "Answer in the pane" | **Focus**. Agent Fleet cannot answer for this agent |
| A row of `needs_command` | The title, the badge, the lines and the footer of the row | The actions of the row. A click on a row that names a pane focuses the pane |
| A row of `needs_command` with `"merge": "request"`, for the pane of a permission request | One card: the icon of the row, the pane, the tool, the title of the row, the call as code, the lines of the row, **Allow once**, **Deny**, the actions of the row and the footer of the row | As for a permission request, and the actions of the row. The row counts once |

The header of the tab shows the count of its entries, and the `subtitle` of the output of `needs_command`. A card of
a permission request with no row of the command ends with "Also in the terminal. The first answer counts." when the
dialog of the agent's terminal shows at the same time.

A request comes from the hook of an agent (see [Agent hooks](#agent-hooks)). The hook sends the request and waits
for your answer. Your answer goes back through the hook, as the decision of that hook. Agent Fleet types no key for
it, so an answer can never go to another dialog. For Claude Code, the dialog of the agent's terminal shows at the
same time, and the first answer counts. For Antigravity, the dialog comes only after the request (see
[Antigravity](#antigravity)).

- A request stays in the memory of the package. It does not go to the saved state, to a user variable or to a log,
  and `afterglow ctl` does not show it.
- A request waits for `request_wait_seconds`, and a request of Antigravity for `held_request_wait_seconds`. Then
  it leaves the tab, and you answer in the terminal.
- A request also leaves the tab when its agent goes on, when the program of its pane ends, and when no window
  shows its pane. An answer to a request that is gone does nothing, and a notice says so.
- Claude Code tells no hook when you answer in its terminal. The request then stays in the tab until the agent
  reports again. After an allow, that is at the end of the call. After a deny, it is at the next step of the agent.
  An answer in the tab in that time changes nothing, because Claude Code has its answer already.
- The hook withholds a call that matches a secret pattern. The patterns find a token, a private key and a password
  option. They also find a name that tells of a secret before `=` or `:`, an env file and a key file.
  A text over 65,536 characters also counts as a secret. Such a call does not go to Afterglow.
  Its pane shows "withheld, answer in the terminal" and has **Focus** only.
  The patterns do not find every secret. Do not rely on them for a call that you must keep private.
- A status text, a user variable and the text of a subagent show "withheld" when they match a secret pattern.
  A text that only names a secret, such as "Fix token: refresh", also shows "withheld".
- The tab shows a call whole or not at all, so that you never allow a part that you did not see. The hook sends no
  call over 1,000 bytes. Its pane shows "too long to show, answer in the terminal" and has **Focus** only.
  The hook sends each run of spaces and tabs of a call as one space, with no empty lines and no indentation.
  A character that does not show (a control, a character with no width, a blank character of another script) also
  goes as one space.
- A shell call shows its command. A shell call with a field that changes how the command runs, such as
  `dangerouslyDisableSandbox`, shows its whole input as JSON.
- A request of a tool that writes a file (`Write`, `Edit` and others) shows the tool and the path, with
  "(the terminal shows the content)". **Allow once** then allows a content that the tab does not show. Answer in the
  terminal when the content matters.
- Only the left mouse button answers. A press that an accessibility client sends answers nothing (see
  [Assistive technology](#assistive-technology)).
- The buttons of the tab can move or come with no action of yours. A request ends with no answer, a new request
  moves the entries below it, the scroll goes back at a change of the focus, or a program shows the tab.
  For 1 to 2 seconds after that, **Allow once**, **Deny** and **Submit** answer nothing.
  A notice tells you to press again.
- A request of a subagent shows the name of the subagent after the pane.
- A request from a [mux session of another host](MUX.md#script-commands-in-a-session-pane) shows the host. It needs
  `Terminal.sshRemoteCommands`, as every remote command.
- At most 8 requests wait at once, and at most 4 of one pane. The agent of the next request asks in its terminal.
- Antigravity has no event for a call that needs approval. Without `--wait` on its `PreToolUse` hook, its panes are
  blocked panes with no request. With `--wait`, each call that the hook matches is a request
  (see [Antigravity](#antigravity)).

### Answer with a key

The commands `allow` and `deny` answer the oldest open permission request, as its buttons do. They answer only
from a key or the palette. A run from a program, such as `aglow run`, answers nothing and ends with
status 2. A palette row that an accessibility client pressed counts as a run from a program.

- `allow` answers only when the "Needs you" tab of the focused window shows the whole card of the request. Else it
  shows the tab, scrolled to the top of the card, and answers nothing, so that you read the call first. Run it again
  to allow.
- A card taller than the tab never shows whole. `allow` never allows its call: use the **Allow once** button of the
  card.
- When the entries of the tab moved a moment ago, `allow` answers nothing and keeps the scroll. Run it again.
- `deny` needs no visible card.
- Neither command prints the call. They print `allowed`, `denied`, or why they did nothing.

The command `focus-need` focuses the pane of the first entry of the tab: a request, then a blocked pane, then a row
of `needs_command` that names a pane. With nothing to act on, each command prints why and does nothing. The palette
lists the 3 commands, and the footer shows their keys when you bind them (see [Keys](#keys)).

### Assistive technology

Only your mouse or your keyboard answers a request.
A screen reader presses a button through the accessibility bus of the session. Any program on that bus can send the
same press, and Agent Fleet cannot tell the two apart. Thus a press from that bus answers no request.
With a screen reader, answer a request in the terminal of the agent. **Focus** takes you to its pane.

| Item | A press of an accessibility client | Reason |
| --- | --- | --- |
| **Allow once**, **Deny**, **Submit**, **Ask in the terminal**, **In the pane** | Answers nothing and ends no wait. A notice tells you to press with the mouse, or to answer in the terminal | The press would answer the request, or end its wait |
| An option of a question, **Other…** | Changes nothing, with the same notice | The options are a part of the answer that **Submit** sends |
| The palette rows of `allow` and `deny` | Answer nothing. A notice says why | The commands answer as the buttons do |
| **Focus**, a row, a pane in the sidebar, the label of a pane header, a tab of the top bar | Focuses the pane or the tab | A focus answers nothing. Any client can already focus a pane (see [pane actions](DESKTOP.md#pane-actions)) |
| The tabs and the scopes of the inspector, the pill of the top bar, the buttons that show or hide a dock | Shows or hides, as a click does. The buttons of a "Needs you" tab that such a press showed answer nothing for 1 to 2 seconds | They change only what shows |
| The buttons that start the menu, triage or the overview | Starts the mode. The keys of that mode answer nothing and type nothing, as in a mode that a program started | The keys of the user must not answer in a mode that the user did not start |
| An action of a row of `needs_command`, `sections` or `topbar_items` | Runs the argument list of the action, as a click does | The action runs a command that your own command printed. Agent Fleet answers no request with it |
| Every other item (Git actions, worktrees, spawn, **diff** and **×** of a pane header) | As a click | They answer no request |

- After a press from that bus, the keys of a menu or a triage that you started answer nothing and type nothing.
  Start the mode again with a key or a click.
- A row action runs for every press. When a program on that bus must not approve a call, give a row no action that
  approves it.
- An accessibility client reads the names of the docks and of their buttons, and no other text of them. It gets the
  pane and the tool of a request, and "The call shows in the terminal of the agent" in place of the call. It gets
  the number of each option of a question, and not its text. The buttons have names such as "Allow Bash once, PANE".
- In the card of a request, a client gets none of the title, the lines and the footer of the merged row of
  `needs_command`. It gets the titles of the actions of that row, because they are the names of their buttons.
- The same holds for the pane header and for a row with `pane_details`: they tell a client that a request waits.
- Afterglow gives the text of each pane to accessibility clients (see
  [desktop integration](DESKTOP.md#terminal-text)). The dialog of the agent shows the call in its pane, so a client
  can read the call there. Agent Fleet does not change that.

### The request command

`aglow run agent-fleet request` reads one request as JSON on standard input. The run prints
`{"waiting":true,"wait_seconds":N}` when the request shows, and one line at its end:

| Line | Cause |
| --- | --- |
| `{"decision":"allow"}` | You allowed the call. For a question, the line also has `"answers"`, with the text of each question and its answer. Several answers of one question have `, ` between them |
| `{"decision":"deny"}` | You denied the call |
| `{"decision":"none","reason":"..."}` | No answer: the time ended, the agent went on, the pane closed, or too many requests wait already |

| Field of the request | Value |
| --- | --- |
| `kind` | Required. `"permission"` or `"question"` |
| `tool` | The name of the tool, a string of at most 64 bytes |
| `holds_dialog` | `true` when the agent cannot ask in its terminal before the run ends. The request then waits `held_request_wait_seconds`, and the tab has **Ask in the terminal** |
| `text` | The call, a string of at most 1,024 bytes. A permission request needs `tool` or `text` |
| `agent`, `agent_name` | The ID and the name of the subagent that asks |
| `questions` | For a question: 1 to 4 objects with `question` (1 to 512 bytes on one line), `header`, `multi` and `options`. `options` has at most 8 objects with `label` (1 to 128 bytes on one line) and `description` |

The tool, the text and the names of the subagent must have only characters that show. A control, a bidirectional
control, a character without a width and a blank character other than the space break this rule. A question, a
header, a label and a description must have no control and no bidirectional control.
A request that breaks a rule ends the run with status 2. A run with no pane, or with no window that shows the pane,
ends with status 1. A program that sends a request must report its pane blocked after the `waiting` line.
When its agent goes on, the program must report another state. That report ends the request.

### Rows of a command

`needs_command` names a command of your own that tells what else waits for you, such as a pull request that is
ready. Agent Fleet runs it with no shell, each `needs_refresh_seconds` and after each action. The command prints
JSON, `{"rows": [...]}` or the list of rows itself:

```json
{
  "subtitle": "2 open",
  "tone": "violet",
  "rows": [
    {
      "title": [{ "text": "checks passed " }, { "text": "T-12", "tone": "accent" }],
      "state": "done",
      "badge": "3m",
      "lines": ["pull request 70", [{ "text": "next: " }, { "text": "merge", "tone": "done" }]],
      "pane_var": { "name": "agent_name", "value": "worker-1" },
      "actions": [
        { "title": "Show", "argv": ["xdg-open", "https://example.org/pull/70"] },
        { "title": "Reply", "argv": ["my-status", "reply", "70"], "prompt": "Your reply" }
      ],
      "footer": "The worker waits for the merge"
    }
  ]
}
```

| Field of the output | Value |
| --- | --- |
| `subtitle` | At most 64 bytes. It shows after the title of the section, or of the "Needs you" tab, with ` · ` before it |
| `tone` | A tone (see below). The title of a section has this color, and so has the stripe of a row with no state. In the "Needs you" tab, the icon of a row with no state has this color |

| Field of a row | Value |
| --- | --- |
| `title` | Required. A text of at most 128 bytes |
| `state` | `working`, `blocked`, `done`, `error` or `idle`: the icon of the row and the color of its stripe |
| `icon` | One character of at most 4 bytes and 1 column, not a space and not a control character. It shows in place of the icon of the state, in the same color |
| `badge` | At most 16 bytes, at the right of the title in the color of the state |
| `meter` | A number from 0 to 100. A section shows it as a meter with the percentage. The "Needs you" tab does not show it |
| `meter_label` | At most 12 bytes. With a label, the meter has a line of its own under the title: the label, the meter and the percentage. The badge then shows at the right of the title |
| `lines` | At most 8 texts, each at most 256 bytes |
| `pane_var` | The `name` (at most 64 bytes) and the `value` (at most 64 bytes) of an `agent_` user variable. A click on the row focuses the first pane whose variable `name` has exactly this value |
| `merge` | `"request"`: for a row of `needs_command` whose `pane_var` names the pane of an open permission request. The row shows inside the card of that request, and counts once. Without it, the row is a card of its own. Another value is as if the field was absent |
| `pane_details` | `true`: a section shows the state of the linked pane under the lines of the row. That is the context meter of the agent when the row has no `meter`, the open request as `▲ asks: CALL`, and up to 4 subagents as `└ ICON NAME` |
| `layout` | `"options"`: each action is a line of its own, as wide as the dock. Without it, the actions are buttons on one line |
| `actions` | At most 4 actions, each with a `title` (at most 24 bytes) and an `argv` list of 1 to 64 arguments, each at most 4,096 bytes. An action with `prompt` (at most 128 bytes) asks for a text first (see below) |
| `footer` | At most 256 bytes, a muted line after the actions |

A text is a string, or a list of 1 to 16 parts. Each part has `text`, a string, and can have `tone`. The parts show
one after the other, each in the color of its tone. The text of all parts together has the limit of the field.

| Tone | Color |
| --- | --- |
| `muted`, `strong` | The muted text and the strong text of the theme |
| `accent` | The accent color |
| `working`, `blocked`, `done`, `error`, `idle` | The color of that state |
| `violet` | The magenta of the theme |

These values are as if the field was absent:

- A field of another type.
- A state or a tone that is not in the list.
- A meter out of the range.
- A line with more than 16 parts, or with a part that has no `text`. The line does not show.

These values refuse the whole output:

- A row with no title. A title with more than 16 parts, or with a part that has no `text`, is no title.
- An action with no title or no `argv` list.
- An action with a `prompt` and 64 arguments: the text has no room.
- Output that is not JSON.

Control characters in a text show as spaces. Empty output gives no rows.

An action runs only the `argv` list that the command printed for its row. Agent Fleet uses no shell, so a `;` or a
`$` in an argument is text. An action with a `prompt` opens a dialog with that title. The text that you type goes
after the `argv` list as one more argument, also with no shell. A text of spaces only, a text over 4,096 bytes,
**Cancel**, or rows that changed while the dialog was open run nothing.
A click on a row that the command has replaced since the tab drew it runs nothing. The tab then shows the new rows.
One action runs at a time. A click while an action still runs gives a notice, and runs nothing.

| Limit | Value | At the limit |
| --- | --- | --- |
| Rows | 32 | The tab shows one error row |
| Output of the command | 64 KiB | The tab shows one error row |
| Run time of the command or of an action | 5 seconds | Afterglow stops it. The tab shows one error row |

## Sections and top bar items

The options `sections` and `topbar_items` show the rows of commands of your own in the sidebar and in the top bar.
A section can list other programs that you manage, and a top bar item can show a short status text. Agent Fleet
runs each command with no shell and reads its rows. The format and the limits of the rows are those of
[Rows of a command](#rows-of-a-command).

```json
{
  "Scripts": {
    "config": {
      "agent-fleet": {
        "sections": [
          { "id": "workers", "title": "Workers", "command": ["my-status", "rows"], "refresh_seconds": 30 }
        ],
        "topbar_items": [
          { "id": "queue", "command": ["my-status", "queue"], "refresh_seconds": 60 }
        ]
      }
    }
  }
}
```

| Field of an entry | Value |
| --- | --- |
| `id` | Required. 1 to 32 letters, digits, `_` or `-`. Each section has another ID, and each top bar item has another ID |
| `title` | For a section: its header, at most 32 bytes. The default is the ID |
| `command` | Required. A list of 1 to 64 arguments, never one shell string |
| `refresh_seconds` | The seconds between two runs of the command, from 5 to 300. A number out of the range goes into it. The default is 30 |
| `place` | For a section: `"top"` (the default) or `"bottom"`. A section at the bottom shows below a rule at the bottom of the sidebar, in at most half of its lines, and in 2 lines at least when the sidebar has room. It does not scroll with the other parts. A line at the end tells how many lines have no room |

A section shows these parts of each row:

| Part | Where it shows |
| --- | --- |
| `title` and `state` | The first line of the row, with the icon of the state. Each line of the row starts with a stripe `▎` in the color of the state, or in the tone of the output for a row with no state |
| `meter` | At the right of the first line, as 5 cells and the percentage. With `meter_label`, on a line of its own |
| `badge` | At the right of the first line, when no meter shows there |
| `lines` | One line each under the title, cut to the width of the sidebar |
| `pane_details` | The context, the request and the subagents of the linked pane, under the lines |
| `actions` | Buttons under the lines, or one line each with `"layout": "options"` |
| `footer` | A muted line after the actions |
| `pane_var` | A click on the row focuses the pane. The row of the focused pane has the background of a focused row |

The header of a section shows its title, the count of rows and the `subtitle` of the output.

A top bar item shows the titles of the first 2 rows of its command. Each title is cut to 32 columns and has the
color of its state, or the colors of its parts. A click on a text whose row has a `pane_var` focuses the pane. An
item shows no meter, no lines and no actions. The items take at most half of the columns of the bar, and a text
with no room does not show. The items do not show while triage or the fleet menu has the keys.

The rows of a section or of an item do not count in the pill of the top bar. For a row that waits for you, use
`needs_command`.

### Read the rows again

Agent Fleet runs a command again after its `refresh_seconds`, and after each action of its rows. A program that
changes what a command tells can ask for a new run at once:

```sh
aglow run agent-fleet refresh workers
```

- `refresh ID` runs the command of the section and of the top bar item with that ID, and nothing else. It prints
  `refreshed`. An ID that names nothing gives an error and status 2. An entry that breaks a rule has no command to
  run.
- `refresh` with no ID runs every command again: those of `sections`, `topbar_items` and `needs_command`. It also
  reads the Git and pull request state again.
- A refresh while the command still runs starts one more run after that run ends.
- From a program that runs outside a pane, `aglow run` needs the display of the window or `AFTERGLOW_SOCKET`.

### Actions and limits

An action of a row runs only the `argv` list that the command printed for that row, with no shell. A click on a row
that the command has replaced since the dock drew it runs nothing. One action of a section runs at a time.

| Limit | Value | At the limit |
| --- | --- | --- |
| Sections, and top bar items | 4 each | The entries after the fourth do not show |
| Rows of a command | 32 | The section shows one error row, and the item one error text |
| Output of a command | 64 KiB | The section shows one error row, and the item one error text |
| Run time of a command or of an action | 5 seconds | Afterglow stops it. The section shows one error row, and the item one error text |
| Fields of an entry | The rules of the table of fields | The section shows one error row that names the rule, and the item one error text. An entry with no ID, or with the ID of an earlier entry, has the name `#` and its place in the list |

## Agent hooks

The package has hooks that report the state of Claude Code and Antigravity (`agy`) for you. Afterglow installs them
as two programs beside `afterglow`, so the hook commands below name a program, not a path in the package. They run the
hooks of the package that is installed with them, also before you turn the package on.

| Program | What it does |
| --- | --- |
| `aglow-session-start` | Gives the agent a short card about Afterglow at the start of a session. Outside Afterglow it gives nothing. |
| `aglow-agent-hook` | Reports the state of the agent and of its subagents. It also sets `agent_pr` from `gh pr create` and `agent_port` from a server that starts to listen. With `--wait`, it sends the permission requests and the questions of Claude Code, and the calls of Antigravity, to the "Needs you" tab. With `--statusline`, it sets `agent_context` and `agent_limits`. |

The hooks need `python3`. Without it, `aglow-agent-hook` reports only a STATE that you give, and the card is shorter.
A copy of the package that you change (`afterglow pkg fork agent-fleet`) has the same hooks in its `hooks` directory,
as `aglow-agent-hook.sh` and `aglow-session-start.sh`. Name those paths in the hook commands to run your copy.
A hook writes the state to the terminal of the agent. When the agent gives the hook no terminal, the hook runs
`aglow run agent-fleet report`.

### Claude Code

Add the hooks to `~/.claude/settings.json`:

```json
{
  "hooks": {
    "SessionStart": [{ "hooks": [{ "type": "command", "command": "aglow-session-start --claude" }] }],
    "UserPromptSubmit": [{ "hooks": [{ "type": "command", "command": "aglow-agent-hook --hook" }] }],
    "PreToolUse": [{ "hooks": [{ "type": "command", "command": "aglow-agent-hook --hook" }] }],
    "PostToolUse": [{ "hooks": [{ "type": "command", "command": "aglow-agent-hook --hook" }] }],
    "PostToolUseFailure": [{ "hooks": [{ "type": "command", "command": "aglow-agent-hook --hook" }] }],
    "PermissionRequest": [{ "hooks": [{ "type": "command", "command": "aglow-agent-hook --hook --wait", "timeout": 330 }] }],
    "PermissionDenied": [{ "hooks": [{ "type": "command", "command": "aglow-agent-hook --hook" }] }],
    "Notification": [{ "hooks": [{ "type": "command", "command": "aglow-agent-hook --hook" }] }],
    "SubagentStart": [{ "hooks": [{ "type": "command", "command": "aglow-agent-hook --hook" }] }],
    "SubagentStop": [{ "hooks": [{ "type": "command", "command": "aglow-agent-hook --hook" }] }],
    "TaskCreated": [{ "hooks": [{ "type": "command", "command": "aglow-agent-hook --hook" }] }],
    "TaskCompleted": [{ "hooks": [{ "type": "command", "command": "aglow-agent-hook --hook" }] }],
    "Stop": [{ "hooks": [{ "type": "command", "command": "aglow-agent-hook --hook" }] }]
  },
  "statusLine": { "type": "command", "command": "aglow-agent-hook --statusline" }
}
```

| Part | What it does |
| --- | --- |
| `--wait` on `PermissionRequest` | Sends each permission request and each question (`AskUserQuestion`) to the "Needs you" tab, and returns your answer there as the decision of the hook. Claude Code shows its own dialog at the same time, and the first answer counts. Without `--wait`, the hook only reports that the pane is blocked |
| `"timeout": 330` | Stops the hook 30 seconds after `request_wait_seconds` (300 by default). Set it 30 seconds above that option |
| `PostToolUseFailure` and `PermissionDenied` | Report that the agent goes on after a call that failed or that Claude Code denied. The request of that call then leaves the tab |
| `TaskCreated` and `TaskCompleted` | Set `agent_progress` to the done and total tasks of the session, and `agent_step` to the subject of the oldest open task. When every task is done, the next task starts a new count |
| `statusLine` | Sets `agent_context` and `agent_limits` from the status line data of Claude Code. A field that Claude Code does not give leaves its variable as it is |

`aglow-agent-hook --statusline` prints nothing itself. To keep a status line of your own, give its command after
`--`, such as `aglow-agent-hook --statusline -- ~/.claude/statusline.sh`. That command gets the same JSON on
standard input, and Claude Code shows what it prints.

`--wait` has an effect only on `PermissionRequest`. A plan (`ExitPlanMode`) and a call that the hook withholds stay
in the terminal. Without `python3`, `--hook --wait` sends no request, and `--statusline` only runs its command.
With `--wait`, the hook runs `aglow run agent-fleet request`, which needs `AFTERGLOW_PANE_ID` and a window that
shows the pane. In a session that no window shows, the hook does not wait, and Claude Code asks in its terminal.
The hook keeps the tasks of each session in `$XDG_RUNTIME_DIR/afterglow-agent-fleet`, for 24 hours. Without
`XDG_RUNTIME_DIR`, the hook sets no `agent_progress` and no `agent_step`.

### Antigravity

Add the hooks to `~/.gemini/config/hooks.json`:

```json
{
  "afterglow-fleet": {
    "SessionStart": [{ "type": "command", "command": "aglow-session-start --agy", "timeout": 5 }],
    "PreInvocation": [{ "type": "command", "command": "aglow-agent-hook --agy", "timeout": 5 }],
    "PostToolUse": [
      {
        "matcher": "run_command|edit_file|write_file|replace_file_content|multi_replace_file_content|invoke_subagent|manage_subagents|swarm|run_workflow|mcp__afterglow__.*",
        "hooks": [{ "type": "command", "command": "aglow-agent-hook --agy", "timeout": 5 }]
      }
    ],
    "Stop": [{ "type": "command", "command": "aglow-agent-hook --agy", "timeout": 5 }]
  }
}
```

The hooks keep the subagents of an Antigravity pane in `$XDG_RUNTIME_DIR/afterglow-agent-fleet`, a directory that
only you can read. Without `XDG_RUNTIME_DIR`, a subagent of Antigravity does not get the name of its role.

Antigravity reads the output of a `PreToolUse` hook as a permission decision. `aglow-agent-hook --agy` gives no
decision for that event. Only `--agy --wait` gives one, and only the decision that you gave in the "Needs you" tab.

#### Answer the calls of Antigravity in the "Needs you" tab

This is optional. Add a `PreToolUse` entry with `--wait` to the same `afterglow-fleet` object:

```json
{
  "afterglow-fleet": {
    "PreToolUse": [
      {
        "matcher": "run_command",
        "hooks": [{ "type": "command", "command": "aglow-agent-hook --agy --wait", "timeout": 40 }]
      }
    ]
  }
}
```

The hook sends each call that the `matcher` names to the "Needs you" tab, and waits for your answer:

| Your answer | What the hook returns | What Antigravity does |
| --- | --- | --- |
| **Allow once** | `{"decision":"auto_approve"}` | It runs the call, unless one of your rules says to ask or to deny |
| **Deny** | `{"decision":"deny","reason":"..."}` | It does not run the call |
| **Ask in the terminal** | No decision, at once | It makes its own check, and asks in its terminal when its rules say so |
| No answer in `held_request_wait_seconds` | No decision | The same |

Know these limits before you turn it on:

- Antigravity tells no hook whether it would ask about a call. So each call that the `matcher` names waits for your
  answer, also a call that Antigravity would run with no question. Keep the `matcher` to the tools that you want to
  see, such as `run_command`.
- The hook of Antigravity runs before its own check. While a request waits, Antigravity shows no question in its
  terminal. Its question comes only after the wait, or after **Ask in the terminal**.
- **Allow once** does not override your rules. Antigravity can still ask after it.
  Its release notes name three such cases: the policy of an administrator, an exit from the sandbox, and a file
  with an "always ask" rule.
- The wait is `held_request_wait_seconds` (30 by default), not `request_wait_seconds`. Set the `timeout` of the hook
  10 seconds above it. Antigravity stops a hook at its `timeout`, and then makes its own check.
- The hook returns no decision in every other case, and Antigravity makes its own check:

  | Case | What you see |
  | --- | --- |
  | The call matches a secret pattern, or is over 1,000 bytes | No request |
  | The name of the tool is over 64 bytes, or has a character that does not show | No request |
  | The hook runs outside Afterglow or without `python3`, `aglow` is not in `PATH`, or no window shows the pane | No request |
  | 8 requests wait already, or 4 of the pane | No request |
  | The pane or its subagent reports another state | The request leaves the tab |

- After a request ends with no decision, the pane stays blocked. The hook cannot know whether Antigravity asks in
  its terminal then. The next `PostToolUse`, `Stop` or first `PreInvocation` event ends the blocked state. So name in
  the `PreToolUse` `matcher` only tools that the `PostToolUse` `matcher` also names.
- In that time, `y` and `n` of triage type `approve_text` and `deny_text` into the pane, as for every blocked pane
  with no request. Use them only when Antigravity shows its question.
- A request shows the command that runs. A call with a field that changes how it runs, such as `BypassSandbox`,
  shows its whole input as JSON.
- A request of a tool that writes a file shows the tool and the path, with "(the request does not show the
  content)". It does not show the content or the other fields, such as `Overwrite`. After **Allow once**, no dialog
  shows them. Leave such tools out of the `matcher`, or answer with **Ask in the terminal**.
- A call of a subagent shows the name of the subagent after the pane.
- The hook tells a subagent by `rootConversationId`, which the CLI of Antigravity sends from version 1.5.22.

### The afterglow-terminal skill

The skill tells an agent when Afterglow helps more than a one-shot shell command. Copy it to the skills of the agent:

```sh
mkdir -p ~/.claude/skills/afterglow-terminal
cp "$(afterglow pkg path agent-fleet)/skills/afterglow-terminal/SKILL.md" ~/.claude/skills/afterglow-terminal/
```

For Antigravity, the directory is `~/.gemini/config/skills/afterglow-terminal`.
To give an agent the MCP server of Afterglow, see [The MCP server](MCP.md).

## Signals

The package sets the state of each pane on the signal channel of `signal_channel`, 6 by default:

| Value | State |
| --- | --- |
| 0 | idle |
| 1 | working |
| 2 | blocked |
| 3 | done |
| 4 | error |

The packs and scripts of a pane share its eight channels. The [Glasshouse](../examples/glasshouse/README.md) and
[Phosphor](../examples/phosphor/README.md) examples use channels 0 to 4. Give Agent Fleet a channel that the other
packs and scripts of your panes do not use.

## Limits

| Limit | Value | At the limit |
| --- | --- | --- |
| Subagents of a pane | 32 | A new one takes the place of the oldest that ended. While all 32 run, a new one is not shown. |
| Requests that wait at once | 8, and 4 of one pane | The run of the next request ends at once with no decision, and its agent asks in its terminal. |
| Call of a request | 1,000 bytes from the hook, 1,024 bytes for the `request` command | The hook sends no request, and the pane shows "too long to show, answer in the terminal". The command refuses the request with status 2. |
| Text that the hook checks for a secret | 65,536 characters | A longer text counts as a secret. The hook withholds it. |
| Tasks of a session that the hook counts | 256 | The hook drops the oldest task. |
| Subagent rows under a pane in the sidebar | 8 | The last row counts the others. |
| Length of a subagent ID | 128 bytes | The command fails with status 2. |
| Changed files listed per scope in the inspector | 150 | Extra files still open in the interactive diff overlay. |
| Worktrees listed per repository | 64 | Extra worktrees are omitted from the sidebar and inspector. |
| Parallel fan-out workers per batch | 3 | Matches Afterglow's structural limit of 3 new panes or sessions in 10 seconds. |
| Diff lines loaded per file in the diff overlay | 30,000 lines or 1.5 MiB | Remaining lines are truncated with a notice. |
| Tabs in the top bar | 24, and the room of the bar | The bar shows the tabs nearest to the active tab, and counts the others at each end. |
| Effects of the package in two seconds | 18 effects and 56 docks | Afterglow allows 20 effects and 60 docks in each second. Background work waits for the next second. A dock that waits shows at a later tick. |

## Troubleshooting

| Problem | Cause and solution |
| --- | --- |
| Package shows as `needs-approval` after an update | Agent Fleet added the `open_url` permission. Run `afterglow pkg enable agent-fleet` or approve it in **Packages…**. |
| No dock shows | The package is not in your scripts directory. Run `afterglow ctl scripts` and look for `agent-fleet`. |
| PR tab says `gh CLI not installed` or unavailable | Install and authenticate `gh`, then click `↻` in the inspector or run `refresh`. |
| A pane stays idle while its agent works | The agent reports no state. Add the [agent hooks](#agent-hooks), or report with `aglow run agent-fleet report`. |
| A blocked pane of Claude Code shows "Answer in the pane" and no buttons | The `PermissionRequest` hook has no `--wait`, or its `timeout` is below `request_wait_seconds`. The hook withheld the call, or the call is over 1,000 bytes, or the name of its tool is over 64 bytes. A question has a control character. No window showed the pane when the agent asked. `aglow` is not in `PATH`. Too many requests waited already. The request waited longer than `request_wait_seconds`. |
| Antigravity waits before each command, and its terminal shows no question | The `PreToolUse` hook has `--wait`. Each call that its `matcher` names waits for your answer in the "Needs you" tab, for `held_request_wait_seconds`. Press **Ask in the terminal**, lower the option, or narrow the `matcher`. |
| A section of the sidebar shows "The command failed", or the top bar shows `✕` and the ID of an item | The command of the entry broke a limit, ended with a status other than 0 or printed no JSON, or the entry breaks a rule. The text tells which. |
| A spawn fails with "The check of the preset … failed" | The `check` command of the preset ended with a status other than 0. The error shows what it printed. |
| The "Needs you" tab shows "The command failed" | The command of `needs_command` broke a limit, ended with a status other than 0 or printed no JSON. The row tells which. |
| The pane header shows no context meter | The status line of the agent does not run `aglow-agent-hook --statusline`, or the session has no context data yet. |
| `report` fails with "no pane" | The run has no pane. Run it in a pane of Afterglow, where `AFTERGLOW_PANE_ID` is set. |
| The rim shows the wrong color | Another pack or script uses the same signal channel. Change `signal_channel` and the `channel` parameter of `agent-fleet.rim`. |
| A detached spawn fails with `Scripts.allowAgentSessions` | `agent_sessions` is on. Turn on `Scripts.allowAgentSessions`, or turn off `agent_sessions`. |

## See also

- [Luau packages and saved state](PACKAGES.md)
- [Luau scripting](SCRIPTING.md)
- [The mux daemon](MUX.md)
- [Shaders](SHADERS.md)
