# afterglow profile

> List, make, edit and remove the profiles of Afterglow.
> A profile is a file `profiles/NAME.json` beside `config.json`, and a running Afterglow sees each change at once.

- List the profiles:

`afterglow profile list`

- Make a profile with no settings, and print the path of its file:

`afterglow profile new {{name}}`

- Make a profile as a copy of another profile:

`afterglow profile new {{name}} --copy {{other_name}}`

- Open the file of a profile in `$VISUAL` or `$EDITOR`:

`afterglow profile edit {{name}}`

- Remove the file of a profile without a question:

`afterglow profile remove {{name}} --yes`

<!-- SPDX-FileCopyrightText: 2026 Phosphor Works Team -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
