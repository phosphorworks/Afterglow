-- SPDX-FileCopyrightText: 2026 Phosphor Works Team
-- SPDX-License-Identifier: GPL-3.0-or-later

-- Rows that a command of the user prints as JSON, for the "Needs you" tab.
-- The command runs with no shell, at most 5 seconds, and prints at most
-- 64 KiB. An action of a row runs only the argument list that the command
-- printed for that row.
local st = require("state")
local json = require("json")

local M = {}

export type Action = { title: string, argv: { string } }

export type Row = {
    title: string,
    state: st.AgentState?,
    lines: { string },
    pane_var: { name: string, value: string }?,
    actions: { Action },
}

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
        local row: Row = { title = title, state = st.validState(raw.state), lines = {}, pane_var = nil, actions = {} }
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
            lines = table.concat(row.lines, "\n"),
            pane_var = row.pane_var and (row.pane_var.name .. "=" .. row.pane_var.value) or "",
            actions = json.encode(row.actions),
        }))
    end
    return table.concat(parts, "\n")
end

-- The one row that stands for a command that failed or broke a limit.
function M.errorRow(why: string): Row
    return { title = "The command failed", state = "error", lines = { st.cleanText(why, st.MaxText) }, pane_var = nil, actions = {} }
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
