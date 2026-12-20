<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Agent Fleet

Agent Fleet is a standalone Afterglow package for coding agents across Git worktrees, bot fleets and mux sessions. It
lives at [phosphorworks/afterglow-agent-fleet](https://github.com/phosphorworks/afterglow-agent-fleet).

## Install

1. Clone the repository into the user package library as `agent-fleet`:

   ```sh
   git clone https://github.com/phosphorworks/afterglow-agent-fleet \
       ~/.local/share/phosphor-works/afterglow/packages/agent-fleet
   ```

2. Enable the package:

   ```sh
   afterglow pkg enable agent-fleet
   ```

3. Approve the permissions that the prompt lists.
4. Install the `aglow-agent-hook` and `aglow-session-start` hook wrappers into `~/.local/bin`:

   ```sh
   sh ~/.local/share/phosphor-works/afterglow/packages/agent-fleet/hooks/install-hooks.sh
   ```

## Fleet dashboard

The package shows its fleet dashboard in a tab of its own, `◆ Fleet`, first in the window. Open it with the pinned
`◆ Fleet` tab or the `[Deck]` button of the top bar, or with this command:

```sh
aglow run agent-fleet dashboard
```

The dashboard shows one card for each agent pane, with the agents that need you first. Press `t` for a table with
one row for each agent, `a` or `d` to allow or deny the request of the selected agent, and `Enter` to go to its pane.
The tab stays open after an answer. The program of the tab reads the size of its terminal, so the dashboard fits a
tab of each size: one column of cards below 76 columns, and a detail drawer from 150 columns.

These options of `Scripts.config.agent-fleet` control the dashboard:

| Option | Default | Effect |
| --- | --- | --- |
| `dashboard` | `"tab"` | `"tab"` shows it in the pinned tab, `"overlay"` in the Fleet Deck overlay. `"off"` removes it. |
| `dashboard_view` | `"grid"` | The first view: `"grid"` or `"table"`. |
| `sidebar` | `"auto"` | `"auto"` shows the left rail only when `dashboard` is `"off"`. `true` and `false` set it. |

The Fleet Deck overlay stays: `aglow run agent-fleet deck` opens it on the same view.

## See also

- [afterglow-agent-fleet README](https://github.com/phosphorworks/afterglow-agent-fleet#readme) for Mission Control
  configuration, Fleet Deck keys, auto-spawn setup and hooks
- [Luau packages and saved state](PACKAGES.md) for package management and permissions
