/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#pragma once

#include <QByteArray>
#include <QIcon>
#include <QStringList>
#include <QList>
#include <QObject>
#include <QString>
#include <QToolBar>

#include "plugin-file.hpp"

class QTimer;
class QMainWindow;

/* A saved arrangement of the OBS docks (QMainWindow::saveState) */
struct DockLayout {
	QString name;
	QByteArray state;
	QString icon = QStringLiteral("default");
	/* "live" or "build" for the two built-in layouts: always there, cannot be
	 * deleted or renamed, but their arrangement and icon can be changed */
	QString builtin;
	/* Shown as a button in the layout bar (always for the built-in ones) */
	bool showInBar = true;
	/* Set for the layout created together with a canvas */
	QString canvasUuid;
	/* Applied by itself when this OBS profile and/or scene collection
	 * becomes active (empty: any) */
	QString bindProfile;
	QString bindCollection;
	/* The dock layout editor's fields, JSON:
	 * {"<screen name>": {"pattern": n, "fields": ["<dock object name>", …]}} */
	QByteArray arrangement;
	/* Where the floating windows with several docks are (DockSnap::SaveGroups) */
	QByteArray groups;
};

/* The plugin's own layout icons (data/icons/lay-<id>.svg) */
QStringList LayoutIconIds();
QIcon LayoutIcon(const QString &id);

class LayoutManager : public QObject {
	Q_OBJECT

public:
	static LayoutManager *Instance();

	void Init(QMainWindow *window);
	void Load();
	void Save();

	QList<DockLayout> Layouts() const { return layouts; }
	QString Active() const { return active; }
	/* "live", "build" or empty for the active layout */
	QString ActiveBuiltin() const;
	/* True while a layout is being restored (dock visibility changes then are not the user's) */
	bool IsApplying() const { return applying; }

	/* Favourites dock: only in the Live layout, on unless the user closed it there */
	bool FavoritesVisible() const { return favoritesVisible; }
	void SetFavoritesVisible(bool visible);
	/* Set once the favourites dock was docked into the window the first time */
	bool FavoritesPlaced() const { return favoritesPlaced; }
	void SetFavoritesPlaced();

	bool Add(const QString &name);
	void Overwrite(int index);
	bool Rename(int index, const QString &name);
	void SetIcon(int index, const QString &icon);
	void SetShowInBar(int index, bool show);

	/* Layout that belongs to a canvas: created with it, renamed and removed with it */
	void AddCanvasLayout(const QString &uuid, const QString &canvasName);
	void SyncCanvasLayouts();
	void RemoveCanvasLayout(const QString &uuid);
	void Remove(int index);
	void Move(int index, int delta);
	bool Apply(int index);
	/* Like Apply, but first asks what to do if the docks were changed since
	 * the active layout was applied or saved. False if the user went back. */
	bool RequestApply(int index, QWidget *parent);
	bool IsDirty() const;
	/* Remembers the current arrangement as "saved" (after it has settled) */
	void CaptureBaseline(int delayMs = 400);
	/* Floating windows with several docks: kept over a restart of OBS */
	void RememberGroups();
	void RestoreGroups();
	/* Creates missing built-in layouts from the current arrangement */
	void EnsureBuiltins();
	bool NameExists(const QString &name) const;
	/* The layouts were taken over from DragonCast at this start */
	bool Migrated() const { return migrated; }
	void SetMigrated() { migrated = true; }

	int ActiveLayoutIndex() const { return ActiveIndex(); }
	void SetBinding(int index, const QString &profile, const QString &collection);
	void SetArrangement(int index, const QByteArray &json);
	/* After a profile or scene collection switch: the layout bound to them */
	void ApplyBound();
	/* Puts the docks of a layout's arrangement exactly into their fields */
	void PlaceArrangement(int index);

	bool BarVisible() const { return barVisible; }
	/* Where the bar is (Qt::ToolBarArea); it can also be dragged by its grip */
	Qt::ToolBarArea BarArea();
	void SetBarVisible(bool visible);
	void SetBarArea(Qt::ToolBarArea area);

signals:
	void Changed();
	void SettingsRequested();
	/* Another OBS theme, maybe light instead of dark */
	void ThemeChanged();
	/* A layout was restored (after restoreState) */
	void Applied();

private:
	LayoutManager() = default;
	void PlaceBar();
	/* The docks as they are now, into a layout */
	void Capture(DockLayout &layout) const;
	void TrimArrangement(DockLayout &layout) const;
	/* Restores the docks as they are. Qt shows the tabs of a floating group
	 * on top when it was made with the mouse, but at the bottom, like all
	 * others in OBS, once it was restored. */
	void Refresh();
	void SyncArea();
	QString Fingerprint() const;
	int ActiveIndex() const;

	QMainWindow *window = nullptr;
	QToolBar *bar = nullptr;
	QList<DockLayout> layouts;
	QString active;
	QByteArray lastGroups;
	QString baseline;
	bool barVisible = true;
	bool favoritesVisible = true;
	bool favoritesPlaced = false;
	bool applying = false;
	QTimer *refreshTimer = nullptr;
	bool migrated = false;
	Qt::ToolBarArea barArea = Qt::TopToolBarArea;
};

/* The bar with one button per layout */
class LayoutBar : public QToolBar {
	Q_OBJECT

public:
	explicit LayoutBar(QWidget *parent = nullptr);

private:
	void Rebuild();
	void ApplyStyle();
};
