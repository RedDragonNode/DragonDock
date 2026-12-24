/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#include "dock-snap.hpp"
#include "favorites-dock.hpp"
#include "integration.hpp"
#include "layout-manager.hpp"
#include "scene-tree.hpp"
#include "scenes-dock.hpp"
#include "settings-dialog.hpp"
#include "theme-manager.hpp"

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <plugin-support.h>

#include <QAction>
#include <QDockWidget>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QSet>
#include <QTimer>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")

static const char *ScenesDockId = "dragondock-scenes";
static const char *FavoritesDockId = "dragondock-favorites";
/* Key of DragonDock's data in the scene collection */
static const char *SaveKey = "dragondock";

static QPointer<ScenesDock> scenesDock;
static QPointer<FavoritesDock> favoritesDock;

static QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

/* Set once OBS has restored its window: from then on the favourites dock
 * follows the layouts */
static bool favoritesReady = false;
static bool favoritesAdjusting = false;

static QDockWidget *FavoritesDockWidget()
{
	return favoritesDock ? qobject_cast<QDockWidget *>(favoritesDock->parentWidget()) : nullptr;
}

/* The favourites dock exists only in the Live layout: shown there unless the
 * user closed it, hidden in every other layout */
static void UpdateFavoritesVisibility()
{
	QDockWidget *dockWidget = FavoritesDockWidget();
	if (!dockWidget || !favoritesReady)
		return;
	LayoutManager *layouts = LayoutManager::Instance();
	const bool show = layouts->ActiveBuiltin() == QStringLiteral("live") && layouts->FavoritesVisible();

	favoritesAdjusting = true;
	if (show && !layouts->FavoritesPlaced()) {
		/* First time: dock it on the right instead of a floating window */
		auto *mainWindow = static_cast<QMainWindow *>(obs_frontend_get_main_window());
		mainWindow->addDockWidget(Qt::RightDockWidgetArea, dockWidget);
		dockWidget->setFloating(false);
		layouts->SetFavoritesPlaced();
	}
	dockWidget->setVisible(show);
	favoritesAdjusting = false;
}

static void RefreshFavorites()
{
	if (!favoritesDock)
		return;
	QMetaObject::invokeMethod(favoritesDock.data(), &FavoritesDock::Refresh, Qt::QueuedConnection);
	if (scenesDock) {
		const QStringList list = favoritesDock->Favorites();
		scenesDock->Tree()->SetMarked(QSet<QString>(list.begin(), list.end()));
	}
}

static void RefreshScenes()
{
	if (scenesDock)
		QMetaObject::invokeMethod(scenesDock.data(), &ScenesDock::Refresh, Qt::QueuedConnection);
	RefreshFavorites();
}

static void save_callback(obs_data_t *save_data, bool saving, void *)
{
	if (saving) {
		obs_data_t *obj = obs_data_create();
		if (scenesDock)
			obs_data_set_string(obj, "main_scene_tree", scenesDock->Model().toUtf8().constData());
		if (favoritesDock) {
			obs_data_array_t *favorites = obs_data_array_create();
			for (const QString &uuid : favoritesDock->Favorites()) {
				obs_data_t *item = obs_data_create();
				obs_data_set_string(item, "uuid", uuid.toUtf8().constData());
				obs_data_array_push_back(favorites, item);
				obs_data_release(item);
			}
			obs_data_set_array(obj, "favorites", favorites);
			obs_data_array_release(favorites);
		}
		obs_data_set_obj(save_data, SaveKey, obj);
		obs_data_release(obj);
		return;
	}

	obs_data_t *obj = obs_data_get_obj(save_data, SaveKey);
	/* Scene collections from before the docks moved out of DragonCast */
	if (!obj)
		obj = obs_data_get_obj(save_data, "dragoncast");
	if (!obj)
		obj = obs_data_get_obj(save_data, "obs-multistream");
	if (scenesDock)
		scenesDock->SetModel(QString::fromUtf8(obs_data_get_string(obj, "main_scene_tree")));
	if (favoritesDock) {
		QStringList list;
		obs_data_array_t *favorites = obs_data_get_array(obj, "favorites");
		for (size_t i = 0; i < obs_data_array_count(favorites); i++) {
			obs_data_t *item = obs_data_array_item(favorites, i);
			list.append(QString::fromUtf8(obs_data_get_string(item, "uuid")));
			obs_data_release(item);
		}
		obs_data_array_release(favorites);
		favoritesDock->SetFavorites(list);
		RefreshFavorites();
	}
	obs_data_release(obj);
}

static void frontend_event(enum obs_frontend_event event, void *)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP:
		if (favoritesDock)
			favoritesDock->SetFavorites({});
		if (scenesDock)
			scenesDock->SetModel(QString());
		break;
	case OBS_FRONTEND_EVENT_SCENE_CHANGED:
		RefreshScenes();
		break;
	case OBS_FRONTEND_EVENT_SCENE_LIST_CHANGED:
	case OBS_FRONTEND_EVENT_PREVIEW_SCENE_CHANGED:
	case OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED:
	case OBS_FRONTEND_EVENT_STUDIO_MODE_DISABLED:
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		RefreshScenes();
		/* A layout bound to this collection arranges the docks (once its docks exist) */
		QTimer::singleShot(800, []() { LayoutManager::Instance()->ApplyBound(); });
		break;
	case OBS_FRONTEND_EVENT_PROFILE_CHANGED:
		/* A layout bound to this profile arranges the docks */
		QTimer::singleShot(800, []() { LayoutManager::Instance()->ApplyBound(); });
		break;
	case OBS_FRONTEND_EVENT_THEME_CHANGED:
		emit LayoutManager::Instance() -> ThemeChanged();
		break;
	case OBS_FRONTEND_EVENT_FINISHED_LOADING: {
		if (scenesDock)
			scenesDock->Refresh();
		LayoutManager *layouts = LayoutManager::Instance();
		/* OBS restored its own window state: put the layout bar back in place */
		layouts->SetBarVisible(layouts->BarVisible());
		layouts->RestoreGroups();
		/* "Live" and "Bauen" always exist; new ones start with the current arrangement */
		layouts->EnsureBuiltins();
		/* Taken over from DragonCast: OBS does not know the docks' new
		 * names yet, the active layout puts them where they were */
		if (layouts->Migrated() && layouts->ActiveLayoutIndex() >= 0)
			QTimer::singleShot(300, []() {
				LayoutManager::Instance()->Apply(LayoutManager::Instance()->ActiveLayoutIndex());
			});
		/* The arrangement OBS restored counts as the saved one */
		layouts->CaptureBaseline(1000);
		favoritesReady = true;
		UpdateFavoritesVisibility();
		RefreshFavorites();
		break;
	}
	case OBS_FRONTEND_EVENT_EXIT:
		/* Docks are hidden while OBS closes: that is no choice of the user */
		favoritesReady = false;
		LayoutManager::Instance()->RememberGroups();
		/* Remember where the layout bar was dragged to */
		LayoutManager::Instance()->Save();
		break;
	default:
		break;
	}
}

MODULE_EXPORT const char *obs_module_name(void)
{
	return obs_module_text("PluginName");
}

MODULE_EXPORT const char *obs_module_description(void)
{
	return obs_module_text("Description");
}

bool obs_module_load(void)
{
	Integration::Register();
	/* The RedDragon theme belongs to DragonDock (also when DragonCast is loaded) */
	ThemeManager::Install();
	obs_log(LOG_INFO, "plugin loaded successfully (version %s)", PLUGIN_VERSION);
	return true;
}

static void AddFavoritesMenu(SceneTree *tree)
{
	/* Favourites are chosen in the Bauen layout only */
	QObject::connect(tree, &SceneTree::ExtendSceneMenu, favoritesDock.data(), [](QMenu *menu, const QString &uuid) {
		if (!favoritesDock)
			return;
		const bool build = LayoutManager::Instance()->ActiveBuiltin() == QStringLiteral("build");
		QAction *action = menu->addAction(LayoutIcon(QStringLiteral("star")),
						  T(build ? "Favorites.Toggle" : "Favorites.OnlyInBuild"));
		action->setCheckable(true);
		action->setChecked(favoritesDock->IsFavorite(uuid));
		action->setEnabled(build);
		QObject::connect(action, &QAction::toggled, favoritesDock.data(), [uuid](bool on) {
			if (favoritesDock)
				favoritesDock->SetFavorite(uuid, on);
		});
	});
}

void obs_module_post_load(void)
{
	Integration::Detect();

	auto *mainWindow = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	if (!mainWindow) {
		obs_log(LOG_WARNING, "no main window, docks not created");
		return;
	}

	QAction *action = static_cast<QAction *>(obs_frontend_add_tools_menu_qaction(obs_module_text("Settings.Menu")));

	/* An older DragonCast still has these docks itself: no second copy */
	if (Integration::Standby()) {
		QObject::connect(action, &QAction::triggered, mainWindow, [mainWindow]() {
			QMessageBox::information(mainWindow, T("PluginName"), T("Standby.Text"));
		});
		return;
	}
	QObject::connect(action, &QAction::triggered, mainWindow, []() { SettingsDialog::Open(); });

	/* Scenes of the main canvas with folders and colours */
	scenesDock = new ScenesDock(mainWindow);
	if (!obs_frontend_add_dock_by_id(ScenesDockId, obs_module_text("ScenesDock.Title"), scenesDock)) {
		obs_log(LOG_WARNING, "could not register scenes dock");
		delete scenesDock;
	} else {
		Integration::SetDock(QString::fromLatin1(ScenesDockId), {QStringLiteral("dragondock"), true, true});
	}

	/* Favourite scenes as buttons, Live layout only */
	favoritesDock = new FavoritesDock(mainWindow);
	if (!obs_frontend_add_dock_by_id(FavoritesDockId, obs_module_text("Favorites.Title"), favoritesDock)) {
		obs_log(LOG_WARNING, "could not register favourites dock");
		delete favoritesDock;
	} else {
		/* Shown and hidden by DragonDock: no change of the user's layout */
		Integration::SetDock(QString::fromLatin1(FavoritesDockId), {QStringLiteral("dragondock"), true, false});
		if (scenesDock) {
			favoritesDock->SetColorLookup([](const QString &uuid) {
				return scenesDock ? scenesDock->Tree()->ColorOf(uuid) : QString();
			});
			SceneTree *tree = scenesDock->Tree();
			/* Colours or folders changed: buttons follow */
			QObject::connect(tree, &SceneTree::ModelChanged, favoritesDock.data(),
					 []() { RefreshFavorites(); });
			AddFavoritesMenu(tree);
		}
		QObject::connect(favoritesDock.data(), &FavoritesDock::FavoritesChanged, favoritesDock.data(),
				 []() { RefreshFavorites(); });
		/* Closed or opened by the user: remembered for the Live layout; outside
		 * of it the dock cannot be shown */
		QObject::connect(FavoritesDockWidget()->toggleViewAction(), &QAction::toggled, favoritesDock.data(),
				 [](bool on) {
					 /* Not while OBS restores, applies a layout or shuts down
					  * (closing hides every dock) */
					 auto *window = static_cast<QWidget *>(obs_frontend_get_main_window());
					 if (favoritesAdjusting || !favoritesReady ||
					     LayoutManager::Instance()->IsApplying() || !window || !window->isVisible())
						 return;
					 if (LayoutManager::Instance()->ActiveBuiltin() == QStringLiteral("live"))
						 LayoutManager::Instance()->SetFavoritesVisible(on);
					 else if (on)
						 QTimer::singleShot(0, favoritesDock.data(), UpdateFavoritesVisibility);
				 });
	}

	LayoutManager *layouts = LayoutManager::Instance();
	layouts->Init(mainWindow);
	/* Snap layouts on right-click of a dock title */
	DockSnap::Instance()->Install(mainWindow);
	QObject::connect(layouts, &LayoutManager::Applied, mainWindow, []() { UpdateFavoritesVisibility(); });
	QObject::connect(layouts, &LayoutManager::SettingsRequested, mainWindow, []() { SettingsDialog::Open(); });

	/* Other plugins (DragonCast) through the interface */
	IntegrationHub *hub = IntegrationHub::Instance();
	QObject::connect(hub, &IntegrationHub::CanvasCreated, mainWindow,
			 [mainWindow](const QString &uuid, const QString &name) {
				 /* A layout for the new canvas, once its dock is in place */
				 QTimer::singleShot(600, mainWindow, [uuid, name]() {
					 LayoutManager::Instance()->AddCanvasLayout(uuid, name);
				 });
			 });
	QObject::connect(hub, &IntegrationHub::CanvasesChanged, mainWindow,
			 []() { LayoutManager::Instance()->SyncCanvasLayouts(); });
	QObject::connect(hub, &IntegrationHub::CanvasRemoved, mainWindow,
			 [](const QString &uuid) { LayoutManager::Instance()->RemoveCanvasLayout(uuid); });
	QObject::connect(hub, &IntegrationHub::SettingsRequested, mainWindow, [](const QString &page) {
		SettingsDialog::Open(page == QStringLiteral("design") ? SettingsDialog::DesignPage
								      : SettingsDialog::LayoutsPage);
	});

	obs_frontend_add_event_callback(frontend_event, nullptr);
	obs_frontend_add_save_callback(save_callback, nullptr);
}

void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(frontend_event, nullptr);
	obs_frontend_remove_save_callback(save_callback, nullptr);
	obs_log(LOG_INFO, "plugin unloaded");
}
