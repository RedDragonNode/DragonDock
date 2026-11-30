![DragonDock](media/banner-2400.png)

# DragonDock

DragonDock adds extended docks to OBS Studio 33 on Windows: dock layouts with a layout bar, snap layouts for docks like in Windows 11, a scenes dock with folders and colours, and a favourites dock.

It works on its own. When DragonCast is installed, DragonDock handles DragonCast's docks as well.

> Unofficial third-party plugin by RedDragonNode. It is not made, endorsed or supported by the OBS Project.

*Deutsch weiter unten.*

## Features

- **Layouts**
  - Save the arrangement of all docks under a name, floating docks included.
  - Switch between layouts from the **layout bar**. **Live** and **Build** are always there.
  - A layout can be bound to an OBS profile, a scene collection, or both. It is then applied when that profile or collection becomes active.
- **Snap layouts for docks**: right-click a dock title (or use the button in the layout bar), then click a field. You can place the dock in the OBS window or on any monitor.
- **Dock layout editor**: open it by right-clicking the snap button. Drag docks into the fields of a monitor split, or make your own splits.
- **DragonDock Scenes** dock: the scenes with folders and colours.
- **DragonDock Favourites** dock: favourite scenes as large buttons, shown in the Live layout. You choose favourites in the Build layout, by right-clicking a scene.
- **RedDragon** OBS theme with a custom style in colours of your choice (Tools → DragonDock Settings → Design). This also applies when DragonCast is installed.
- Settings: **Tools → DragonDock Settings**.
- German and English, following the OBS language.

Other plugins can register their docks and canvases with DragonDock. See [docs/integration.md](docs/integration.md).

## Installation

Download the newest release from [Releases](https://github.com/RedDragonNode/DragonDock/releases).

**Installer (recommended for a normal OBS install):** run `dragondock-<version>-windows-x64-installer.exe`.

- It installs into `C:\ProgramData\obs-studio\plugins\dragondock\`. For a portable OBS, choose `<OBS folder>\plugins\dragondock` instead.
- It asks for admin rights and warns while OBS is running.
- You can remove DragonDock again in Windows' "Apps & features".
- The installer is not code-signed, so Windows SmartScreen may warn. Click "More info", then "Run anyway". If you prefer, use the ZIP.

**ZIP:** copy the folder `dragondock` from the ZIP into the OBS plugins folder:

- Normal install: `C:\ProgramData\obs-studio\plugins\dragondock\`. The folder holds `dragondock.dll` and `data\`.
- Portable OBS: `<OBS>\plugins\dragondock\`.

Then restart OBS.

## Building

DragonDock uses the [obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate) build system (OBS 33.0.3, Qt 6):

```
cmake --preset windows-x64
cmake --build build_x64 --config RelWithDebInfo
```

The installer is built with [Inno Setup 6](https://jrsoftware.org/isinfo.php) from `installer/dragondock.iss`. The result goes to `release/`:

```
cd installer
ISCC.exe /DVersion=1.0.0 dragondock.iss
```

## License

GPL v2 or later, see [LICENSE](LICENSE).

---

## Deutsch

DragonDock bringt erweiterte Docks für OBS Studio 33 unter Windows:

- Dock-Layouts mit Layoutleiste. „Live“ und „Bauen“ sind immer da. Ein Layout lässt sich an ein Profil, eine Szenensammlung oder beides binden.
- Andock-Layouts wie in Windows 11, für das OBS-Fenster und jeden Monitor.
- Einen Dock-Layout-Editor.
- Das Dock „DragonDock Szenen“ mit Ordnern und Farben.
- Das Dock „DragonDock Favoriten“.
- Das OBS-Design „RedDragon“.

DragonDock läuft allein. Ist DragonCast installiert, übernimmt DragonDock auch dessen Docks. Die Einstellungen findest du unter Werkzeuge → DragonDock-Einstellungen.

**Installation:** Lade unter [Releases](https://github.com/RedDragonNode/DragonDock/releases) den Installer (`…-installer.exe`) oder die ZIP-Datei herunter.

- Der Installer installiert nach `C:\ProgramData\obs-studio\plugins\dragondock\`. Windows SmartScreen kann warnen, weil der Installer nicht signiert ist: „Weitere Informationen“ → „Trotzdem ausführen“.
- Aus der ZIP-Datei kopierst du den Ordner `dragondock` in den Plugin-Ordner von OBS.

Danach OBS neu starten.
