// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

namespace Afterglow {

/// Names Afterglow's folder for PhosphorPaths (`afterglow`, inside the suite
/// folder of each XDG root): its config, state and own data are there. Call it
/// at the top of main(), before anything reads a path.
void setAppDirectory();

} // namespace Afterglow
