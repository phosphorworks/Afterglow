// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

namespace Afterglow {

/// afterglow profile ...: lists, makes, opens and removes the profile files
/// beside the config file, no GUI and no running Afterglow. @p argv[0] is
/// "profile".
int runProfile(int argc, char** argv);

} // namespace Afterglow
