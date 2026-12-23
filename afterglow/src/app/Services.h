// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

namespace AfterglowRender {
class GpuDevice;
}

namespace PhosphorFsLoader {
class ReleaseNotesStore;
}

namespace Afterglow {

class AudioController;
class ChromeEngines;
class ScriptHost;
class SettingsStore;
class ShaderLibrary;

/// What every window shares: one GPU device, the settings, the engines of the
/// chrome, the shader library, the scripts, the audio analyzer and release notes.
struct Services
{
    AfterglowRender::GpuDevice& device;
    SettingsStore& settings;
    ChromeEngines& chrome;
    ShaderLibrary& shaders;
    ScriptHost& scripts;
    AudioController& audio;
    PhosphorFsLoader::ReleaseNotesStore& whatsNew;
};

} // namespace Afterglow
