/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#include "integration.hpp"

#include <obs-module.h>
#include <callback/calldata.h>
#include <callback/proc.h>
#include <callback/signal.h>
#include <plugin-support.h>

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>
#include <QThread>

#include <functional>

namespace {

QMutex mutex;
QHash<QString, Integration::DockInfo> docks;
QHash<QString, QString> canvasNames;
QString activeName;
QString activeBuiltin;

bool detected = false;
bool dragonCastLoaded = false;
int dragonCastClient = 0;

QString String(calldata_t *cd, const char *name)
{
	const char *value = calldata_string(cd, name);
	return QString::fromUtf8(value ? value : "");
}

/* Qt objects are only touched on the main thread */
void OnMainThread(std::function<void()> fn)
{
	QCoreApplication *app = QCoreApplication::instance();
	if (!app || QThread::currentThread() == app->thread()) {
		fn();
		return;
	}
	QMetaObject::invokeMethod(IntegrationHub::Instance(), std::move(fn), Qt::QueuedConnection);
}

void GetApi(void *, calldata_t *cd)
{
	calldata_set_int(cd, "version", Integration::ApiVersion);
	calldata_set_bool(cd, "active", !Integration::Standby());
}

void RegisterDock(void *, calldata_t *cd)
{
	const QString id = String(cd, "id");
	if (id.isEmpty())
		return;
	const QJsonObject o = QJsonDocument::fromJson(String(cd, "options").toUtf8()).object();
	Integration::DockInfo info;
	info.owner = o.value(QStringLiteral("owner")).toString();
	info.editor = o.value(QStringLiteral("editor")).toBool(true);
	info.tracked = o.value(QStringLiteral("tracked")).toBool(true);
	Integration::SetDock(id, info);
}

void UnregisterDock(void *, calldata_t *cd)
{
	const QString id = String(cd, "id");
	{
		QMutexLocker lock(&mutex);
		if (!docks.remove(id))
			return;
	}
	OnMainThread([]() { emit IntegrationHub::Instance() -> DocksChanged(); });
}

void SetCanvases(void *, calldata_t *cd)
{
	const QJsonArray list = QJsonDocument::fromJson(String(cd, "canvases").toUtf8()).array();
	QHash<QString, QString> names;
	for (const QJsonValue &v : list) {
		const QJsonObject o = v.toObject();
		const QString uuid = o.value(QStringLiteral("uuid")).toString();
		if (!uuid.isEmpty())
			names.insert(uuid, o.value(QStringLiteral("name")).toString());
	}
	{
		QMutexLocker lock(&mutex);
		canvasNames = names;
	}
	OnMainThread([]() { emit IntegrationHub::Instance() -> CanvasesChanged(); });
}

void CanvasCreated(void *, calldata_t *cd)
{
	const QString uuid = String(cd, "uuid");
	const QString name = String(cd, "name");
	if (uuid.isEmpty())
		return;
	{
		QMutexLocker lock(&mutex);
		canvasNames.insert(uuid, name);
	}
	OnMainThread([uuid, name]() { emit IntegrationHub::Instance() -> CanvasCreated(uuid, name); });
}

void CanvasRemoved(void *, calldata_t *cd)
{
	const QString uuid = String(cd, "uuid");
	if (uuid.isEmpty())
		return;
	{
		QMutexLocker lock(&mutex);
		canvasNames.remove(uuid);
	}
	OnMainThread([uuid]() { emit IntegrationHub::Instance() -> CanvasRemoved(uuid); });
}

void OpenSettings(void *, calldata_t *cd)
{
	const QString page = String(cd, "page");
	OnMainThread([page]() { emit IntegrationHub::Instance() -> SettingsRequested(page); });
}

void GetActiveLayout(void *, calldata_t *cd)
{
	QMutexLocker lock(&mutex);
	calldata_set_string(cd, "name", activeName.toUtf8().constData());
	calldata_set_string(cd, "builtin", activeBuiltin.toUtf8().constData());
}

} // namespace

IntegrationHub *IntegrationHub::Instance()
{
	static IntegrationHub *instance = new IntegrationHub();
	return instance;
}

namespace Integration {

void Register()
{
	/* Created on the main thread (module load runs there) */
	IntegrationHub::Instance();

	proc_handler_t *ph = obs_get_proc_handler();
	proc_handler_add(ph, "void dragondock_get_api(out int version, out bool active)", GetApi, nullptr);
	proc_handler_add(ph, "void dragondock_register_dock(in string id, in string options)", RegisterDock, nullptr);
	proc_handler_add(ph, "void dragondock_unregister_dock(in string id)", UnregisterDock, nullptr);
	proc_handler_add(ph, "void dragondock_set_canvases(in string canvases)", SetCanvases, nullptr);
	proc_handler_add(ph, "void dragondock_canvas_created(in string uuid, in string name)", CanvasCreated, nullptr);
	proc_handler_add(ph, "void dragondock_canvas_removed(in string uuid)", CanvasRemoved, nullptr);
	proc_handler_add(ph, "void dragondock_open_settings(in string page)", OpenSettings, nullptr);
	proc_handler_add(ph, "void dragondock_get_active_layout(out string name, out string builtin)", GetActiveLayout,
			 nullptr);

	signal_handler_add(obs_get_signal_handler(), "void dragondock_layout_applied(string name, string builtin)");
}

void Detect()
{
	detected = true;
	dragonCastLoaded = obs_get_module("dragoncast") != nullptr;
	dragonCastClient = 0;
	if (dragonCastLoaded) {
		calldata_t cd;
		calldata_init(&cd);
		if (proc_handler_call(obs_get_proc_handler(), "dragoncast_dock_client", &cd))
			dragonCastClient = (int)calldata_int(&cd, "version");
		calldata_free(&cd);
	}
	obs_log(LOG_INFO, "interface version %d; DragonCast %s%s", ApiVersion,
		dragonCastLoaded ? "loaded" : "not loaded",
		!dragonCastLoaded      ? ""
		: dragonCastClient > 0 ? " (uses DragonDock for its docks)"
				       : " with its own docks: DragonDock stays inactive");
}

bool DragonCastLoaded()
{
	if (!detected)
		return obs_get_module("dragoncast") != nullptr;
	return dragonCastLoaded;
}

int DragonCastClientVersion()
{
	return dragonCastClient;
}

bool Standby()
{
	return detected && dragonCastLoaded && dragonCastClient <= 0;
}

DockInfo Dock(const QString &objectName)
{
	QMutexLocker lock(&mutex);
	return docks.value(objectName);
}

void SetDock(const QString &objectName, const DockInfo &info)
{
	{
		QMutexLocker lock(&mutex);
		docks.insert(objectName, info);
	}
	OnMainThread([]() { emit IntegrationHub::Instance() -> DocksChanged(); });
}

QString CanvasName(const QString &uuid)
{
	QMutexLocker lock(&mutex);
	return canvasNames.value(uuid);
}

void SetActiveLayout(const QString &name, const QString &builtin)
{
	QMutexLocker lock(&mutex);
	activeName = name;
	activeBuiltin = builtin;
}

void LayoutApplied(const QString &name, const QString &builtin)
{
	SetActiveLayout(name, builtin);
	const QByteArray n = name.toUtf8();
	const QByteArray b = builtin.toUtf8();
	calldata_t cd;
	calldata_init(&cd);
	calldata_set_string(&cd, "name", n.constData());
	calldata_set_string(&cd, "builtin", b.constData());
	signal_handler_signal(obs_get_signal_handler(), "dragondock_layout_applied", &cd);
	calldata_free(&cd);
}

} // namespace Integration
