-- SPDX-FileCopyrightText: 2026 Phosphor Works Team
-- SPDX-License-Identifier: GPL-3.0-or-later

-- The top bar: a window dock in place of the tab bar, with the state of each
-- tab and a pill that counts what needs the user. It hides while the pane
-- overview shows.
local st = require("state")
local extMod = require("external")
local T = st.THEME

local M = {}

local MaxTabs = 24
-- A top bar item shows its first rows only, each cut to this many columns.
M.ItemRows = 2
M.ItemCols = 32

-- The runs of the items of the `topbar_items` option: the title of each
-- row in the color of its state. They take at most @p room columns, and a
-- text with no room does not show.
local function itemRuns(items: { extMod.Source }, hoveredItem: string?, room: number): { any }
    local runs = {}
    local used = 0
    for _, source in ipairs(items) do
        for ri = 1, math.min(#source.rows, M.ItemRows) do
            local row = source.rows[ri]
            local text = row.title
            if row.failed then
                text = "✕ " .. source.id .. ": " .. (row.lines[1] or "the command failed")
            end
            text = " " .. st.truncate(text, M.ItemCols) .. " "
            local width = st.displayWidth(text) + 1
            if used + width > room then
                return runs
            end
            used += width
            local item = row.pane_var and string.format("top_focus:%d:%s:%d", source.generation, source.id, ri) or nil
            local hover = item ~= nil and hoveredItem == item
            local palette = row.state and st.COLORS[row.state] or nil
            local fg = hover and T.text_strong or (palette and palette.text or T.text_muted)
            local bg = hover and T.hover_bg or T.surface
            if row.title_spans and not row.failed then
                -- The parts of the title in their tones, with the same room as a title of one color.
                table.insert(runs, { text = " ", bg = bg, item = item })
                for _, run in ipairs(extMod.spanRuns(row.title, row.title_spans, M.ItemCols, fg, bg, item)) do
                    if hover then
                        run.fg = T.text_strong
                    end
                    table.insert(runs, run)
                end
                table.insert(runs, { text = " ", bg = bg, item = item })
            else
                table.insert(runs, { text = text, fg = fg, bg = bg, item = item })
            end
            table.insert(runs, { text = " ", bg = T.bar_bg })
        end
    end
    return runs
end

-- The label of a tab: the agent name of its active pane, else of its first
-- pane with an agent name, else its title.
function M.tabTitle(terminal: any, panesMeta: { [number]: st.PaneMeta }, tab: any, index: number): string
    local first: string? = nil
    for _, pane in ipairs(terminal.panes or {}) do
        local meta = panesMeta[pane.id]
        if pane.tab_id == tab.id and meta and meta.agent ~= "" then
            if pane.id == tab.active_pane then
                return meta.agent
            end
            first = first or meta.agent
        end
    end
    return first or st.tabLabel(tab, index)
end

-- "NAME is hidden", "A and B are hidden" or "N are hidden" for the agent
-- sessions that no window shows, or nil for none.
function M.hiddenText(muxSessions: { st.MuxSession }?): string?
    local names: { string } = {}
    for _, sess in ipairs(muxSessions or {}) do
        if sess.agent and not sess.attached then
            table.insert(names, sess.name)
        end
    end
    if #names == 0 then
        return nil
    elseif #names == 1 then
        return st.truncate(names[1], 20) .. " is hidden"
    elseif #names == 2 then
        return st.truncate(names[1], 12) .. " and " .. st.truncate(names[2], 12) .. " are hidden"
    end
    return tostring(#names) .. " are hidden"
end

local function windowTabs(terminal: any, windowId: number)
    local tabs = {}
    for _, tab in ipairs(terminal.tabs) do
        if tab.window == windowId then
            table.insert(tabs, tab)
        end
    end
    table.sort(tabs, function(a, b)
        return a.index < b.index
    end)
    return tabs
end

-- The runs of the right side of the bar: the pill of a key mode, or the
-- counts and the overview button.
local function rightRuns(
    terminal: any,
    panesMeta: { [number]: st.PaneMeta },
    muxSessions: { st.MuxSession },
    hoveredItem: string?,
    activeMode: string?,
    inspectorOpen: boolean?,
    extraNeeds: number,
    tabEntries: number
): { any }
    local runs = {}
    local counts = st.counts(terminal, panesMeta)
    -- The requests of a pane past its first, and the rows of the needs command:
    -- they wait for the user as a blocked pane does.
    counts.blocked += extraNeeds
    counts.attention += extraNeeds
    -- What the "Needs you" tab lists, as the tab counts it. The detached sessions below are not in it.
    local inTab = tabEntries
    for _, sess in ipairs(muxSessions or {}) do
        if not sess.attached then
            counts.blocked += sess.blocked
            counts.error += sess.error
            counts.attention += sess.blocked + sess.error
            counts.working += sess.working
            counts.done += sess.done
        end
    end

    if activeMode == "triage" then
        table.insert(runs, {
            text = " ▲ TRIAGE ",
            fg = st.COLORS.blocked.solid_fg,
            bg = st.COLORS.blocked.solid_bg,
            bold = true,
            item = "end_mode",
        })
        if counts.attention > 0 then
            table.insert(runs, {
                text = string.format(" %d queued ", counts.attention),
                fg = T.text_muted,
                bg = T.surface,
                item = "end_mode",
            })
        end
        return runs
    elseif activeMode == "menu" then
        table.insert(runs, { text = " ⚡ FLEET ", fg = T.bar_bg, bg = T.accent, bold = true, item = "end_mode" })
        table.insert(runs, { text = " Esc ", fg = T.text_muted, bg = T.surface, item = "end_mode" })
        return runs
    end
    if counts.attention > 0 then
        -- A click shows the "Needs you" tab. A pill that counts only errors or detached sessions goes to the pane or the session.
        local pillItem = inTab > 0 and "open_needs" or "next_attention"
        local attHover = hoveredItem == pillItem
        local label
        local pillBg
        local pillFg
        if counts.blocked > 0 and counts.error > 0 then
            label = string.format(" ▲ %d ATTENTION ", counts.attention)
            pillBg = st.COLORS.blocked.solid_bg
            pillFg = st.COLORS.blocked.solid_fg
        elseif counts.blocked > 0 then
            label = string.format(" ▲ %d NEED YOU ", counts.blocked)
            pillBg = st.COLORS.blocked.solid_bg
            pillFg = st.COLORS.blocked.solid_fg
        else
            label = string.format(" ✕ %d ERROR ", counts.error)
            pillBg = st.COLORS.error.solid_bg
            pillFg = st.COLORS.error.solid_fg
        end
        table.insert(runs, {
            text = label,
            fg = attHover and T.text_strong or pillFg,
            bg = attHover and T.hover_bg or pillBg,
            bold = true,
            item = pillItem,
        })
        table.insert(runs, { text = " ", bg = T.bar_bg })
    end
    if counts.working > 0 then
        table.insert(runs, { text = string.format("● %d  ", counts.working), fg = st.COLORS.working.text, bg = T.bar_bg, bold = true })
    end
    if counts.subagents > 0 then
        table.insert(runs, { text = string.format("↳%d  ", counts.subagents), fg = T.mux_fg, bg = T.bar_bg, bold = true })
    end
    if counts.done > 0 then
        table.insert(runs, { text = string.format("✓ %d  ", counts.done), fg = st.COLORS.done.text, bg = T.bar_bg, bold = true })
    end
    local ovHover = hoveredItem == "open_overview"
    table.insert(runs, {
        text = " ⊞ ",
        fg = ovHover and T.text_strong or T.text_muted,
        bg = ovHover and T.hover_bg or T.surface,
        item = "open_overview",
    })
    table.insert(runs, { text = " ", bg = T.bar_bg })
    local inspHover = hoveredItem == "toggle_inspector"
    table.insert(runs, {
        text = " ◫ ",
        fg = inspHover and T.text_strong or (inspectorOpen and T.accent or T.text_muted),
        bg = inspHover and T.hover_bg or (inspectorOpen and T.accent_bg or T.surface),
        bold = inspectorOpen == true,
        item = "toggle_inspector",
    })
    return runs
end

local function runsWidth(runs: { any }): number
    local w = 0
    for _, run in ipairs(runs) do
        w += st.displayWidth(run.text)
    end
    return w
end

-- The columns of a tab: icon, number and title, and the separator after it.
local function tabWidth(index: number, title: string): number
    return 3 + #tostring(index) + 1 + st.displayWidth(title) + 1 + 1
end

function M.build(
    terminal: any,
    window: any,
    panesMeta: { [number]: st.PaneMeta },
    muxSessions: { st.MuxSession },
    hoveredItem: string?,
    activeMode: string?,
    dockCols: number?,
    inspectorOpen: boolean?,
    extraNeeds: number?,
    tabEntries: number?,
    items: { extMod.Source }?
)
    local runs = {}
    local cols = dockCols or window.cols or 100

    -- The session or project at the left: a click shows or hides the sidebar
    local toggleHover = hoveredItem == "toggle_sidebar"
    local brand = window.session ~= "" and (" ⚡ " .. st.truncate(window.session, 14) .. " ")
        or (window.project ~= "" and (" ⚡ " .. st.truncate(window.project, 14) .. " ") or " ⚡ fleet ")
    table.insert(runs, {
        text = brand,
        fg = toggleHover and T.text_strong or (window.agent and T.mux_fg or T.accent),
        bg = toggleHover and T.hover_bg or (window.agent and T.mux_bg or T.accent_bg),
        bold = true,
        item = "toggle_sidebar",
    })
    table.insert(runs, { text = "│", fg = T.border, bg = T.bar_bg })

    -- The right side is measured first: the tabs get the columns that are left,
    -- so that a window with many tabs never pushes the attention pill out.
    local right = rightRuns(terminal, panesMeta, muxSessions, hoveredItem, activeMode, inspectorOpen, extraNeeds or 0, tabEntries or 0)
    -- The items of the user come before the counts, in at most half of the bar. A key mode hides them.
    if activeMode ~= "triage" and activeMode ~= "menu" then
        local external = itemRuns(items or {}, hoveredItem, math.floor(cols / 2))
        for i, run in ipairs(external) do
            table.insert(right, i, run)
        end
    end
    -- The agent sessions that no window shows, as a hidden tab leaves them.
    local hidden = M.hiddenText(muxSessions)
    local hiddenRun = hidden and { text = " " .. hidden .. " ", fg = T.text_subtle, bg = T.bar_bg } or nil
    local addButton = 4 -- " " and " + "
    local tabAvail = math.max(0, cols - st.displayWidth(brand) - 1 - addButton - runsWidth(right) - 1)
    if hiddenRun and tabAvail - st.displayWidth(hiddenRun.text) >= 12 then
        tabAvail -= st.displayWidth(hiddenRun.text)
    else
        hiddenRun = nil
    end

    local tabs = windowTabs(terminal, window.id)
    local titles: { string } = {}
    local budget = #tabs > 0 and math.max(4, math.min(18, math.floor(tabAvail / #tabs) - 7)) or 18
    for i, tab in ipairs(tabs) do
        titles[i] = st.truncate(M.tabTitle(terminal, panesMeta, tab, i), budget)
    end
    -- Too many tabs for the room: show those nearest to the active tab, and
    -- the count of the others at each end.
    local first, last = 1, #tabs
    local function width(): number
        local w = 0
        for i = first, last do
            w += tabWidth(i, titles[i])
        end
        if first > 1 then
            w += 4 + #tostring(first - 1)
        end
        if last < #tabs then
            w += 4 + #tostring(#tabs - last)
        end
        return w
    end
    local active = 1
    for i, tab in ipairs(tabs) do
        if tab.active then
            active = i
        end
    end
    -- Each tab takes 4 runs of the line, which has at most 128 (MaxDockRuns in ScriptHost).
    while last > first and (width() > tabAvail or last - first + 1 > MaxTabs) do
        if last - active >= active - first then
            last -= 1
        else
            first += 1
        end
    end
    if first > 1 then
        table.insert(runs, { text = string.format(" ‹%d ", first - 1), fg = T.text_subtle, bg = T.bar_bg })
    end
    for i = first, last do
        local tab = tabs[i]
        local item = "tab:" .. tostring(tab.id)
        local isHover = hoveredItem == item
        local tabSt = st.tabState(terminal, tab.id, panesMeta)
        local icon = st.ICON[tabSt] or "○"
        local palette = st.COLORS[tabSt] or st.COLORS.idle
        local bg = tab.active and T.surface_hi or (isHover and T.surface or T.bar_bg)
        local fg = tab.active and T.text_strong or (isHover and T.text or T.text_muted)
        local numFg = tab.active and T.accent or T.text_subtle

        table.insert(runs, { text = " " .. icon .. " ", fg = palette.text, bg = bg, bold = true, item = item })
        table.insert(runs, { text = tostring(i) .. ":", fg = numFg, bg = bg, bold = tab.active, item = item })
        table.insert(runs, { text = titles[i] .. " ", fg = fg, bg = bg, bold = tab.active, item = item })
        if i < last then
            table.insert(runs, { text = "│", fg = T.rule, bg = T.bar_bg })
        end
    end
    if last < #tabs then
        table.insert(runs, { text = string.format(" %d› ", #tabs - last), fg = T.text_subtle, bg = T.bar_bg })
    end

    -- The button that opens a new tab
    local addHover = hoveredItem == "new_tab"
    table.insert(runs, { text = " ", bg = T.bar_bg })
    table.insert(runs, {
        text = " + ",
        fg = addHover and T.text_strong or T.text_muted,
        bg = addHover and T.hover_bg or T.bar_bg,
        bold = true,
        item = "new_tab",
    })

    table.insert(runs, { spacer = true, bg = T.bar_bg })
    if hiddenRun then
        table.insert(runs, hiddenRun)
    end
    for _, run in ipairs(right) do
        table.insert(runs, run)
    end

    return {
        id = "fleet_topbar",
        edge = "top",
        size = 1,
        tab_bar = true,
        hide_in_overview = true,
        scope = "window",
        fill = T.bar_bg,
        lines = { runs },
    }
end

return M
