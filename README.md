![DragonDock](media/banner-2400.png)

# DragonDock

**Dock layouts for OBS Studio.** Save how your docks are arranged, switch between arrangements with one click, and snap docks into place like windows in Windows 11.

[![Latest release](https://img.shields.io/github/v/release/RedDragonNode/DragonDock?label=download)](https://github.com/RedDragonNode/DragonDock/releases/latest)
![OBS Studio 33](https://img.shields.io/badge/OBS%20Studio-33-302E31)
![Windows x64](https://img.shields.io/badge/Windows-x64-0078D4)
![License GPL v2+](https://img.shields.io/badge/license-GPL%20v2%2B-blue)

> Unofficial third-party plugin by RedDragonNode. It is not made, endorsed or supported by the OBS Project.

*Deutsch weiter unten.*

![OBS with DragonDock: the layout bar on top, the DragonDock Scenes dock with folders and colours on the left](media/screenshots/overview.png)

## What it does

- **Layouts with one click.** Save the arrangement of all docks under a name, floating docks included. The **layout bar** switches between them. **Live** and **Build** are always there: a tidy view while you stream, a full one while you set things up.
- **Layouts that follow your profile.** Bind a layout to an OBS profile, a scene collection, or both. It is applied when that profile or collection becomes active.
- **Snap layouts for docks.** Right-click a dock's title (or use the button in the layout bar) and click a field. The dock goes there, in the OBS window or on any monitor.
- **Tabs for floating docks.** Drag a floating dock onto another one, and they share a window as tabs, as docks inside OBS do. Layouts remember these groups. Double-click the title to dock them back.
- **Dock layout editor.** Right-click the snap button to drag docks into the fields of a monitor split, or make your own splits. Several docks in one field become tabs.
- **Scenes dock with folders and colours.** Keep many scenes in order.
- **Favourites dock.** Your most used scenes as large buttons, shown in the Live layout. Pick them in the Build layout by right-clicking a scene.
- **RedDragon theme.** An OBS theme in colours of your choice (Tools → DragonDock Settings → Design).
- German and English, following the OBS language.

## Screenshots

**The layout bar.** One click switches the whole arrangement of docks.

![The layout bar with Live, Build and two own layouts](media/screenshots/layout-bar.png)

**Live layout with the favourites dock.** Large buttons for the scenes you need while streaming.

![The Live layout with the DragonDock Favourites dock on the right](media/screenshots/live-favourites.png)

**Snap layouts.** Right-click a dock's title and click a field, in the OBS window or on any monitor.

![The snap menu for the Audio Mixer dock](media/screenshots/snap-menu.png)

**Dock layout editor.** Drag docks into the fields of a split.

![The dock layout editor with two docks in a two-column split](media/screenshots/layout-editor.png)

**Settings.** Manage your layouts, and choose the colours of the RedDragon theme.

<p>
<img src="media/screenshots/settings-layouts.png" alt="DragonDock Settings, Layouts page" width="49%">
<img src="media/screenshots/settings-design.png" alt="DragonDock Settings, Design page" width="49%">
</p>

## Installation

Requires **OBS Studio 33** on **Windows x64**. Download the newest release from [Releases](https://github.com/RedDragonNode/DragonDock/releases/latest).

**Installer (recommended):** run `dragondock-<version>-windows-x64-installer.exe`.

- It installs into `C:\ProgramData\obs-studio\plugins\dragondock\`. For a portable OBS, choose `<OBS folder>\plugins\dragondock` instead.
- It asks for admin rights and warns while OBS is running.
- You can remove DragonDock again in Windows' "Apps & features".
- The installer is not code-signed, so Windows SmartScreen may warn. Click "More info", then "Run anyway". If you prefer, use the ZIP.

**ZIP:** copy the folder `dragondock` from the ZIP into the OBS plugins folder:

- Normal install: `C:\ProgramData\obs-studio\plugins\dragondock\`. The folder holds `dragondock.dll` and `data\`.
- Portable OBS: `<OBS folder>\plugins\dragondock\`.

Then restart OBS. The settings are under **Tools → DragonDock Settings**.

## Works with other Dragon plugins

DragonDock runs on its own. It is also part of a small family of plugins by RedDragonNode:

- **[DragonCast](https://github.com/RedDragonNode/DragonCast)**: multistreaming. With DragonCast installed, DragonDock handles DragonCast's docks as well, and takes over the layouts of older DragonCast versions.
- **[DragonNest](https://github.com/RedDragonNode/DragonNest)**: shows all Dragon plugins inside OBS and tells you when an update is out.

Other plugins can register their docks and canvases with DragonDock. See [docs/integration.md](docs/integration.md).

## Problems and ideas

Found a bug or have an idea? Please open an [issue](https://github.com/RedDragonNode/DragonDock/issues/new/choose). For a bug, the OBS log helps a lot (Help → Log Files → Upload Current Log File).

## Building

DragonDock uses the [obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate) build system (OBS 33.0.3, Qt 6):

```
cmake --preset windows-x64
cmake --build build_x64 --config RelWithDebInfo
```

The installer is built with [Inno Setup 6](https://jrsoftware.org/isinfo.php) from `installer/dragondock.iss`. The result goes to `release/`:

```
cd installer
ISCC.exe /DVersion=1.1.0 dragondock.iss
```

## License

GPL v2 or later, see [LICENSE](LICENSE).

---

## Deutsch

**Dock-Layouts für OBS Studio.** Speichere, wie deine Docks angeordnet sind, wechsle mit einem Klick zwischen Anordnungen und lass Docks einrasten wie Fenster in Windows 11.

- **Layouts mit einem Klick** über die Layoutleiste. „Live“ und „Bauen“ sind immer da.
- Ein Layout lässt sich an ein **Profil**, eine **Szenensammlung** oder beides binden.
- **Andock-Layouts** wie in Windows 11, für das OBS-Fenster und jeden Monitor, dazu ein **Dock-Layout-Editor**. Mehrere Docks in einem Feld werden dort zu Reitern.
- **Reiter für schwebende Docks:** Zieh ein schwebendes Dock auf ein anderes, und beide teilen sich ein Fenster, wie Docks im OBS-Fenster. Layouts merken sich diese Gruppen, ein Doppelklick auf den Titel dockt sie wieder an.
- Das Dock **„DragonDock Szenen“** mit Ordnern und Farben und das Dock **„DragonDock Favoriten“**.
- Das OBS-Design **„RedDragon“** in Farben deiner Wahl.

DragonDock läuft allein. Ist [DragonCast](https://github.com/RedDragonNode/DragonCast) installiert, übernimmt DragonDock auch dessen Docks. [DragonNest](https://github.com/RedDragonNode/DragonNest) zeigt alle Dragon-Plugins in OBS an. Die Einstellungen findest du unter Werkzeuge → DragonDock-Einstellungen.

**Installation:** Lade unter [Releases](https://github.com/RedDragonNode/DragonDock/releases/latest) den Installer (`…-installer.exe`) oder die ZIP-Datei herunter. Du brauchst OBS Studio 33 unter Windows x64.

- Der Installer installiert nach `C:\ProgramData\obs-studio\plugins\dragondock\`. Windows SmartScreen kann warnen, weil der Installer nicht signiert ist: „Weitere Informationen“ → „Trotzdem ausführen“.
- Aus der ZIP-Datei kopierst du den Ordner `dragondock` in den Plugin-Ordner von OBS.

Danach OBS neu starten.

**Fehler oder Wünsche?** Eröffne ein [Issue](https://github.com/RedDragonNode/DragonDock/issues/new/choose), gern auch auf Deutsch.
