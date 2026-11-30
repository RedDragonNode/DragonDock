/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#pragma once

#include <QHash>
#include <QObject>
#include <QString>

/* The optional interface for other plugins (DragonCast first), through the
 * global proc handler and signal handler of libobs: no link-time
 * dependency in either direction. Described in docs/integration.md. */
namespace Integration {

/* Raised when a proc is changed incompatibly; additions keep the number */
constexpr int ApiVersion = 1;

/* A dock as another plugin (or DragonDock itself) describes it */
struct DockInfo {
	QString owner;
	/* Offered in the dock layout editor */
	bool editor = true;
	/* Part of a layout's "changed since saved" check (off for docks the
	 * plugin shows and hides by itself) */
	bool tracked = true;
};

/* At obs_module_load: the procs and signals exist before any post_load */
void Register();
/* At obs_module_post_load, when every module is loaded */
void Detect();

bool DragonCastLoaded();
/* The version DragonCast reports as a client of this interface; 0 if it
 * is not loaded or is a version that still has its own docks */
int DragonCastClientVersion();
/* DragonCast is loaded and still brings its own scenes, favourites and
 * layout docks: DragonDock then stays out of the way */
bool Standby();

DockInfo Dock(const QString &objectName);
void SetDock(const QString &objectName, const DockInfo &info);

/* Name of a canvas that a plugin reported (empty if unknown) */
QString CanvasName(const QString &uuid);

/* Tells other plugins (signal "dragondock_layout_applied") */
void LayoutApplied(const QString &name, const QString &builtin);
/* Kept for the "dragondock_get_active_layout" proc */
void SetActiveLayout(const QString &name, const QString &builtin);

} // namespace Integration

/* Calls of other plugins, delivered on the Qt main thread */
class IntegrationHub : public QObject {
	Q_OBJECT

public:
	static IntegrationHub *Instance();

signals:
	void CanvasCreated(const QString &uuid, const QString &name);
	void CanvasRemoved(const QString &uuid);
	/* The list of canvases (names) changed */
	void CanvasesChanged();
	void DocksChanged();
	/* "layouts", "design" or empty */
	void SettingsRequested(const QString &page);

private:
	IntegrationHub() = default;
};
