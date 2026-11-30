# DragonDock integration interface

DragonDock offers a small optional interface. Other plugins, DragonCast first, use it to work with its layouts and snap layouts.
Neither plugin links against the other. Everything goes through the **global proc handler** (`obs_get_proc_handler()`) and the **global signal handler** (`obs_get_signal_handler()`) of libobs.
If DragonDock is missing, a call returns `false` (`proc_handler_call`), and the caller simply goes on without it.

**Interface version: 1** (`Integration::ApiVersion` in `src/integration.hpp`).
The number goes up only when an existing proc or signal changes incompatibly. New procs or new optional fields keep the number, so check that a proc exists by calling it.

## Rules

- DragonDock registers all procs in `obs_module_load`, so they exist before any plugin's `obs_module_post_load`.
- Call them from `obs_module_post_load` or later, on the Qt main thread. Calls from another thread are delivered to the main thread later (queued); getters work from any thread.
- Strings are UTF-8. JSON arguments are objects or arrays as text. Unknown fields are ignored.
- DragonDock is a module named `dragondock`, so `obs_get_module("dragondock")` tells whether it is loaded.

## Procs offered by DragonDock

| Proc | Purpose |
|---|---|
| `void dragondock_get_api(out int version, out bool active)` | Interface version. `active` is `false` while DragonDock is inactive (see "Older DragonCast" below). |
| `void dragondock_register_dock(in string id, in string options)` | Describes a dock the caller has added with `obs_frontend_add_dock_by_id`. `id` is the dock's object name, which is the id given to OBS. `options` is a JSON object, see below. You may call it again to change the options. |
| `void dragondock_unregister_dock(in string id)` | Forgets a dock's description. Call it when the dock is removed. |
| `void dragondock_set_canvases(in string canvases)` | The caller's current canvases, as a JSON array `[{"uuid": "...", "name": "..."}]`. Send the full list whenever it changes, for example after a rename or a scene collection switch. A canvas layout's name follows its canvas's name. |
| `void dragondock_canvas_created(in string uuid, in string name)` | The user has just made a new canvas, and its dock is visible. DragonDock waits about 600 ms, then saves the current arrangement as a new layout bound to the canvas (icon "canvas"). |
| `void dragondock_canvas_removed(in string uuid)` | The user deleted the canvas, so its layout is deleted too. Do not call this on a scene collection switch; use `dragondock_set_canvases` then. |
| `void dragondock_open_settings(in string page)` | Opens Tools → DragonDock Settings. `page` is `"layouts"`, `"design"` or empty. |
| `void dragondock_get_active_layout(out string name, out string builtin)` | The active layout. `builtin` is `"live"`, `"build"` or empty. |

### Dock options (`dragondock_register_dock`)

```json
{ "owner": "dragoncast", "editor": true, "tracked": true }
```

| Field | Default | Meaning |
|---|---|---|
| `owner` | `""` | Module name of the plugin that owns the dock. It is informational. |
| `editor` | `true` | Offer the dock in the dock layout editor. Set `false` for docks the user should not place, such as hidden helper windows. |
| `tracked` | `true` | Count the dock in a layout's "changed since saved" check. Set `false` for docks the plugin shows and hides by itself, so the user is not asked about unsaved changes. DragonDock's own favourites dock is registered this way. |

Docks that are not registered behave as with the defaults. Every dock of the OBS main window can be snapped and is saved in layouts, because a layout is the main window's `saveState()`. Registering is only needed to change these defaults.

## Signals emitted by DragonDock

| Signal | When |
|---|---|
| `void dragondock_layout_applied(string name, string builtin)` | A layout has been applied, after `restoreState`. |

```c
signal_handler_connect(obs_get_signal_handler(), "dragondock_layout_applied", on_layout_applied, data);
```

## What DragonDock expects from DragonCast

DragonCast says that it uses DragonDock for its scenes, favourites and layout docks by registering this proc in its `obs_module_load`:

```
void dragoncast_dock_client(out int version)   // version = 1
```

DragonDock calls it in its `obs_module_post_load`.

- **The proc is there (version ≥ 1):** DragonDock is active. DragonCast must not create its own `dragoncast-scenes` and `dragoncast-favorites` docks, the layout bar or snap layouts. It must not write the RedDragon theme either (see "Theme" below). It should register its docks, such as canvas docks and chat docks, and report its canvases.
- **Older DragonCast (module `dragoncast` loaded, proc missing):** This DragonCast still has these docks itself. DragonDock stays **inactive** so nothing is there twice: no docks, no layout bar, no snap layouts. Tools → DragonDock Settings then only shows a note.

## Theme (RedDragon)

The RedDragon OBS theme belongs to DragonDock: its files (`data/themes`) and the Design page that writes the custom style `RedDragon_Custom.ovt`.

- DragonDock installs the theme at every load, whether DragonCast is loaded or not.
- Other plugins write no theme files and have no Design page of their own. They may offer a button that calls `dragondock_open_settings("design")`.
- Rules for other plugins' widgets, such as DragonCast's `TargetRow`, stay in DragonDock's `RedDragon.obt`. A plugin that needs new rules adds them there.
- When DragonDock has no colours of its own yet, it takes DragonCast's (`plugin_config/dragoncast/theme.json`).

## Taking over from DragonCast

On its first start, DragonDock has no `plugin_config/dragondock/layouts.json`. If `plugin_config/dragoncast/layouts.json` exists, DragonDock takes over the layouts and the user's own splits (`dock-patterns.json`).

The docks that moved get new object names of the same length, so the saved window states stay valid:

| Before (DragonCast) | Now (DragonDock) |
|---|---|
| `dragoncast-scenes` | `dragondock-scenes` |
| `dragoncast-favorites` | `dragondock-favorites` |
| `dragoncastLayoutBar` | `dragondockLayoutBar` |

After loading, DragonDock applies the active layout once, so the renamed docks are back in place. In the scene collection, DragonDock keeps its data (folders and colours of the scenes dock, favourites) under the key `dragondock`. If that key is missing, it reads `main_scene_tree` and `favorites` from the old `dragoncast` key.

## Example (DragonCast side)

```cpp
static bool DragonDockActive()
{
	calldata_t cd;
	calldata_init(&cd);
	bool active = proc_handler_call(obs_get_proc_handler(), "dragondock_get_api", &cd) &&
		      calldata_int(&cd, "version") >= 1 && calldata_bool(&cd, "active");
	calldata_free(&cd);
	return active;
}

static void RegisterCanvasDock(const char *id)
{
	calldata_t cd;
	calldata_init(&cd);
	calldata_set_string(&cd, "id", id);
	calldata_set_string(&cd, "options", "{\"owner\":\"dragoncast\"}");
	proc_handler_call(obs_get_proc_handler(), "dragondock_register_dock", &cd);
	calldata_free(&cd);
}

/* obs_module_load */
static void DockClientVersion(void *, calldata_t *cd) { calldata_set_int(cd, "version", 1); }
proc_handler_add(obs_get_proc_handler(), "void dragoncast_dock_client(out int version)", DockClientVersion, nullptr);
```
