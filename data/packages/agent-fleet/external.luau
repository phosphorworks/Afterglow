-- SPDX-FileCopyrightText: 2026 Phosphor Works Team
-- SPDX-License-Identifier: GPL-3.0-or-later

-- Rows that a command of the user prints as JSON, for the "Needs you" tab,
-- the sections of the sidebar and the items of the top bar. A command runs
-- with no shell, at most 5 seconds, and prints at most 64 KiB. An action of
-- a row runs only the argument list that the command printed for that row.
local st = require("state")
local json = require("json")

local M = {}

export type Action = { title: string, argv: { string } }

export type Row = {
    title: string,
    state: st.AgentState?,
    -- A percentage from 0 to 100, which a section draws as a meter.
    meter: number?,
    lines: { string },
    pane_var: { name: string, value: string }?,
    actions: { Action },
    -- True for the row that stands for a command that failed.
    failed: boolean?,
}

-- A section of the sidebar or an item of the top bar: a command of the
-- user, and the rows of its last run.
export type Source = {
    kind: string, -- "section" or "topbar"
    id: string,
    -- Names the tasks of this source. A source with another command has another serial,
    -- so the result of a command that the options no longer name goes nowhere.
    serial: string,
    title: string,
    argv: { string }?, -- nil for an entry that is refused
    refresh: number,
    rows: { Row },
    ran: boolean, -- a run gave a result
    signature: string,
    -- Changes with the rows. An item of a row names it, so a click on an old row runs nothing.
    generation: number,
    last_run: number,
}

M.MaxSources = 4
M.MinRefresh = 5
M.MaxRefresh = 300
M.DefaultRefresh = 30
M.MaxRows = 32
M.MaxBytes = 65536
M.TimeoutMs = 5000
M.MaxLines = 4
M.MaxActions = 4
M.MaxArgs = 64
M.MaxArgBytes = 4096

-- The argument list of an option or of a row: 1 to 64 strings with no NUL,
-- each at most 4,096 bytes. Returns nil for another value.
function M.argv(raw: any): { string }?
    if type(raw) ~= "table" or #raw < 1 or #raw > M.MaxArgs then
        return nil
    end
    local out: { string } = {}
    for i, arg in ipairs(raw) do
        if type(arg) ~= "string" or #arg > M.MaxArgBytes or string.find(arg, "\0", 1, true) or (i == 1 and arg == "") then
            return nil
        end
        out[i] = arg
    end
    return out
end

local function cleanLine(value: any, limit: number): string?
    if type(value) ~= "string" then
        return nil
    end
    local clean = string.match(st.cleanText(value, limit), "^%s*(.-)%s*$") or ""
    return if clean ~= "" then clean else nil
end

-- Reads what the command printed: {"rows": [...]} or the list of rows itself.
-- Returns the rows, or nil and why the output is refused. One wrong row
-- refuses all of them, so that a broken command never shows half a list.
function M.parseRows(stdout: any): ({ Row }?, string?)
    if type(stdout) ~= "string" or #stdout > M.MaxBytes then
        return nil, "the output is over 64 KiB"
    end
    if string.match(stdout, "^%s*$") then
        return {}, nil
    end
    local data, err = json.decode(stdout)
    if type(data) ~= "table" then
        return nil, "the output is not JSON" .. (err and (": " .. err) or "")
    end
    local list = data
    if data[1] == nil and next(data) ~= nil then
        list = data.rows
        if type(list) ~= "table" then
            return nil, 'the output has no "rows" list'
        end
    end
    if #list > M.MaxRows then
        return nil, "the output has more than " .. tostring(M.MaxRows) .. " rows"
    end
    local rows: { Row } = {}
    for i, raw in ipairs(list) do
        local title = type(raw) == "table" and cleanLine(raw.title, 128)
        if not title then
            return nil, "row " .. tostring(i) .. " has no title"
        end
        local row: Row = { title = title, state = st.validState(raw.state), meter = nil, lines = {}, pane_var = nil, actions = {} }
        local meter = raw.meter
        if type(meter) == "number" and meter >= 0 and meter <= 100 then
            row.meter = math.floor(meter + 0.5)
        end
        if type(raw.lines) == "table" then
            for _, line in ipairs(raw.lines) do
                local clean = cleanLine(line, st.MaxText)
                if clean and #row.lines < M.MaxLines then
                    table.insert(row.lines, clean)
                end
            end
        end
        if type(raw.pane_var) == "table" then
            local name = raw.pane_var.name
            local value = cleanLine(raw.pane_var.value, 64)
            if type(name) == "string" and string.match(name, "^agent_[%w_]+$") and #name <= 64 and value then
                row.pane_var = { name = name, value = value }
            end
        end
        if type(raw.actions) == "table" then
            for _, action in ipairs(raw.actions) do
                local actionTitle = type(action) == "table" and cleanLine(action.title, 24)
                local argv = type(action) == "table" and M.argv(action.argv)
                if not actionTitle or not argv then
                    return nil, "row " .. tostring(i) .. " has an action with no title or no argv list"
                end
                if #row.actions < M.MaxActions then
                    table.insert(row.actions, { title = actionTitle, argv = argv })
                end
            end
        end
        table.insert(rows, row)
    end
    return rows, nil
end

-- A text that is the same for two lists of rows only when the lists are the same.
function M.signature(rows: { Row }): string
    local parts: { string } = {}
    for _, row in ipairs(rows) do
        table.insert(parts, json.encode({
            title = row.title,
            state = row.state or "",
            meter = row.meter or -1,
            lines = table.concat(row.lines, "\n"),
            pane_var = row.pane_var and (row.pane_var.name .. "=" .. row.pane_var.value) or "",
            actions = json.encode(row.actions),
            failed = row.failed == true,
        }))
    end
    return table.concat(parts, "\n")
end

-- The one row that stands for a command that failed or broke a limit.
function M.errorRow(why: string): Row
    return { title = "The command failed", state = "error", lines = { st.cleanText(why, st.MaxText) }, pane_var = nil, actions = {}, failed = true }
end

local generations = 0
local serials = 0

-- Replaces the rows of a source. The same rows keep their generation, so a
-- run with no news takes no click away.
function M.setRows(source: Source, rows: { Row })
    local signature = M.signature(rows)
    if source.ran and signature == source.signature and #rows == #source.rows then
        return
    end
    generations += 1
    source.ran = true
    source.signature = signature
    source.rows = rows
    source.generation = generations
end

-- The sources of the option `sections` or `topbar_items`: a list of at most
-- 4 entries, each with `id`, `command` and `refresh_seconds`, and `title`
-- for a section. An entry that breaks a rule stays in the list with one
-- error row, so that the user sees it. A source of @p old with the same
-- id, command and interval keeps its rows.
function M.sources(raw: any, kind: string, old: { Source }): { Source }
    local kept: { [string]: Source } = {}
    for _, source in ipairs(old) do
        kept[source.id] = source
    end
    local out: { Source } = {}
    local seen: { [string]: boolean } = {}
    if type(raw) ~= "table" then
        return out
    end
    for i, entry in ipairs(raw) do
        if #out >= M.MaxSources then
            break
        end
        local problem: string? = nil
        local id = type(entry) == "table" and entry.id
        if type(id) ~= "string" or #id > 32 or not string.match(id, "^[%w_%-]+$") then
            -- "#" is in no id of the user, so this name is the name of no other entry.
            problem = "the entry has no id of 1 to 32 letters, digits, _ or -"
            id = "#" .. tostring(i)
        elseif seen[id] then
            problem = "the id " .. id .. " names two entries"
            id = "#" .. tostring(i)
        end
        seen[id] = true
        local argv = type(entry) == "table" and M.argv(entry.command) or nil
        if not problem and not argv then
            problem = "command is not a list of 1 to 64 strings"
        end
        local refresh = M.DefaultRefresh
        local seconds = type(entry) == "table" and entry.refresh_seconds
        if type(seconds) == "number" and seconds == seconds then
            refresh = math.clamp(math.floor(seconds), M.MinRefresh, M.MaxRefresh)
        end
        local title = type(entry) == "table" and cleanLine(entry.title, 32) or id
        local before = kept[id]
        local same = before ~= nil and not problem and before.argv ~= nil and before.refresh == refresh
        if same then
            same = table.concat((before :: Source).argv :: { string }, "\0") == table.concat(argv :: { string }, "\0")
        end
        if same then
            local source = before :: Source
            source.title = title
            table.insert(out, source)
        else
            serials += 1
            local source: Source = {
                kind = kind,
                id = id,
                serial = tostring(serials),
                title = title,
                argv = if problem then nil else argv,
                refresh = refresh,
                rows = {},
                ran = false,
                signature = "",
                generation = 0,
                last_run = -999,
            }
            if problem then
                M.setRows(source, { M.errorRow(problem) })
            end
            table.insert(out, source)
        end
    end
    return out
end

-- The source and the row that the item of a dock names: "<prefix>:<generation>:<id>:<row>"
-- and, for an action, ":<action>". Returns nil for rows that are gone.
function M.rowOfItem(sources: { Source }, item: string, prefix: string): (Source?, Row?, Action?)
    local gen, id, rowText, rest = string.match(item, "^" .. prefix .. ":(%d+):([%w_%-]+):(%d+)(.*)$")
    if not gen then
        return nil, nil, nil
    end
    for _, source in ipairs(sources) do
        if source.id == id then
            if source.generation ~= tonumber(gen) then
                return source, nil, nil
            end
            local row = source.rows[tonumber(rowText) or 0]
            local actionText = string.match(rest, "^:(%d+)$")
            return source, row, row and actionText and row.actions[tonumber(actionText) or 0] or nil
        end
    end
    return nil, nil, nil
end

-- Why a run of the command gave no rows, from the result event of its exec.
function M.failure(ev: any): string
    local code = ev.error and ev.error.code or ""
    if code == "timeout" then
        return "it ran longer than 5 seconds"
    elseif code == "output_limit" then
        return "it printed more than 64 KiB"
    elseif code == "busy" then
        return "another action still runs"
    elseif code == "spawn_failed" then
        return "it could not start"
    elseif code == "process_failed" then
        local status = ev.data and ev.data.exit_code
        return "it ended with status " .. tostring(status or "?")
    end
    return (ev.error and ev.error.message) or "it gave no result"
end

return M
