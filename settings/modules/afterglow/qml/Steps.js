.pragma library

// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// The number on a step for an action of the user that moves `old` to `value`. The file can hold a number between two
// steps, and then the action goes to the next step in its direction.
function onStep(value, old, from, step) {
    const index = (value - from) / step;
    const whole = value > old ? Math.floor(index + 1e-6) : Math.ceil(index - 1e-6);
    return exact(from + whole * step);
}

// The number without the error of a calculation with fractions: 1.15 / 0.01 is 114.99999999999999.
function exact(number) {
    return Number(number.toFixed(6));
}

// The number with each of its digits after the decimal point, as the locale writes them.
function text(number, locale, decimals) {
    const digits = (String(exact(number)).split(".")[1] ?? "").length;
    return exact(number).toLocaleString(locale, "f", Math.max(decimals, digits));
}
