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

## See also

- [afterglow-agent-fleet README](https://github.com/phosphorworks/afterglow-agent-fleet#readme) for Mission Control
  configuration, Fleet Deck keys, auto-spawn setup and hooks
- [Luau packages and saved state](PACKAGES.md) for package management and permissions
