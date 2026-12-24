# Common code (RedDragonNode plugins)

This folder holds code that DragonCast and DragonDock both use. It is kept apart from the plugin code so it can later become a small shared library, for example a git submodule `RedDragonNode/reddragon-common` with a static CMake target.

| File | Purpose |
|---|---|
| `plugin-file.*` | `PluginFilePath`, `PluginIcon` and `PluginText` for the calling plugin's data folder and locale |
| `theme-manager.*` | Installs the RedDragon OBS theme and writes its custom style |
| `obs-style.*` | Source icons, row size and theme classes taken from the running OBS |
| `ask.*` | Yes/no question with buttons in the OBS language |

Icons in `data/icons/` are SVG files for dark themes. Everything that is `#FFFFFF` (written like this, in capitals) turns dark with a light OBS theme. Use `#FFF` for white that must stay white, for example on a red circle.

Rules:

- Nothing here may include plugin files outside `src/common/`.
- The code uses the calling plugin's `obs_module_*` functions. Each plugin ships the files under `data/` that the code needs, and its locale has these keys:
  - `Common.Yes` and `Common.No`
  - `Theme.CustomStyle`
  - for `obs-style`: the icon `icons/src-default.svg`
- Only one plugin writes the theme at a time (see `docs/integration.md`).
