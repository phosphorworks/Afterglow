// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

class QQmlComponent;

namespace AfterglowRender {
class GpuDevice;
}

namespace Afterglow {

class AudioController;
class ScriptHost;
class SettingsStore;
class ShaderLibrary;
class WhatsNewStore;

/// What every window shares: one GPU device, the settings, the chrome's QML
/// component, the shader library, the scripts, the audio analyzer and release notes.
struct Services
{
    AfterglowRender::GpuDevice& device;
    SettingsStore& settings;
    QQmlComponent& chrome;
    ShaderLibrary& shaders;
    ScriptHost& scripts;
    AudioController& audio;
    WhatsNewStore& whatsNew;
};

} // namespace Afterglow
