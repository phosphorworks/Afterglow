<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Agent Fleet

Agent Fleet is a Luau package that shows the coding agents that run in Afterglow, such as Claude Code, Antigravity
(`agy`), Codex and Aider. It shows which agent works, which one waits for you and which one is done, in panes and in
detached mux sessions. Afterglow installs it, but it does not load until you turn it on.

## Contents

| Part | What it does |
| --- | --- |
| Sidebar | A dock at the left of each window. It lists the agents that need attention, the panes of this window and of the other windows, and the detached mux sessions. A pane's subagents show under it. |
| Inspector | A dock at the right of each window. It shows the changed files, the pull request and the worktrees of the focused pane. Its "Needs you" tab lists the permission requests and the questions that wait for you, with their answers. |
| Top bar | A dock in place of the tab bar. It shows the state of each tab and the count of what needs you. |
| Footer | A dock at the bottom with the keys of the fleet's commands, and the details of the sidebar item under the pointer. |
| Pane headers | One row at the top of each pane with its agent's state, the call that waits for you, Git branch, task and context meter. |
| Fleet menu | A key mode that runs each fleet action with one key. |
| Triage | A key mode that goes through the agents that need attention and answers their prompts. |
| Overview mode | Keys for the pane overview: directions, numbers and the fleet's actions. |
| Spawn dialog | Starts an agent in a split, a tab or a detached mux session, also in a new Git worktree. |
| Colors | `theme.luau` takes the colors of each dock from the roles that Afterglow derives from the theme of its window (`Window.theme.roles`). The window chrome starts from the same roles. |
| `shaders/rim` | `agent-fleet.rim`, a line at the edge of each pane in the color of its agent's state. |
| `shaders/overview` | `agent-fleet.overview`, the flat overview with the number of each card at its bottom. |
| `hooks/` | Hooks that report the state of Claude Code and Antigravity, send the requests of Claude Code and Antigravity, and give a card for the start of a session. Afterglow installs them as the programs `aglow-agent-hook` and `aglow-session-start`. |
| `skills/afterglow-terminal` | A skill that tells an agent when Afterglow helps more than a one-shot shell command. |

## Use

1. Turn the package on with `afterglow pkg enable agent-fleet`.
2. Bind the commands to keys in `Keybinds.bindings`, such as `script:agent-fleet.menu`.
3. Add the hooks to your agents, so that they report their state.

[Agent Fleet](../../../docs/AGENT-FLEET.md) tells each step, the keys, the options, the hooks and the limits.

## License

GPL-3.0-or-later, except the shader packs in `shaders/`, which are LGPL-2.1-or-later. The texts are in
[LICENSES](../../../LICENSES).
