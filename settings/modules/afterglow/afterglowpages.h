// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "shaders/PackFiles.h"

#include <PhosphorControl/ConfigPageController.h>

#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <optional>

namespace Afterglow::ControlModule {

class AfterglowSettings;

/// One page of the module, as data.
struct PageData
{
    QString id;
    /// The settings of the page, with the anchor and the section of each one.
    QList<PhosphorControl::ConfigEntry> entries;
};

/// The pages in the order of the sidebar. The page "privacy" is not one of them: it has a controller of its own.
[[nodiscard]] const QList<PageData>& afterglowPages();

/// The settings of @p page that have a row in a settings app with @p modules. A reset of the page leaves the others.
/// The pointer hides for each program in the input settings of Phosphor, so the setting of Afterglow has a row only
/// next to PlasmaZones, on a desktop without them.
[[nodiscard]] QList<PhosphorControl::ConfigEntry> shownEntries(const PageData& page, const QStringList& modules);

/// Whether a reset of a page leaves @p setting as it is. The packages, their options and their sources are choices and
/// approvals of the user, and no default can stand in for them.
/// They are the section "packages" of their own, so a reset of the section "scripts" leaves them too. resetSection() of
/// "packages" resets all of them, so no page offers it.
[[nodiscard]] bool isKeptOnReset(const PhosphorControl::ConfigKey& setting);

/// The anchor of a setting: `fontFamily` for Font.family. So each one is unique in the module.
[[nodiscard]] QString anchorOf(const QString& group, const QString& key);

/// A page of Afterglow. It binds `values`, and asks meta() for the ranges and the choices.
class AfterglowPageController : public PhosphorControl::ConfigPageController
{
    Q_OBJECT
    /// The anchors of the settings that do not have their default, for the reset button of a row.
    Q_PROPERTY(QStringList customized READ customized NOTIFY customizedChanged)
    /// Whether the terminal has the colors of a theme in place of the ones of the user. A theme without a file, for
    /// example one that is gone, has none.
    Q_PROPERTY(bool themeHasColors READ themeHasColors NOTIFY themeHasColorsChanged)
    /// The names of the profiles beside the config file.
    Q_PROPERTY(QStringList profiles READ profiles NOTIFY profilesChanged)
    /// The folder with their files.
    Q_PROPERTY(QString profilesFolder READ profilesFolder CONSTANT)

public:
    AfterglowPageController(const QString& id, AfterglowSettings& settings,
                            const QList<PhosphorControl::ConfigEntry>& entries, QObject* parent = nullptr);

    [[nodiscard]] QStringList customized() const;
    [[nodiscard]] bool themeHasColors() const;

    /// Gives the setting at @p anchor the color of the user, also when it is the default one.
    Q_INVOKABLE void setColor(const QString& anchor, const QString& color);
    /// The color @p text of a setting as "#rrggbb". Empty when Afterglow does not read it as a color.
    [[nodiscard]] Q_INVOKABLE QString hexColor(const QString& text) const;

    /// Whether the setting at @p anchor can have @p value.
    [[nodiscard]] Q_INVOKABLE bool takes(const QString& anchor, const QVariant& value) const;

    [[nodiscard]] QStringList profiles() const;
    [[nodiscard]] static QString profilesFolder();
    /// Shows the folder of the profiles in the file manager, and makes the folder when there is none. Returns whether
    /// it could.
    [[nodiscard]] Q_INVOKABLE bool openProfiles() const;
    /// The path of the file or folder @p url of a dialog. Empty when it is not on this computer.
    [[nodiscard]] Q_INVOKABLE QString localPath(const QUrl& url) const;
    /// The folder where a dialog for @p path starts: the one at @p path, or the home folder when there is none.
    [[nodiscard]] Q_INVOKABLE QUrl folderUrl(const QString& path) const;

    void apply() override;
    /// Leaves each setting of isKeptOnReset() as it is.
    void resetToDefaults() override;

Q_SIGNALS:
    void customizedChanged();
    void themeHasColorsChanged();
    void profilesChanged();

protected:
    [[nodiscard]] AfterglowSettings& settings() const;

private:
    [[nodiscard]] QStringList readCustomized() const;
    [[nodiscard]] QString theme() const;
    [[nodiscard]] bool readThemeHasColors() const;
    void updateTheme();
    [[nodiscard]] static QStringList readProfiles();

    AfterglowSettings& m_settings;
    QStringList m_customized;
    QString m_theme;
    bool m_themeHasColors = false;
    QStringList m_profiles;
};

/// The page of the fonts.
class FontPageController final : public AfterglowPageController
{
    Q_OBJECT

public:
    using AfterglowPageController::AfterglowPageController;

    /// The characters of @p text, a key of Font.symbolMap, in one spelling. Empty when Afterglow does not read it.
    [[nodiscard]] Q_INVOKABLE QString characterRanges(const QString& text) const;

    /// What @p code, an entry of Font.features, says: `name`, `isOn` and `isForAllText`. Empty when Afterglow does not
    /// read it.
    [[nodiscard]] Q_INVOKABLE QVariantMap fontFeature(const QString& code) const;

    /// The installed families that Afterglow can draw in each size. That is every scalable font, also a color emoji
    /// font, but no font of the settings app itself. With @p isForText only the ones with the letters A to Z, which
    /// symbol and emoji fonts do not have.
    [[nodiscard]] Q_INVOKABLE QStringList drawableFonts(bool isForText) const;
};

/// The page of the colors.
class ColorsPageController final : public AfterglowPageController
{
    Q_OBJECT
    /// The 16 colors of Colors.palette, each as "#rrggbb". The default stands in for an entry that is missing or that
    /// is no color.
    Q_PROPERTY(QStringList palette READ palette NOTIFY changed)

public:
    using AfterglowPageController::AfterglowPageController;

    [[nodiscard]] QStringList palette() const;
    /// Gives one color of the palette the color of the user, also when it is the default one. The other entries stay as
    /// they are.
    Q_INVOKABLE void setPaletteColor(int index, const QString& color);

    /// The installed themes, each { value, text }. The first one has no value and follows the desktop.
    [[nodiscard]] Q_INVOKABLE QVariantList themes() const;
};

/// The page of the shell, the cursor and the bell.
class BehaviorPageController final : public AfterglowPageController
{
    Q_OBJECT

public:
    using AfterglowPageController::AfterglowPageController;

    /// Whether @p text, a value of Terminal.shellIntegration, turns off all of it.
    [[nodiscard]] Q_INVOKABLE bool isShellIntegrationOff(const QString& text) const;
    /// Whether an environment variable can have the name @p name.
    [[nodiscard]] Q_INVOKABLE bool isVariableName(const QString& name) const;
    /// Whether Afterglow sets the variable @p name itself, so that Terminal.env cannot.
    [[nodiscard]] Q_INVOKABLE bool isOwnVariable(const QString& name) const;
};

/// The page of the mouse and the links.
class MousePageController final : public AfterglowPageController
{
    Q_OBJECT
    /// The most patterns of link hints that Afterglow uses, and the most words of a command, with its program.
    Q_PROPERTY(int maxHintPatterns READ maxHintPatterns CONSTANT)
    Q_PROPERTY(int maxCommandWords READ maxCommandWords CONSTANT)

public:
    using AfterglowPageController::AfterglowPageController;

    /// The program and the arguments @p command as one text, and those of a text. Quotes keep spaces in one word.
    [[nodiscard]] Q_INVOKABLE QString commandText(const QStringList& command) const;
    [[nodiscard]] Q_INVOKABLE QStringList commandWords(const QString& text) const;
    /// The type of a link that Afterglow reads @p text as: "https" for "HTTPS:". Empty when it is none.
    [[nodiscard]] Q_INVOKABLE QString linkType(const QString& text) const;
    /// The mistake in the regular expression @p pattern, or empty.
    [[nodiscard]] Q_INVOKABLE QString patternMistake(const QString& pattern) const;
    [[nodiscard]] static int maxHintPatterns();
    [[nodiscard]] static int maxCommandWords();
};

/// The page of the permissions.
class PermissionsPageController final : public AfterglowPageController
{
    Q_OBJECT
    /// The script packages that Afterglow can load, each { id, name, on, permissions, warnings }. A permission is
    /// { name, text, reason, isNew }. A permission is new when the user approved a version of the package without it.
    Q_PROPERTY(QVariantList packages READ packages NOTIFY packagesChanged)

public:
    PermissionsPageController(const QString& id, AfterglowSettings& settings,
                              const QList<PhosphorControl::ConfigEntry>& entries, QObject* parent = nullptr);

    [[nodiscard]] QVariantList packages();
    /// Turns the package @p id on or off. @p approved are the permissions that the user saw and approved.
    Q_INVOKABLE void setPackage(const QString& id, bool on, const QStringList& approved);

    /// The mistake in @p text, a rule of Notifications.filters, or empty.
    [[nodiscard]] Q_INVOKABLE QString notificationRuleMistake(const QString& text) const;
    /// Whether a package source can have the name @p text, or the address @p text.
    [[nodiscard]] Q_INVOKABLE bool isSourceName(const QString& text) const;
    [[nodiscard]] Q_INVOKABLE bool isSourceAddress(const QString& text) const;

Q_SIGNALS:
    void packagesChanged();

private:
    [[nodiscard]] QVariantList readPackages() const;
    void updatePackages();

    /// Nothing until something reads the list.
    std::optional<QVariantList> m_packages;
};

/// The page of the effects.
class EffectsPageController final : public AfterglowPageController
{
    Q_OBJECT
    /// The installed shader packs, each { value, text, places }. The packs of a script package are in it
    /// when the package is on. The page cannot know that a package fails to run, and it leaves out the packages that
    /// only a profile turns on.
    Q_PROPERTY(QVariantList effects READ effects NOTIFY effectsChanged)

public:
    EffectsPageController(const QString& id, AfterglowSettings& settings,
                          const QList<PhosphorControl::ConfigEntry>& entries, QObject* parent = nullptr);

    [[nodiscard]] QVariantList effects();
    /// The effects in use that have parameters, in the order of the page, each { ref, name, places, rows }. A row is
    /// { ref, effect, id, text, type, unit, from, to, decimals, standard, value, isSet }, with the reference and the
    /// name of its effect. `value` is what the terminal uses, and `isSet` tells whether the file has an entry. An image
    /// has no row.
    [[nodiscard]] Q_INVOKABLE QVariantList effectParameters() const;
    /// Writes @p changes to Shaders.params, each { ref, id, value }. One without a value takes the entry out.
    Q_INVOKABLE void setEffectParameters(const QVariantList& changes);

Q_SIGNALS:
    void effectsChanged();

private:
    [[nodiscard]] QList<Packs::Pack> readPacks() const;
    [[nodiscard]] QVariantList readEffects() const;
    void updateEffects();

    /// Nothing until something reads the list.
    std::optional<QVariantList> m_effects;
};

} // namespace Afterglow::ControlModule
