// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Keybinds.h"

#include <QKeyEvent>
#include <QKeySequence>

#include <algorithm>
#include <optional>

namespace Afterglow {

namespace {

// What an action reaches (ActionInfo::traits): every action states it, 0
// for none, so that a new action takes a side for each gate.
enum : unsigned {
    OfPane = 1u << 0, ///< Keybinds::isPaneAction
    ReadsText = 1u << 1, ///< Keybinds::readsPaneText
    ThisComputer = 1u << 2, ///< Keybinds::reachesThisComputer
    Structural = 1u << 3, ///< Keybinds::isStructural
};

// No default: an entry of Actions without its traits does not compile, where
// an unsigned would be 0, and a session of another host could run it here.
struct Traits
{
    constexpr Traits(unsigned value)
        : bits(value)
    {
    }
    unsigned bits;
};

struct ActionInfo
{
    Action action;
    const char* token;
    const char* title;
    const char* icon;
    const char* group;
    Traits traits;
    std::initializer_list<const char*> defaults;
};

const ActionInfo Actions[] = {
    {Action::SwapLeft, "swap_left", "Swap Pane Left", "swap", "Panes", OfPane, {}},
    {Action::SwapRight, "swap_right", "Swap Pane Right", "swap", "Panes", OfPane, {}},
    {Action::SwapUp, "swap_up", "Swap Pane Above", "swapVertical", "Panes", OfPane, {}},
    {Action::SwapDown, "swap_down", "Swap Pane Below", "swapVertical", "Panes", OfPane, {}},
    {Action::RotatePanesClockwise,
     "rotate_panes_clockwise",
     "Rotate Panes Clockwise",
     "rotateCw",
     "Panes",
     0,
     {"Ctrl+Shift+]"}},
    {Action::RotatePanesCounterclockwise,
     "rotate_panes_counterclockwise",
     "Rotate Panes Counterclockwise",
     "rotateCcw",
     "Panes",
     0,
     {"Ctrl+Shift+["}},
    {Action::PaneOverview, "pane_overview", "Pane Overview", "grid", "Panes", 0, {"Ctrl+Shift+D"}},
    {Action::UsePackageShaders, "use_package_shaders", "Use Package Shaders…", "layers", "Settings", ThisComputer, {}},
    {Action::MovePaneToTab, "move_pane_to_tab", "Move Pane to New Tab", "tabNew", "Panes", OfPane | Structural, {}},
    {Action::MovePaneToWindow,
     "move_pane_to_window",
     "Move Pane to New Window",
     "detach",
     "Panes",
     OfPane | Structural,
     {}},
    {Action::DetachTab, "detach_tab", "Detach Tab to New Window", "detach", "Tabs", Structural, {}},
    {Action::DetachTabToBackground,
     "detach_tab_background",
     "Detach Tab to Background",
     "detach",
     "Tabs",
     Structural,
     {}},
    {Action::SaveProject, "save_project", "Save Project…", "save", "Session", ThisComputer, {}},
    {Action::SwitchProject, "switch_project", "Switch Project…", "folder", "Session", ThisComputer | Structural, {}},
    {Action::RenameSession, "rename_session", "Rename Session…", "edit", "Session", 0, {}},
    {Action::DetachSession, "detach_session", "Detach Session", "unplug", "Session", Structural, {}},
    {Action::SwitchSession, "switch_session", "Switch Session…", "swap", "Session", ThisComputer | Structural, {}},
    {Action::EndScriptKeyMode,
     "end_script_key_mode",
     "End Script Key Mode",
     "keyboard",
     "Settings",
     ThisComputer,
     {"Ctrl+Shift+Escape"}},
    {Action::CancelOverlay,
     "cancel_overlay",
     "Cancel Overlay",
     "close",
     "Panes",
     ThisComputer,
     {"Ctrl+Shift+Alt+Escape"}},
    {Action::SplitRight, "split_right", "Split Right", "paneRight", "Panes", OfPane | Structural, {"Ctrl+Shift+E"}},
    {Action::SplitDown, "split_down", "Split Down", "paneDown", "Panes", OfPane | Structural, {"Ctrl+Shift+O"}},
    {Action::SplitLeft, "split_left", "Split Left", "paneLeft", "Panes", OfPane | Structural, {}},
    {Action::SplitUp, "split_up", "Split Up", "paneUp", "Panes", OfPane | Structural, {}},
    {Action::SplitAuto, "split_auto", "Split Automatically", "tiling", "Panes", OfPane | Structural, {}},
    {Action::RenamePane, "rename_pane", "Change Pane Title…", "edit", "Panes", OfPane, {}},
    {Action::ClosePane, "close_pane", "Close Pane", "close", "Panes", OfPane | Structural, {"Ctrl+Shift+W"}},
    {Action::CloseOtherPanes,
     "close_other_panes",
     "Close Other Panes",
     "closeOthers",
     "Panes",
     OfPane | Structural,
     {}},
    {Action::NewWindow,
     "new_window",
     "New Window",
     "windowNew",
     "Window",
     OfPane | ThisComputer | Structural,
     {"Ctrl+Shift+N"}},
    {Action::NewWindowWithProfile,
     "new_window_with_profile",
     "New Window with Profile…",
     "windowNew",
     "Window",
     OfPane | ThisComputer | Structural,
     {}},
    {Action::NewTab, "new_tab", "New Tab", "tabNew", "Tabs", OfPane | Structural, {"Ctrl+Shift+T"}},
    {Action::CloseTab, "close_tab", "Close Tab", "close", "Tabs", Structural, {"Ctrl+Shift+Q"}},
    {Action::CloseOtherTabs, "close_other_tabs", "Close Other Tabs", "closeOthers", "Tabs", Structural, {}},
    {Action::RenameTab, "rename_tab", "Change Tab Title…", "edit", "Tabs", 0, {}},
    {Action::ChooseTabColor, "choose_tab_color", "Tab Color…", "drop", "Tabs", 0, {}},
    {Action::RenameWindow, "rename_window", "Change Window Title…", "edit", "Window", 0, {}},
    {Action::MoveTabLeft, "move_tab_left", "Move Tab Left", "arrowLeft", "Tabs", 0, {"Ctrl+Shift+Alt+PgUp"}},
    {Action::MoveTabRight, "move_tab_right", "Move Tab Right", "arrowRight", "Tabs", 0, {"Ctrl+Shift+Alt+PgDown"}},
    {Action::GotoTab1, "goto_tab_1", "Go to Tab 1", "tabs", "Tabs", 0, {"Alt+1"}},
    {Action::GotoTab2, "goto_tab_2", "Go to Tab 2", "tabs", "Tabs", 0, {"Alt+2"}},
    {Action::GotoTab3, "goto_tab_3", "Go to Tab 3", "tabs", "Tabs", 0, {"Alt+3"}},
    {Action::GotoTab4, "goto_tab_4", "Go to Tab 4", "tabs", "Tabs", 0, {"Alt+4"}},
    {Action::GotoTab5, "goto_tab_5", "Go to Tab 5", "tabs", "Tabs", 0, {"Alt+5"}},
    {Action::GotoTab6, "goto_tab_6", "Go to Tab 6", "tabs", "Tabs", 0, {"Alt+6"}},
    {Action::GotoTab7, "goto_tab_7", "Go to Tab 7", "tabs", "Tabs", 0, {"Alt+7"}},
    {Action::GotoTab8, "goto_tab_8", "Go to Tab 8", "tabs", "Tabs", 0, {"Alt+8"}},
    {Action::GotoTab9, "goto_tab_9", "Go to the Last Tab", "tabs", "Tabs", 0, {"Alt+9"}},
    {Action::CloseWindow, "close_window", "Close Window", "close", "Window", Structural, {}},
    {Action::ToggleFullscreen, "toggle_fullscreen", "Toggle Fullscreen", "fullscreen", "Window", 0, {"F11"}},
    {Action::ToggleRedaction, "toggle_redaction", "Redaction Mode", "eyeOff", "Window", ThisComputer, {}},
    {Action::ToggleRedactionBar, "toggle_redaction_bar", "Redaction Bar", "eyeOff", "Window", ThisComputer, {}},
    {Action::NextTab, "next_tab", "Next Tab", "chevronRight", "Tabs", 0, {"Ctrl+Tab", "Ctrl+PgDown"}},
    {Action::PreviousTab, "previous_tab", "Previous Tab", "chevronLeft", "Tabs", 0, {"Ctrl+Shift+Tab", "Ctrl+PgUp"}},
    {Action::LastTab, "last_tab", "Last Used Tab", "clock", "Tabs", 0, {}},
    {Action::ShowHints, "show_hints", "Select Text or File Reference", "tag", "Text", OfPane, {"Ctrl+Shift+H"}},
    {Action::ShowLastOutput,
     "show_last_output",
     "View Last Command Output in Pager",
     "eye",
     "Output",
     OfPane | ReadsText | ThisComputer | Structural,
     {}},
    {Action::ShowFirstOutputOnScreen,
     "show_first_output_on_screen",
     "View First Command Output on Screen in Pager",
     "eye",
     "Output",
     OfPane | ReadsText | ThisComputer | Structural,
     {}},
    {Action::ShowLastVisitedOutput,
     "show_last_visited_output",
     "View Last Visited Command Output in Pager",
     "eye",
     "Output",
     OfPane | ReadsText | ThisComputer | Structural,
     {}},
    {Action::CopyMode, "copy_mode", "Keyboard Copy Mode", "keyboard", "Text", OfPane, {"Ctrl+Shift+Space"}},
    {Action::Copy, "copy", "Copy", "copy", "Text", OfPane | ReadsText | ThisComputer, {"Ctrl+Shift+C"}},
    {Action::CopyHtml, "copy_html", "Copy as HTML", "code", "Text", OfPane | ReadsText | ThisComputer, {}},
    {Action::Paste, "paste", "Paste", "paste", "Text", OfPane | ReadsText | ThisComputer, {"Ctrl+Shift+V"}},
    {Action::SelectAll,
     "select_all",
     "Select All",
     "selectAll",
     "Text",
     OfPane | ReadsText | ThisComputer,
     {"Ctrl+Shift+A"}},
    {Action::ClearScreen, "clear_screen", "Clear Screen and Scrollback", "clear", "Output", OfPane, {"Ctrl+Shift+K"}},
    {Action::ClearScrollback, "clear_scrollback", "Clear Scrollback", "clearHistory", "Output", OfPane, {}},
    // The user chooses the file: no text moves without a step of theirs.
    {Action::SaveScrollback, "save_scrollback", "Save Scrollback…", "save", "Output", OfPane | ThisComputer, {}},
    {Action::ResetTerminal, "reset", "Reset Terminal", "restart", "Output", OfPane, {}},
    {Action::NotifyOnFinish, "notify_on_finish", "Notify When the Next Command Finishes", "flag", "Notify", OfPane, {}},
    {Action::MonitorActivity, "monitor_activity", "Monitor for Activity", "activity", "Notify", OfPane, {}},
    {Action::MonitorSilence, "monitor_silence", "Monitor for Silence", "hourglass", "Notify", OfPane, {}},
    {Action::ToggleReadOnly, "toggle_read_only", "Read-Only", "lock", "Output", OfPane, {}},
    {Action::FocusLeft, "focus_left", "Focus Pane Left", "arrowLeft", "Panes", OfPane, {"Ctrl+Shift+Left"}},
    {Action::FocusRight, "focus_right", "Focus Pane Right", "arrowRight", "Panes", OfPane, {"Ctrl+Shift+Right"}},
    {Action::FocusUp, "focus_up", "Focus Pane Above", "arrowUp", "Panes", OfPane, {"Ctrl+Shift+Up"}},
    {Action::FocusDown, "focus_down", "Focus Pane Below", "arrowDown", "Panes", OfPane, {"Ctrl+Shift+Down"}},
    // Not Ctrl+Shift+=: on most layouts that chord types "+", so it is Ctrl++ (font_bigger).
    {Action::EqualizeSplits, "equalize_splits", "Equalize Splits", "equalize", "Panes", 0, {"Ctrl+Shift+Alt+="}},
    {Action::TogglePaneZoom, "toggle_pane_zoom", "Zoom Pane", "zoomPane", "Panes", OfPane, {"Ctrl+Shift+Return"}},
    {Action::TogglePaneHeaders, "toggle_pane_headers", "Pane Headers", "window", "Panes", 0, {}},
    {Action::ToggleSyncInput, "toggle_sync_input", "Input to All Panes of the Tab", "broadcast", "Panes", 0, {}},
    {Action::ResizeLeft, "resize_left", "Resize Pane Left", "resizeH", "Panes", OfPane, {"Ctrl+Shift+Alt+Left"}},
    {Action::ResizeRight, "resize_right", "Resize Pane Right", "resizeH", "Panes", OfPane, {"Ctrl+Shift+Alt+Right"}},
    {Action::ResizeUp, "resize_up", "Resize Pane Up", "resizeV", "Panes", OfPane, {"Ctrl+Shift+Alt+Up"}},
    {Action::ResizeDown, "resize_down", "Resize Pane Down", "resizeV", "Panes", OfPane, {"Ctrl+Shift+Alt+Down"}},
    {Action::FontBigger, "font_bigger", "Increase Font Size", "fontLarger", "Window", 0, {"Ctrl+=", "Ctrl++"}},
    {Action::FontSmaller, "font_smaller", "Decrease Font Size", "fontSmaller", "Window", 0, {"Ctrl+-"}},
    {Action::FontReset, "font_reset", "Reset Font Size", "fontReset", "Window", 0, {"Ctrl+0"}},
    // The size of every window, and of the windows that open later.
    {Action::FontBiggerAll,
     "font_bigger_all",
     "Increase Font Size in All Windows",
     "fontLarger",
     "Window",
     0,
     {"Ctrl+Alt+=", "Ctrl+Alt++"}},
    {Action::FontSmallerAll,
     "font_smaller_all",
     "Decrease Font Size in All Windows",
     "fontSmaller",
     "Window",
     0,
     {"Ctrl+Alt+-"}},
    {Action::FontResetAll,
     "font_reset_all",
     "Reset Font Size in All Windows",
     "fontReset",
     "Window",
     0,
     {"Ctrl+Alt+0"}},
    {Action::ScrollPageUp, "scroll_page_up", "Scroll Page Up", "chevronsUp", "Output", OfPane, {"Shift+PgUp"}},
    {Action::ScrollPageDown,
     "scroll_page_down",
     "Scroll Page Down",
     "chevronsDown",
     "Output",
     OfPane,
     {"Shift+PgDown"}},
    {Action::ScrollTop, "scroll_top", "Scroll to Top", "toTop", "Output", OfPane, {"Shift+Home"}},
    {Action::ScrollBottom, "scroll_bottom", "Scroll to Bottom", "toBottom", "Output", OfPane, {"Shift+End"}},
    {Action::JumpPromptUp,
     "jump_prompt_up",
     "Jump to Previous Prompt",
     "chevronUp",
     "Output",
     OfPane,
     {"Ctrl+Shift+Z"}},
    {Action::JumpPromptDown,
     "jump_prompt_down",
     "Jump to Next Prompt",
     "chevronDown",
     "Output",
     OfPane,
     {"Ctrl+Shift+X"}},
    {Action::Search, "search", "Find…", "search", "Text", OfPane, {"Ctrl+Shift+F"}},
    {Action::CommandPalette, "command_palette", "Command Palette…", "commands", "Settings", 0, {"Ctrl+Shift+P"}},
    // No key: the Menu key and Shift+F10 stay the program's, as in kitty and Ghostty.
    {Action::ShowMenu, "show_menu", "Show Menu", "more", "Settings", 0, {}},
    {Action::ShowTabMenu, "show_tab_menu", "Show Tab Menu", "more", "Settings", 0, {}},
    {Action::ReloadConfig, "reload_config", "Reload Config", "sync", "Settings", ThisComputer, {"Ctrl+Shift+R"}},
    {Action::OpenConfig, "open_config", "Open Config File", "file", "Settings", ThisComputer, {"Ctrl+Shift+,"}},
    {Action::OpenSettings, "open_settings", "Open Settings", "tune", "Settings", ThisComputer, {}},
    {Action::OpenProfileFile, "open_profile", "Open Profile File", "file", "Settings", ThisComputer, {}},
    // It reads the profiles beside the config file.
    {Action::SwitchProfile, "switch_profile", "Switch Profile…", "user", "Window", ThisComputer, {}},
    // These make, open and remove the profile files beside the config file.
    {Action::NewProfile, "new_profile", "New Profile…", "plus", "Window", ThisComputer, {}},
    {Action::EditProfile, "edit_profile", "Edit Profile…", "edit", "Window", ThisComputer, {}},
    {Action::RemoveProfile, "remove_profile", "Remove Profile…", "trash", "Window", ThisComputer, {}},
    // It writes Colors.theme to the config file.
    {Action::ChooseTheme, "choose_theme", "Choose Theme…", "palette", "Settings", ThisComputer, {}},
    // It writes Window.colorScheme to the config file.
    {Action::ChooseColorScheme,
     "choose_color_scheme",
     "Choose Color Scheme…",
     "contrast",
     "Settings",
     ThisComputer,
     {}},
    {Action::WhatsNew, "whats_new", "What is new", "info", "Settings", 0, {}},
    // It writes Scripts.packages to the config file.
    {Action::ManagePackages, "manage_packages", "Packages…", "package", "Settings", ThisComputer, {}},
    {Action::UrlsOpen, "show_urls_open", "Open a URL on Screen", "external", "Text", OfPane, {"Ctrl+Shift+G"}},
    {Action::UrlsCopy, "show_urls_copy", "Copy a URL on Screen", "link", "Text", OfPane, {"Ctrl+Shift+Y"}},
    {Action::UnicodeInput, "unicode_input", "Insert Unicode Character", "text", "Text", OfPane, {"Ctrl+Shift+U"}},

    {Action::OpenFileManager,
     "open_file_manager",
     "Open File Manager Here",
     "folder",
     "Panes",
     OfPane | ThisComputer,
     {}},
    {Action::CloseTabsLeft, "close_tabs_left", "Close Tabs to the Left", "closeLeft", "Tabs", Structural, {}},
    {Action::CloseTabsRight, "close_tabs_right", "Close Tabs to the Right", "closeRight", "Tabs", Structural, {}},
};

const ActionInfo* infoOf(Action action)
{
    const auto it = std::find_if(std::begin(Actions), std::end(Actions), [&](const ActionInfo& a) {
        return a.action == action;
    });
    return it == std::end(Actions) ? nullptr : it;
}

bool hasTrait(Action action, unsigned trait)
{
    const ActionInfo* info = infoOf(action);
    return info && (info->traits.bits & trait) != 0;
}

QString keyText(int combo)
{
    return QKeySequence(QKeyCombination::fromCombined(combo)).toString(QKeySequence::PortableText);
}

int hexDigit(QChar c)
{
    const char16_t u = c.unicode();
    if (u >= '0' && u <= '9')
        return u - '0';
    if (u >= 'a' && u <= 'f')
        return u - 'a' + 10;
    if (u >= 'A' && u <= 'F')
        return u - 'A' + 10;
    return -1;
}

} // namespace

QString Keybinds::token(Action action)
{
    const ActionInfo* info = infoOf(action);
    return info ? QLatin1String(info->token) : QString();
}

Action Keybinds::fromToken(const QString& token)
{
    const auto it = std::find_if(std::begin(Actions), std::end(Actions), [&](const ActionInfo& a) {
        return token == QLatin1String(a.token);
    });
    return it == std::end(Actions) ? Action::None : it->action;
}

QString Keybinds::title(Action action)
{
    const ActionInfo* info = infoOf(action);
    return info ? QString::fromUtf8(info->title) : QString();
}

QString Keybinds::icon(Action action)
{
    const ActionInfo* info = infoOf(action);
    return info ? QLatin1String(info->icon) : QString();
}

QString Keybinds::group(Action action)
{
    const ActionInfo* info = infoOf(action);
    return info ? QLatin1String(info->group) : QString();
}

QStringList Keybinds::keyParts(const QString& shortcut)
{
    const QString trimmed = shortcut.trimmed();
    if (trimmed.isEmpty())
        return {};
    const QKeySequence seq = QKeySequence::fromString(trimmed, QKeySequence::NativeText);
    if (seq.isEmpty())
        return {trimmed};
    QStringList parts;
    for (int i = 0; i < seq.count(); ++i) {
        const QKeyCombination combo = seq[i];
        const Qt::KeyboardModifiers mods = combo.keyboardModifiers();
        if (mods & Qt::ControlModifier)
            parts << QStringLiteral("Ctrl");
        if (mods & Qt::AltModifier)
            parts << QStringLiteral("Alt");
        if (mods & Qt::ShiftModifier)
            parts << QStringLiteral("Shift");
        if (mods & Qt::MetaModifier)
            parts << QStringLiteral("Meta");
        const QString base = QKeySequence(combo.key()).toString(QKeySequence::NativeText);
        if (!base.isEmpty())
            parts << base;
    }
    return parts;
}

bool Keybinds::isPaneAction(Action action)
{
    return hasTrait(action, OfPane);
}

bool Keybinds::readsPaneText(Action action)
{
    return hasTrait(action, ReadsText);
}

bool Keybinds::reachesThisComputer(Action action)
{
    return hasTrait(action, ThisComputer);
}

bool Keybinds::isStructural(Action action)
{
    return hasTrait(action, Structural);
}

QList<Action> Keybinds::allActions()
{
    QList<Action> out;
    for (const ActionInfo& a : Actions) {
        out.append(a.action);
    }
    return out;
}

QVariantMap Keybinds::defaultMap()
{
    QVariantMap map;
    for (const ActionInfo& a : Actions) {
        if (a.defaults.size() == 1) {
            map.insert(QLatin1String(a.token), QString::fromLatin1(*a.defaults.begin()));
        } else {
            QStringList list;
            for (const char* k : a.defaults) {
                list.append(QString::fromLatin1(k));
            }
            map.insert(QLatin1String(a.token), list);
        }
    }
    return map;
}

Keybinds Keybinds::defaults()
{
    // Settings holds one per instance; parsing every default sequence each time is waste.
    static const Keybinds Defaults = fromMap(defaultMap());
    return Defaults;
}

bool Keybinds::usesLeader(const QString& sequence)
{
    const QString text = sequence.trimmed();
    if (!text.startsWith(QLatin1String("Leader"), Qt::CaseInsensitive))
        return false;
    const QString rest = text.mid(6).trimmed();
    return rest.isEmpty() || rest.startsWith(QLatin1Char(','));
}

std::optional<int> Keybinds::parse(const QString& sequence, const QString& target, QStringList* errors)
{
    // Leader sequences belong to KeyModes, even a bare "Leader".
    if (sequence.trimmed().isEmpty() || usesLeader(sequence)) {
        return std::nullopt;
    }
    const QKeySequence seq = QKeySequence::fromString(sequence, QKeySequence::PortableText);
    if (seq.isEmpty() || seq[0].key() == Qt::Key_unknown) {
        if (errors) {
            errors->append(QStringLiteral("cannot parse key \"%1\" for %2").arg(sequence, target));
        }
        return std::nullopt;
    }
    if (seq.count() > 1)
        return std::nullopt; // handled by KeyModes
    return QKeyCombination(seq[0].keyboardModifiers() & RelevantMods, seq[0].key()).toCombined();
}

void Keybinds::unbind(int combo)
{
    if (m_byKey.remove(combo) + m_scriptByKey.remove(combo) + m_textByKey.remove(combo) > 0) {
        m_order.removeAll(combo);
    }
}

Keybinds Keybinds::fromMap(const QVariantMap& map, QStringList* errors)
{
    auto error = [errors](const QString& text) {
        if (errors)
            errors->append(text);
    };
    auto sequencesOf = [&](const QString& target, const QVariant& v) {
        if (v.typeId() == QMetaType::QString)
            return QStringList{v.toString()};
        QStringList out;
        if (v.typeId() == QMetaType::QStringList)
            return v.toStringList();
        if (v.typeId() == QMetaType::QVariantList) {
            for (const QVariant& item : v.toList()) {
                if (item.typeId() == QMetaType::QString)
                    out << item.toString();
                else
                    error(QStringLiteral("binding for %1 must be a key string or a list of them").arg(target));
            }
            return out;
        }
        error(QStringLiteral("binding for %1 must be a key string or a list of them").arg(target));
        return out;
    };

    Keybinds kb;
    // Defaults first: a key the config binds explicitly then takes the key
    // away from the default that held it, whatever the table order.
    for (const ActionInfo& a : Actions) {
        if (map.contains(QLatin1String(a.token)))
            continue;
        for (const char* d : a.defaults) {
            if (const auto combo = parse(QString::fromLatin1(d), QLatin1String(a.token), errors)) {
                kb.unbind(*combo);
                kb.m_byKey.insert(*combo, a.action);
                kb.m_order << *combo;
            }
        }
    }
    QHash<int, QString> explicitOwner;
    auto claim = [&](const QString& sequence, const QString& target) -> std::optional<int> {
        const auto combo = parse(sequence, target, errors);
        if (!combo)
            return std::nullopt;
        if (const auto owner = explicitOwner.constFind(*combo); owner != explicitOwner.constEnd()) {
            if (*owner != target) {
                error(QStringLiteral("%1 binds %2, which %3 already uses").arg(target, keyText(*combo), *owner));
            }
            return std::nullopt;
        }
        explicitOwner.insert(*combo, target);
        kb.unbind(*combo);
        kb.m_order << *combo;
        return combo;
    };
    for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
        const QString& target = it.key();
        // Key tables and their exit live in KeyModes.
        if (target.startsWith(TablePrefix) || target == PopKeyTable)
            continue;
        const auto action = std::find_if(std::begin(Actions), std::end(Actions), [&](const ActionInfo& a) {
            return target == QLatin1String(a.token);
        });
        if (action != std::end(Actions)) {
            for (const QString& s : sequencesOf(target, it.value())) {
                if (const auto combo = claim(s, target))
                    kb.m_byKey.insert(*combo, action->action);
            }
        } else if (target.startsWith(ScriptPrefix)) {
            // "script:foo" would bind a key that only ever fails to run.
            if (!isScriptTarget(target)) {
                error(QStringLiteral("\"%1\" names no script command. Use script:<script id>.<command>").arg(target));
                continue;
            }
            for (const QString& s : sequencesOf(target, it.value())) {
                if (const auto combo = claim(s, target)) {
                    kb.m_scriptByKey.insert(*combo, target.mid(ScriptPrefix.size()));
                }
            }
        } else if (target.startsWith(TextPrefix)) {
            const QByteArray bytes = unescape(target.mid(TextPrefix.size()));
            if (bytes.isEmpty()) {
                error(QStringLiteral("\"%1\" sends nothing. Check its escapes").arg(target));
                continue;
            }
            for (const QString& s : sequencesOf(target, it.value())) {
                if (const auto combo = claim(s, target))
                    kb.m_textByKey.insert(*combo, bytes);
            }
        } else {
            error(QStringLiteral("unknown action \"%1\"").arg(target));
        }
    }
    return kb;
}

QList<int> Keybinds::combinations(const QKeyEvent* event, char32_t base)
{
    const auto mods = event->modifiers() & RelevantMods;
    const int key = event->key();
    QList<int> result{QKeyCombination(mods, Qt::Key(key)).toCombined()};
    auto add = [&result](Qt::KeyboardModifiers m, int k) {
        const int combined = QKeyCombination(m, Qt::Key(k)).toCombined();
        if (!result.contains(combined))
            result << combined;
    };
    // Qt reports Shift+Tab as Backtab, while bindings name it Shift+Tab.
    if (key == Qt::Key_Backtab)
        add(mods | Qt::ShiftModifier, Qt::Key_Tab);
    int baseKey = 0;
    if (base >= 0x20 && base < 0x7F) {
        baseKey = (base >= 'a' && base <= 'z') ? int(base - 'a' + 'A') : int(base);
        add(mods, baseKey);
    }
    // A symbol that needs Shift on this layout ("%" is Shift+5 on a US one)
    // also matches a binding that names the symbol alone. A letter's key is
    // the same with and without Shift, so Ctrl+Shift+A never matches Ctrl+A.
    const bool symbol = key > 0x20 && key < 0x7F && !(key >= Qt::Key_A && key <= Qt::Key_Z);
    if ((mods & Qt::ShiftModifier) && symbol && key != baseKey)
        add(mods & ~Qt::ShiftModifier, key);
    return result;
}
template<typename T>
static const T* lookup(const QHash<int, T>& map, const QKeyEvent* event, char32_t base)
{
    for (int key : Keybinds::combinations(event, base)) {
        if (auto it = map.constFind(key); it != map.constEnd())
            return &*it;
    }
    return nullptr;
}

Action Keybinds::match(const QKeyEvent* event, char32_t base) const
{
    const Action* a = lookup(m_byKey, event, base);
    return a ? *a : Action::None;
}

QString Keybinds::matchScript(const QKeyEvent* event, char32_t base) const
{
    const QString* s = lookup(m_scriptByKey, event, base);
    return s ? *s : QString();
}

QByteArray Keybinds::matchText(const QKeyEvent* event, char32_t base) const
{
    const QByteArray* b = lookup(m_textByKey, event, base);
    return b ? *b : QByteArray();
}

QByteArray Keybinds::unescape(const QString& text)
{
    QByteArray out;
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text[i] != QLatin1Char('\\')) {
            if (text[i].isHighSurrogate()) {
                if (i + 1 >= text.size() || !text[i + 1].isLowSurrogate())
                    return {};
                out += text.mid(i, 2).toUtf8();
                ++i;
            } else {
                if (text[i].isLowSurrogate())
                    return {};
                out += QString(text[i]).toUtf8();
            }
            continue;
        }
        if (++i >= text.size()) {
            return {};
        }
        // Exactly @p digits hex digits: no "0x" prefix, sign or space.
        auto hex = [&](int digits) -> std::optional<char32_t> {
            const QString part = text.mid(i + 1, digits);
            if (part.size() != digits) {
                return std::nullopt;
            }
            char32_t v = 0;
            for (const QChar c : part) {
                const int d = hexDigit(c);
                if (d < 0) {
                    return std::nullopt;
                }
                v = v * 16 + char32_t(d);
            }
            i += digits;
            return v;
        };
        switch (text[i].unicode()) {
        case 'e':
            out += '\x1b';
            break;
        case 'r':
            out += '\r';
            break;
        case 'n':
            out += '\n';
            break;
        case 't':
            out += '\t';
            break;
        case '\\':
            out += '\\';
            break;
        case 'x':
            if (const auto v = hex(2)) {
                out += char(*v);
            } else {
                return {};
            }
            break;
        case 'u': {
            auto value = hex(4);
            if (!value)
                return {};
            if (*value >= 0xD800 && *value <= 0xDBFF) {
                if (text.mid(i + 1, 2) != QLatin1String("\\u"))
                    return {};
                i += 2;
                const auto low = hex(4);
                if (!low || *low < 0xDC00 || *low > 0xDFFF)
                    return {};
                *value = 0x10000 + ((*value - 0xD800) << 10) + (*low - 0xDC00);
            } else if (*value >= 0xDC00 && *value <= 0xDFFF)
                return {};
            out += QString::fromUcs4(&*value, 1).toUtf8();
            break;
        }
        default:
            return {};
        }
    }
    return out;
}

bool Keybinds::isScriptTarget(const QString& target)
{
    if (!target.startsWith(ScriptPrefix))
        return false;
    // ScriptHost splits the command at the first dot, as here.
    const qsizetype dot = target.indexOf(QLatin1Char('.'), ScriptPrefix.size());
    return dot > ScriptPrefix.size() && dot < target.size() - 1;
}

QStringList Keybinds::bindingsOfScript(const QString& command) const
{
    QStringList out;
    for (int combo : scriptKeys().value(command))
        out.append(QKeySequence(QKeyCombination::fromCombined(combo)).toString(QKeySequence::NativeText));
    return out;
}

QHash<QString, QList<int>> Keybinds::scriptKeys() const
{
    QHash<QString, QList<int>> out;
    for (int combo : m_order) {
        if (const auto it = m_scriptByKey.constFind(combo); it != m_scriptByKey.constEnd())
            out[*it].append(combo);
    }
    return out;
}

QStringList Keybinds::bindingsOf(Action action) const
{
    QStringList out;
    for (int combo : m_order) {
        if (const auto it = m_byKey.constFind(combo); it != m_byKey.constEnd() && *it == action) {
            out.append(QKeySequence(QKeyCombination::fromCombined(combo)).toString(QKeySequence::NativeText));
        }
    }
    return out;
}

} // namespace Afterglow
