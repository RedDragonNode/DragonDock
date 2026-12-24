/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#include "layout-manager.hpp"
#include "dock-snap.hpp"
#include "dock-layout-editor.hpp"
#include "integration.hpp"

#include <obs-module.h>
#include <obs-frontend-api.h>

#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScreen>
#include <plugin-support.h>
#include <util/platform.h>

#include <QAction>
#include <QDockWidget>
#include <QPushButton>
#include <QTimer>
#include <QMetaObject>
#include <QFrame>
#include <QBoxLayout>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QActionGroup>
#include <QInputDialog>
#include <QLabel>
#include <QMainWindow>
#include <QMessageBox>
#include <QToolButton>

#include <algorithm>

static QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

static QString ConfigFile()
{
	char *path = obs_module_config_path("layouts.json");
	const QString result = QString::fromUtf8(path ? path : "");
	bfree(path);
	return result;
}

/* The docks and the bar DragonCast had before they moved to DragonDock.
 * The new names have the same length, so the saved window states (where Qt
 * keeps the object names as UTF-16 text with a length) stay valid. */
static const char *const MovedNames[][2] = {
	{"dragoncast-scenes", "dragondock-scenes"},
	{"dragoncast-favorites", "dragondock-favorites"},
	{"dragoncastLayoutBar", "dragondockLayoutBar"},
};

static QByteArray Utf16BE(const char *text)
{
	QByteArray out;
	for (const char *c = text; *c; c++) {
		out.append('\0');
		out.append(*c);
	}
	return out;
}

static QByteArray RenameMoved(QByteArray data, bool utf16)
{
	for (const auto &names : MovedNames)
		data.replace(utf16 ? Utf16BE(names[0]) : QByteArray(names[0]),
			     utf16 ? Utf16BE(names[1]) : QByteArray(names[1]));
	return data;
}

/* First start: take over the layouts (and own splits) that were made in
 * DragonCast, with the docks under their new names */
static void MigrateFromDragonCast()
{
	const QString own = ConfigFile();
	if (own.isEmpty() || QFile::exists(own))
		return;
	const QString oldDir = QDir::cleanPath(QFileInfo(own).absolutePath() + QStringLiteral("/../dragoncast"));
	const QString oldLayouts = QDir(oldDir).filePath(QStringLiteral("layouts.json"));
	if (!QFile::exists(oldLayouts))
		return;

	obs_data_t *root = obs_data_create_from_json_file_safe(oldLayouts.toUtf8().constData(), "bak");
	if (!root)
		return;
	obs_data_array_t *array = obs_data_get_array(root, "layouts");
	for (size_t i = 0; i < obs_data_array_count(array); i++) {
		obs_data_t *item = obs_data_array_item(array, i);
		const QByteArray state = RenameMoved(QByteArray::fromBase64(obs_data_get_string(item, "state")), true);
		obs_data_set_string(item, "state", state.toBase64().constData());
		const QByteArray arrangement = RenameMoved(QByteArray(obs_data_get_string(item, "arrangement")), false);
		obs_data_set_string(item, "arrangement", arrangement.constData());
		obs_data_release(item);
	}
	obs_data_array_release(array);

	QDir().mkpath(QFileInfo(own).absolutePath());
	if (obs_data_save_json_safe(root, own.toUtf8().constData(), "tmp", "bak"))
		obs_log(LOG_INFO, "took over the layouts of DragonCast");
	obs_data_release(root);

	const QString oldPatterns = QDir(oldDir).filePath(QStringLiteral("dock-patterns.json"));
	const QString newPatterns = QFileInfo(own).absoluteDir().filePath(QStringLiteral("dock-patterns.json"));
	if (QFile::exists(oldPatterns) && !QFile::exists(newPatterns))
		QFile::copy(oldPatterns, newPatterns);
	LayoutManager::Instance()->SetMigrated();
}

QStringList LayoutIconIds()
{
	return {QStringLiteral("default"), QStringLiteral("live"),   QStringLiteral("build"), QStringLiteral("chat"),
		QStringLiteral("game"),    QStringLiteral("camera"), QStringLiteral("music"), QStringLiteral("star"),
		QStringLiteral("moon"),    QStringLiteral("canvas")};
}

QIcon LayoutIcon(const QString &id)
{
	const QByteArray file = QStringLiteral("icons/lay-%1.svg").arg(id).toUtf8();
	QIcon icon = PluginIcon(file.constData());
	return icon.isNull() ? PluginIcon("icons/lay-default.svg") : icon;
}

LayoutManager *LayoutManager::Instance()
{
	static LayoutManager *instance = new LayoutManager();
	return instance;
}

void LayoutManager::Init(QMainWindow *mainWindow)
{
	window = mainWindow;
	Load();

	bar = new LayoutBar(window);
	PlaceBar();
	/* Once Qt has put the dropped dock in its place, and only once per drop:
	 * the floating docks flash up briefly */
	refreshTimer = new QTimer(this);
	refreshTimer->setSingleShot(true);
	refreshTimer->setInterval(250);
	connect(refreshTimer, &QTimer::timeout, this, &LayoutManager::Refresh);
	connect(DockSnap::Instance(), &DockSnap::RenewNeeded, refreshTimer, qOverload<>(&QTimer::start));
}

void LayoutManager::PlaceBar()
{
	if (!window || !bar)
		return;
	/* addToolBar also moves an existing bar to another area */
	if (window->toolBarArea(bar) != barArea)
		window->addToolBar(barArea, bar);
	bar->setVisible(barVisible);
}

void LayoutManager::Load()
{
	MigrateFromDragonCast();
	layouts.clear();
	obs_data_t *root = obs_data_create_from_json_file_safe(ConfigFile().toUtf8().constData(), "bak");
	if (!root)
		return;

	obs_data_set_default_bool(root, "bar_visible", true);
	barVisible = obs_data_get_bool(root, "bar_visible");
	obs_data_set_default_bool(root, "favorites_visible", true);
	favoritesVisible = obs_data_get_bool(root, "favorites_visible");
	favoritesPlaced = obs_data_get_bool(root, "favorites_placed");
	obs_data_set_default_int(root, "bar_area",
				 obs_data_get_bool(root, "bar_bottom") ? Qt::BottomToolBarArea : Qt::TopToolBarArea);
	switch ((int)obs_data_get_int(root, "bar_area")) {
	case Qt::BottomToolBarArea:
		barArea = Qt::BottomToolBarArea;
		break;
	case Qt::LeftToolBarArea:
		barArea = Qt::LeftToolBarArea;
		break;
	case Qt::RightToolBarArea:
		barArea = Qt::RightToolBarArea;
		break;
	default:
		barArea = Qt::TopToolBarArea;
		break;
	}
	active = QString::fromUtf8(obs_data_get_string(root, "active"));
	lastGroups = QByteArray(obs_data_get_string(root, "groups"));

	obs_data_array_t *array = obs_data_get_array(root, "layouts");
	const size_t count = obs_data_array_count(array);
	for (size_t i = 0; i < count; i++) {
		obs_data_t *item = obs_data_array_item(array, i);
		DockLayout layout;
		layout.name = QString::fromUtf8(obs_data_get_string(item, "name"));
		layout.state = QByteArray::fromBase64(obs_data_get_string(item, "state"));
		layout.builtin = QString::fromUtf8(obs_data_get_string(item, "builtin"));
		obs_data_set_default_bool(item, "show_in_bar", true);
		layout.showInBar = obs_data_get_bool(item, "show_in_bar");
		layout.canvasUuid = QString::fromUtf8(obs_data_get_string(item, "canvas"));
		layout.bindProfile = QString::fromUtf8(obs_data_get_string(item, "bind_profile"));
		layout.bindCollection = QString::fromUtf8(obs_data_get_string(item, "bind_collection"));
		layout.arrangement = QByteArray(obs_data_get_string(item, "arrangement"));
		layout.groups = QByteArray(obs_data_get_string(item, "groups"));
		const QString icon = QString::fromUtf8(obs_data_get_string(item, "icon"));
		if (LayoutIconIds().contains(icon))
			layout.icon = icon;
		/* The built-in layouts always keep their own icon */
		if (layout.builtin == QStringLiteral("live") || layout.builtin == QStringLiteral("build"))
			layout.icon = layout.builtin;
		if (!layout.builtin.isEmpty())
			layout.showInBar = true;
		if (layout.builtin == QStringLiteral("live") || layout.builtin == QStringLiteral("build")) {
			/* Names of the built-in layouts follow the OBS language */
			const bool wasActive = active == layout.name;
			layout.name = layout.builtin == QStringLiteral("live") ? T("Layouts.Live") : T("Layouts.Build");
			if (wasActive)
				active = layout.name;
		} else {
			layout.builtin.clear();
		}
		if (!layout.name.isEmpty() && !layout.state.isEmpty())
			layouts.append(layout);
		obs_data_release(item);
	}
	obs_data_array_release(array);
	obs_data_release(root);
}

void LayoutManager::SyncArea()
{
	if (!window || !bar)
		return;
	const Qt::ToolBarArea area = window->toolBarArea(bar);
	if (area != Qt::NoToolBarArea)
		barArea = area;
}

Qt::ToolBarArea LayoutManager::BarArea()
{
	SyncArea();
	return barArea;
}

void LayoutManager::Save()
{
	SyncArea();
	Integration::SetActiveLayout(active, ActiveBuiltin());

	char *dir = obs_module_config_path("");
	if (dir) {
		os_mkdirs(dir);
		bfree(dir);
	}

	obs_data_t *root = obs_data_create();
	obs_data_set_bool(root, "bar_visible", barVisible);
	obs_data_set_bool(root, "favorites_visible", favoritesVisible);
	obs_data_set_bool(root, "favorites_placed", favoritesPlaced);
	obs_data_set_int(root, "bar_area", (int)barArea);
	obs_data_set_string(root, "active", active.toUtf8().constData());
	obs_data_set_string(root, "groups", lastGroups.constData());

	obs_data_array_t *array = obs_data_array_create();
	for (const DockLayout &layout : layouts) {
		obs_data_t *item = obs_data_create();
		obs_data_set_string(item, "name", layout.name.toUtf8().constData());
		obs_data_set_string(item, "state", layout.state.toBase64().constData());
		obs_data_set_string(item, "icon", layout.icon.toUtf8().constData());
		obs_data_set_string(item, "builtin", layout.builtin.toUtf8().constData());
		obs_data_set_bool(item, "show_in_bar", layout.showInBar);
		obs_data_set_string(item, "canvas", layout.canvasUuid.toUtf8().constData());
		obs_data_set_string(item, "bind_profile", layout.bindProfile.toUtf8().constData());
		obs_data_set_string(item, "bind_collection", layout.bindCollection.toUtf8().constData());
		obs_data_set_string(item, "arrangement", layout.arrangement.constData());
		obs_data_set_string(item, "groups", layout.groups.constData());
		obs_data_array_push_back(array, item);
		obs_data_release(item);
	}
	obs_data_set_array(root, "layouts", array);
	obs_data_array_release(array);

	if (!obs_data_save_json_safe(root, ConfigFile().toUtf8().constData(), "tmp", "bak"))
		obs_log(LOG_WARNING, "could not save layouts");
	obs_data_release(root);
}

void LayoutManager::Capture(DockLayout &layout) const
{
	layout.state = DockSnap::Instance()->SaveState();
	layout.groups = DockSnap::Instance()->SaveGroups();
	TrimArrangement(layout);
}

static QScreen *ScreenByName(const QString &name)
{
	for (QScreen *screen : QGuiApplication::screens())
		if (screen->name() == name)
			return screen;
	return nullptr;
}

/* Docks the user has moved out of their field of the editor, or closed, before
 * saving: the field would put them back when the layout is applied */
void LayoutManager::TrimArrangement(DockLayout &layout) const
{
	if (!window || layout.arrangement.isEmpty())
		return;
	QJsonObject root = QJsonDocument::fromJson(layout.arrangement).object();
	for (const QString &key : root.keys()) {
		const QScreen *screen = ScreenByName(key);
		if (!screen)
			continue;
		QJsonObject monitor = root.value(key).toObject();
		const QList<QRectF> rects = DockArrangementFields(monitor);
		QList<DockField> fields = DockArrangementDocks(monitor);
		for (int f = 0; f < fields.size() && f < rects.size(); f++) {
			QStringList gone;
			const QWidget *shared = nullptr;
			for (const QString &name : std::as_const(fields[f].docks)) {
				const auto *dock = window->findChild<QDockWidget *>(name);
				/* Not there right now, or shown and hidden by its plugin */
				if (!dock || !Integration::Dock(name).tracked)
					continue;
				const QWidget *group = FloatingGroup(dock);
				const QWidget *own = group ? group : dock;
				if (!dock->toggleViewAction()->isChecked() || !own->isWindow() ||
				    !InDockField(own->geometry(), screen, rects[f]) || (shared && own != shared))
					gone << name;
				else
					shared = own;
			}
			fields[f].Remove(gone);
		}
		monitor.insert(QStringLiteral("fields"), DockArrangementJson(fields));
		root.insert(key, monitor);
	}
	layout.arrangement = QJsonDocument(root).toJson(QJsonDocument::Compact);
}

void LayoutManager::Refresh()
{
	if (!window || applying)
		return;
	/* Not in the middle of the next drag */
	if (QGuiApplication::mouseButtons() != Qt::NoButton) {
		refreshTimer->start();
		return;
	}
	applying = true;
	DockSnap::Instance()->Renew();
	applying = false;
}

void LayoutManager::RememberGroups()
{
	lastGroups = DockSnap::Instance()->SaveGroups();
}

void LayoutManager::RestoreGroups()
{
	applying = true;
	DockSnap::Instance()->RestoreStartup();
	DockSnap::Instance()->RestoreGroups(lastGroups);
	applying = false;
}

bool LayoutManager::NameExists(const QString &name) const
{
	for (const DockLayout &layout : layouts)
		if (layout.name.compare(name, Qt::CaseInsensitive) == 0)
			return true;
	return false;
}

bool LayoutManager::Add(const QString &name)
{
	if (!window || name.trimmed().isEmpty() || NameExists(name.trimmed()))
		return false;
	DockLayout layout;
	layout.name = name.trimmed();
	Capture(layout);
	layouts.append(layout);
	active = name.trimmed();
	CaptureBaseline(0);
	Save();
	emit Changed();
	return true;
}

void LayoutManager::Overwrite(int index)
{
	if (!window || index < 0 || index >= layouts.size())
		return;
	Capture(layouts[index]);
	active = layouts[index].name;
	CaptureBaseline(0);
	Save();
	emit Changed();
}

void LayoutManager::EnsureBuiltins()
{
	if (!window)
		return;
	bool changed = false;
	const struct {
		const char *id;
		const char *nameKey;
		int position;
	} builtins[] = {{"live", "Layouts.Live", 0}, {"build", "Layouts.Build", 1}};
	for (const auto &b : builtins) {
		bool found = false;
		for (const DockLayout &layout : layouts)
			found = found || layout.builtin == QString::fromLatin1(b.id);
		if (found)
			continue;

		DockLayout layout;
		layout.builtin = QString::fromLatin1(b.id);
		layout.name = T(b.nameKey);
		layout.icon = layout.builtin;
		Capture(layout);
		/* A user layout with the same name becomes the built-in one's arrangement */
		for (int i = 0; i < layouts.size(); i++) {
			if (layouts[i].name.compare(layout.name, Qt::CaseInsensitive) == 0) {
				layout.state = layouts[i].state;
				layouts.removeAt(i);
				break;
			}
		}
		layouts.insert(std::min(b.position, (int)layouts.size()), layout);
		changed = true;
	}
	if (changed) {
		Save();
		emit Changed();
	}
}

bool LayoutManager::Rename(int index, const QString &name)
{
	if (index < 0 || index >= layouts.size() || name.trimmed().isEmpty() || !layouts[index].builtin.isEmpty())
		return false;
	const QString newName = name.trimmed();
	if (newName.compare(layouts[index].name, Qt::CaseInsensitive) != 0 && NameExists(newName))
		return false;
	if (active == layouts[index].name)
		active = newName;
	layouts[index].name = newName;
	Save();
	emit Changed();
	return true;
}

void LayoutManager::SetIcon(int index, const QString &icon)
{
	if (index < 0 || index >= layouts.size() || !LayoutIconIds().contains(icon) ||
	    !layouts[index].builtin.isEmpty())
		return;
	layouts[index].icon = icon;
	Save();
	emit Changed();
}

void LayoutManager::SetShowInBar(int index, bool show)
{
	if (index < 0 || index >= layouts.size() || !layouts[index].builtin.isEmpty() ||
	    layouts[index].showInBar == show)
		return;
	layouts[index].showInBar = show;
	Save();
	emit Changed();
}

void LayoutManager::AddCanvasLayout(const QString &uuid, const QString &canvasName)
{
	if (!window || uuid.isEmpty())
		return;
	for (const DockLayout &layout : layouts)
		if (layout.canvasUuid == uuid)
			return;

	QString name = canvasName.trimmed().isEmpty() ? T("Canvas.Field") : canvasName.trimmed();
	const QString base = name;
	for (int i = 2; NameExists(name); i++)
		name = QStringLiteral("%1 %2").arg(base).arg(i);

	DockLayout layout;
	layout.name = name;
	layout.icon = QStringLiteral("canvas");
	layout.canvasUuid = uuid;
	/* The current arrangement, which already shows the new canvas dock */
	Capture(layout);
	layouts.append(layout);
	Save();
	emit Changed();
}

void LayoutManager::SyncCanvasLayouts()
{
	/* Follow canvas renames (only canvases of the current collection are known) */
	bool changed = false;
	for (DockLayout &layout : layouts) {
		if (layout.canvasUuid.isEmpty())
			continue;
		const QString canvasName = Integration::CanvasName(layout.canvasUuid).trimmed();
		if (canvasName.isEmpty() || canvasName == layout.name || NameExists(canvasName))
			continue;
		if (active == layout.name)
			active = canvasName;
		layout.name = canvasName;
		changed = true;
	}
	if (changed) {
		Save();
		emit Changed();
	}
}

void LayoutManager::RemoveCanvasLayout(const QString &uuid)
{
	for (int i = 0; i < layouts.size(); i++) {
		if (layouts[i].canvasUuid == uuid) {
			if (active == layouts[i].name)
				active.clear();
			layouts.removeAt(i);
			Save();
			emit Changed();
			return;
		}
	}
}

void LayoutManager::Remove(int index)
{
	if (index < 0 || index >= layouts.size() || !layouts[index].builtin.isEmpty())
		return;
	if (active == layouts[index].name)
		active.clear();
	layouts.removeAt(index);
	Save();
	emit Changed();
}

void LayoutManager::Move(int index, int delta)
{
	const int to = index + delta;
	if (index < 0 || index >= layouts.size() || to < 0 || to >= layouts.size())
		return;
	layouts.move(index, to);
	Save();
	emit Changed();
}

/* What a layout is about: which docks are shown, where and how big, without
 * the layout bar itself (it can be dragged around freely) */
QString LayoutManager::Fingerprint() const
{
	if (!window)
		return QString();
	QStringList parts;
	const QList<QDockWidget *> docks = AllDocks(window);
	for (const QDockWidget *dock : docks) {
		/* Docks a plugin shows and hides by itself (like the favourites
		 * dock, Live only) are no change of the user's */
		if (dock->objectName().isEmpty() || !Integration::Dock(dock->objectName()).tracked)
			continue;
		if (!dock->isVisible()) {
			parts << dock->objectName() + QStringLiteral(":hidden");
			continue;
		}
		/* Floating as tabs of one window: which docks share it, and where that
		 * window is. The tab in front does not matter. */
		if (const QWidget *group = FloatingGroup(dock)) {
			QStringList names;
			for (const QDockWidget *member :
			     group->findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly))
				if (member->toggleViewAction()->isChecked())
					names << member->objectName();
			names.sort();
			const QRect w = group->geometry();
			parts << QStringLiteral("%1:tabs[%2]:%3,%4,%5x%6")
					 .arg(dock->objectName(), names.join(QChar('+')))
					 .arg(w.x())
					 .arg(w.y())
					 .arg(w.width())
					 .arg(w.height());
			continue;
		}
		const QRect g = dock->geometry();
		parts << QStringLiteral("%1:%2:%3:%4,%5,%6x%7")
				 .arg(dock->objectName())
				 .arg(dock->isFloating() ? QStringLiteral("float")
							 : QString::number(window->dockWidgetArea(
								   const_cast<QDockWidget *>(dock))))
				 .arg(dock->isFloating() ? 1 : 0)
				 .arg(g.x())
				 .arg(g.y())
				 .arg(g.width())
				 .arg(g.height());
	}
	parts.sort();
	return parts.join(QChar('|'));
}

int LayoutManager::ActiveIndex() const
{
	for (int i = 0; i < layouts.size(); i++)
		if (layouts[i].name == active)
			return i;
	return -1;
}

void LayoutManager::SetBinding(int index, const QString &profile, const QString &collection)
{
	if (index < 0 || index >= layouts.size())
		return;
	layouts[index].bindProfile = profile;
	layouts[index].bindCollection = collection;
	Save();
	emit Changed();
}

void LayoutManager::SetArrangement(int index, const QByteArray &json)
{
	if (index < 0 || index >= layouts.size())
		return;
	layouts[index].arrangement = json;
	Save();
}

static QString CurrentFrontendName(char *(*get)(void))
{
	char *name = get();
	const QString result = QString::fromUtf8(name ? name : "");
	bfree(name);
	return result;
}

void LayoutManager::ApplyBound()
{
	const QString profile = CurrentFrontendName(obs_frontend_get_current_profile);
	const QString collection = CurrentFrontendName(obs_frontend_get_current_scene_collection);
	/* The most specific binding wins: profile and collection over one of them */
	int best = -1, bestScore = 0;
	for (int i = 0; i < layouts.size(); i++) {
		const DockLayout &l = layouts[i];
		if (l.bindProfile.isEmpty() && l.bindCollection.isEmpty())
			continue;
		if (!l.bindProfile.isEmpty() && l.bindProfile != profile)
			continue;
		if (!l.bindCollection.isEmpty() && l.bindCollection != collection)
			continue;
		const int score = (l.bindProfile.isEmpty() ? 0 : 1) + (l.bindCollection.isEmpty() ? 0 : 1);
		if (score > bestScore) {
			best = i;
			bestScore = score;
		}
	}
	if (best >= 0 && best != ActiveIndex())
		Apply(best);
}

void LayoutManager::PlaceArrangement(int index)
{
	if (!window || index < 0 || index >= layouts.size() || layouts[index].arrangement.isEmpty())
		return;
	const QJsonObject root = QJsonDocument::fromJson(layouts[index].arrangement).object();
	for (auto it = root.begin(); it != root.end(); ++it) {
		QScreen *screen = ScreenByName(it.key());
		if (!screen)
			continue;
		const QJsonObject monitor = it.value().toObject();
		const QList<QRectF> rects = DockArrangementFields(monitor);
		const QList<DockField> fields = DockArrangementDocks(monitor);
		for (int f = 0; f < rects.size() && f < fields.size(); f++) {
			QList<QDockWidget *> docks;
			for (const QString &name : fields[f].docks)
				if (auto *dock = window->findChild<QDockWidget *>(name))
					docks << dock;
			if (docks.isEmpty())
				continue;
			/* Dragged onto docks elsewhere by hand: they stay together there */
			const QWidget *group = FloatingGroup(docks.first());
			if (group && !InDockField(group->geometry(), screen, rects[f]) &&
			    std::all_of(docks.begin(), docks.end(),
					[group](const QDockWidget *dock) { return FloatingGroup(dock) == group; }))
				continue;
			DockSnap::Instance()->PlaceTabs(docks, window->findChild<QDockWidget *>(fields[f].front),
							screen, rects[f], true);
		}
	}
}

void LayoutManager::CaptureBaseline(int delayMs)
{
	if (delayMs <= 0) {
		baseline = Fingerprint();
		return;
	}
	QTimer::singleShot(delayMs, this, [this]() { baseline = Fingerprint(); });
}

bool LayoutManager::IsDirty() const
{
	return ActiveIndex() >= 0 && !baseline.isEmpty() && Fingerprint() != baseline;
}

bool LayoutManager::RequestApply(int index, QWidget *parent)
{
	if (index < 0 || index >= layouts.size())
		return false;

	const int current = ActiveIndex();
	if (current >= 0 && IsDirty()) {
		const QString name = layouts[current].name;
		QMessageBox box(parent ? parent : window);
		box.setIcon(QMessageBox::Warning);
		box.setWindowTitle(T("Layouts.UnsavedTitle"));
		box.setText(T("Layouts.UnsavedText").arg(name));
		box.setInformativeText(index == current ? T("Layouts.UnsavedInfoSame").arg(name)
							: T("Layouts.UnsavedInfo").arg(name, layouts[index].name));
		/* Larger text than a normal OBS message */
		box.setStyleSheet(
			QStringLiteral("QLabel { font-size: 13pt; }"
				       "QPushButton { font-size: 12pt; padding: 6px 18px; min-width: 90px; }"));
		QPushButton *save = box.addButton(T("Layouts.UnsavedSave"), QMessageBox::AcceptRole);
		/* Only tried something out: switch without keeping the changes */
		QPushButton *discard =
			box.addButton(index == current ? T("Layouts.UnsavedDiscardSame") : T("Layouts.UnsavedDiscard"),
				      QMessageBox::DestructiveRole);
		QPushButton *back = box.addButton(T("Layouts.UnsavedBack"), QMessageBox::RejectRole);
		/* The larger font of the style sheet is not in the size hint yet:
		 * make every button wide enough for its text */
		QFont buttonFont = box.font();
		buttonFont.setPointSizeF(12);
		const QFontMetrics metrics(buttonFont);
		for (QPushButton *button : {save, discard, back})
			button->setMinimumWidth(metrics.horizontalAdvance(button->text()) + 2 * 18 + 16);
		box.setDefaultButton(save);
		box.setEscapeButton(back);
		box.exec();

		if (box.clickedButton() == save) {
			Capture(layouts[current]);
			Save();
		} else if (box.clickedButton() == discard) {
			/* nothing saved: the target layout is simply applied */
		} else {
			/* Back: stay on the current layout (and reset the checked button) */
			emit Changed();
			return false;
		}
	}
	return Apply(index);
}

bool LayoutManager::Apply(int index)
{
	if (!window || index < 0 || index >= layouts.size())
		return false;
	SyncArea();
	applying = true;
	const bool ok = DockSnap::Instance()->Restore(layouts[index].state);
	DockSnap::Instance()->RestoreGroups(layouts[index].groups);
	/* The layout may have been saved with the bar elsewhere */
	PlaceBar();
	if (ok)
		active = layouts[index].name;
	/* Monitors may differ in scaling: the editor's fields exactly */
	PlaceArrangement(index);
	emit Applied();
	Integration::LayoutApplied(active, layouts[index].builtin);
	applying = false;
	CaptureBaseline();
	Save();
	emit Changed();
	return ok;
}

QString LayoutManager::ActiveBuiltin() const
{
	const int index = ActiveIndex();
	return index >= 0 ? layouts[index].builtin : QString();
}

void LayoutManager::SetFavoritesVisible(bool visible)
{
	if (favoritesVisible == visible)
		return;
	favoritesVisible = visible;
	Save();
}

void LayoutManager::SetFavoritesPlaced()
{
	if (favoritesPlaced)
		return;
	favoritesPlaced = true;
	Save();
}

void LayoutManager::SetBarVisible(bool visible)
{
	barVisible = visible;
	PlaceBar();
	Save();
	emit Changed();
}

void LayoutManager::SetBarArea(Qt::ToolBarArea area)
{
	barArea = area;
	PlaceBar();
	Save();
	emit Changed();
}

/* ------------------------------------------------------------------------- */

LayoutBar::LayoutBar(QWidget *parent) : QToolBar(parent)
{
	setObjectName(QStringLiteral("dragondockLayoutBar"));
	setWindowTitle(T("Layouts.BarTitle"));
	/* Can be dragged by its grip to any side of the OBS window, but not out of it */
	setMovable(true);
	setFloatable(false);
	setAllowedAreas(Qt::AllToolBarAreas);
	setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	setIconSize(QSize(20, 20));
	/* The bar is switched on and off in the DragonDock settings */
	toggleViewAction()->setVisible(false);
	setContextMenuPolicy(Qt::PreventContextMenu);

	ApplyStyle();

	/* Remember where the user dragged the bar, and lay the buttons out anew */
	connect(this, &QToolBar::orientationChanged, this, [this]() {
		LayoutManager::Instance()->Save();
		QMetaObject::invokeMethod(this, &LayoutBar::Rebuild, Qt::QueuedConnection);
	});

	/* Queued: a button of this bar may be what triggered the change */
	connect(LayoutManager::Instance(), &LayoutManager::Changed, this, &LayoutBar::Rebuild, Qt::QueuedConnection);
	connect(LayoutManager::Instance(), &LayoutManager::ThemeChanged, this, &LayoutBar::ApplyStyle);
	Rebuild();
}

void LayoutBar::ApplyStyle()
{
	/* A style sheet needs files: PluginIcon cannot colour these for it */
	const bool dark = obs_frontend_is_theme_dark();
	auto path = [](const char *file) {
		return PluginFilePath(file).replace(QChar('\\'), QChar('/'));
	};
	/* Own grip (the dots) and button sizes, independent of the OBS theme.
	 * The air around the buttons comes from the layout in Rebuild(). */
	setStyleSheet(
		QStringLiteral("QToolBar#dragondockLayoutBar { padding: 0px; spacing: 0px; }"
			       "QToolBar#dragondockLayoutBar::handle:horizontal { image: url(%1); width: 14px;"
			       " margin-left: 4px; }"
			       "QToolBar#dragondockLayoutBar::handle:vertical { image: url(%2); height: 14px;"
			       " margin-top: 4px; }"
			       "QToolBar#dragondockLayoutBar QToolButton { margin: 0px; padding: 6px 14px 6px 10px;"
			       " min-height: 24px; }"
			       "QToolBar#dragondockLayoutBar QToolButton[iconOnly=\"true\"] { padding: 6px; }")
			.arg(path(dark ? "icons/grip.svg" : "icons/grip-light.svg"),
			     path(dark ? "icons/grip-vertical.svg" : "icons/grip-vertical-light.svg")));
}

void LayoutBar::Rebuild()
{
	clear();

	/* All buttons sit in one box with the same air on every side and
	 * between them, so they never touch the edges of the bar */
	const bool horizontal = orientation() == Qt::Horizontal;
	auto *box = new QWidget(this);
	box->setObjectName(QStringLiteral("dragondockLayoutBox"));
	box->setAttribute(Qt::WA_TranslucentBackground);
	auto *boxLayout = new QBoxLayout(horizontal ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom, box);
	const int air = 8;
	boxLayout->setContentsMargins(air, air, air, air);
	boxLayout->setSpacing(air);

	auto makeButton = [this, box, boxLayout](const QIcon &icon, const QString &text) {
		auto *button = new QToolButton(box);
		button->setIcon(icon);
		button->setIconSize(iconSize());
		button->setText(text);
		button->setToolButtonStyle(text.isEmpty() ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
		button->setAutoRaise(false);
		if (text.isEmpty())
			button->setProperty("iconOnly", true);
		boxLayout->addWidget(button);
		return button;
	};

	QToolButton *title = makeButton(PluginIcon("icons/dragon.svg"), T("Layouts.BarTitle"));
	title->setObjectName(QStringLiteral("dragondockLayoutTitle"));
	title->setEnabled(false);

	LayoutManager *manager = LayoutManager::Instance();
	const QList<DockLayout> layouts = manager->Layouts();
	if (layouts.isEmpty()) {
		auto *hint = new QLabel(T("Layouts.Empty"), box);
		hint->setEnabled(false);
		boxLayout->addWidget(hint);
	}

	for (int i = 0; i < layouts.size(); i++) {
		if (!layouts[i].showInBar)
			continue;
		QToolButton *button = makeButton(LayoutIcon(layouts[i].icon), layouts[i].name);
		button->setCheckable(true);
		button->setChecked(layouts[i].name == manager->Active());
		button->setToolTip(T("Layouts.ApplyTip").arg(layouts[i].name));
		connect(button, &QToolButton::clicked, this,
			[this, i]() { LayoutManager::Instance()->RequestApply(i, window()); });
	}

	auto *line = new QFrame(box);
	line->setFrameShape(horizontal ? QFrame::VLine : QFrame::HLine);
	line->setStyleSheet(QStringLiteral("color: rgba(255, 255, 255, 50);"));
	boxLayout->addWidget(line);

	QToolButton *add = makeButton(PluginIcon("icons/layout-add.svg"), QString());
	add->setToolTip(T("Layouts.SaveCurrent"));
	connect(add, &QToolButton::clicked, this, [this]() {
		bool ok = false;
		const QString name = QInputDialog::getText(this, T("Layouts.SaveCurrent"), T("Layouts.Name"),
							   QLineEdit::Normal, QString(), &ok);
		if (!ok || name.trimmed().isEmpty())
			return;
		if (!LayoutManager::Instance()->Add(name))
			QMessageBox::warning(this, T("Layouts.SaveCurrent"), T("Layouts.NameExists"));
	});

	QToolButton *snap = makeButton(PluginIcon("icons/dock-snap.svg"), QString());
	snap->setToolTip(T("Snap.BarTip"));
	connect(snap, &QToolButton::clicked, this, [snap]() {
		DockSnap::Instance()->ShowPopup(nullptr, snap->mapToGlobal(QPoint(snap->width() / 2, snap->height())));
	});
	/* Right-click: the full-screen dock layout editor */
	snap->setContextMenuPolicy(Qt::CustomContextMenu);
	connect(snap, &QToolButton::customContextMenuRequested, this,
		[snap]() { OpenDockLayoutEditor(qobject_cast<QMainWindow *>(snap->window())); });

	QToolButton *settings = makeButton(PluginIcon("icons/layout-settings.svg"), QString());
	settings->setToolTip(T("Layouts.Manage"));
	connect(settings, &QToolButton::clicked, this, []() { emit LayoutManager::Instance() -> SettingsRequested(); });

	addWidget(box);
}
