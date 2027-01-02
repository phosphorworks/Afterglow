// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Templates as T
import Phosphor.Settings

// The dialog for the curves of a page. It writes to the row that it was opened for.
CurveDialog {
    id: root

    required property AfterglowPage page
    property CurveRow _row: null

    // `milliseconds` is the duration of the motion, for the preview. The page has a row for it.
    function edit(row: CurveRow, milliseconds: int): void {
        _row = row;
        title = row.title;
        duration = milliseconds;
        openCurve(row.value);
    }

    overlayParent: page.T.Overlay.overlay
    onApplied: curve => _row.write(curve)
}
