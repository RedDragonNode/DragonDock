/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#include "scene-tree.hpp"
#include "layout-manager.hpp"
#include "new-scene-dialog.hpp"

#include <obs-module.h>

#include <QColorDialog>
#include <QDropEvent>
#include <QHash>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QPainter>
#include <QPixmap>
#include <QSet>
#include <QSignalBlocker>
#include <QUuid>
#include <QStyledItemDelegate>
#include <QTreeWidgetItemIterator>

#include <functional>

static QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

enum Roles { KindRole = Qt::UserRole, UuidRole, ColorRole, NameRole };
static const QString KindScene = QStringLiteral("s");
static const QString KindFolder = QStringLiteral("f");

/* Colour of an entry: tinted background and a solid bar on the left, so the
 * colour stays visible when the entry is selected */
class ColorDelegate : public QStyledItemDelegate {
public:
	using QStyledItemDelegate::QStyledItemDelegate;

	void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
	{
		const QColor color(index.data(ColorRole).toString());
		if (color.isValid()) {
			QColor tint = color;
			tint.setAlpha(110);
			painter->fillRect(option.rect, tint);
		}
		QStyledItemDelegate::paint(painter, option, index);
		if (color.isValid())
			painter->fillRect(QRect(option.rect.left(), option.rect.top(), 4, option.rect.height()), color);
	}
};

struct NamedColor {
	const char *key;
	const char *hex;
};

static const NamedColor Palette[] = {
	{"SceneTree.ColorRed", "#D92E45"},    {"SceneTree.ColorOrange", "#E67E22"},
	{"SceneTree.ColorYellow", "#D4B32C"}, {"SceneTree.ColorGreen", "#2E9E4F"},
	{"SceneTree.ColorTeal", "#1FA2A8"},   {"SceneTree.ColorBlue", "#2F6BD6"},
	{"SceneTree.ColorPurple", "#7A2CC9"}, {"SceneTree.ColorPink", "#D63384"},
	{"SceneTree.ColorGrey", "#6B6E78"},
};

static QIcon Swatch(const QColor &color)
{
	QPixmap pixmap(16, 16);
	pixmap.fill(Qt::transparent);
	QPainter p(&pixmap);
	p.setRenderHint(QPainter::Antialiasing);
	p.setBrush(color);
	p.setPen(QColor(255, 255, 255, 120));
	p.drawRoundedRect(QRectF(1.5, 1.5, 13, 13), 3, 3);
	return QIcon(pixmap);
}

/* The active scene is shown in bold */
static void MarkCurrent(QTreeWidget *tree, const QString &current)
{
	QTreeWidgetItemIterator it(tree);
	while (*it) {
		if ((*it)->data(0, KindRole).toString() == KindScene) {
			QFont f = (*it)->font(0);
			f.setBold((*it)->data(0, UuidRole).toString() == current);
			(*it)->setFont(0, f);
		}
		++it;
	}
}

SceneTree::SceneTree(QWidget *parent) : QTreeWidget(parent)
{
	setHeaderHidden(true);
	setColumnCount(1);
	setRootIsDecorated(true);
	setIndentation(14);
	setUniformRowHeights(true);
	setIconSize(QSize(18, 18));
	setSelectionMode(QAbstractItemView::SingleSelection);
	setDragDropMode(QAbstractItemView::InternalMove);
	setDefaultDropAction(Qt::MoveAction);
	setEditTriggers(QAbstractItemView::EditKeyPressed);
	setContextMenuPolicy(Qt::CustomContextMenu);
	setItemDelegate(new ColorDelegate(this));

	connect(this, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *item) {
		if (updating || !item || item->data(0, KindRole).toString() != KindScene)
			return;
		current = item->data(0, UuidRole).toString();
		updating = true;
		MarkCurrent(this, current);
		updating = false;
		emit SceneActivated(current);
	});
	connect(this, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *) {
		if (!updating)
			StoreModel();
	});
	connect(this, &QTreeWidget::itemExpanded, this, [this]() {
		if (!updating)
			StoreModel();
	});
	connect(this, &QTreeWidget::itemCollapsed, this, [this]() {
		if (!updating)
			StoreModel();
	});
	connect(this, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item) {
		if (item && item->data(0, KindRole).toString() == KindFolder)
			editItem(item);
	});
	connect(this, &QWidget::customContextMenuRequested, this, &SceneTree::ShowMenu);
}

QTreeWidgetItem *SceneTree::NewFolder(const QString &name)
{
	auto *item = new QTreeWidgetItem();
	item->setText(0, name);
	item->setIcon(0, PluginIcon("icons/folder.svg"));
	item->setData(0, KindRole, KindFolder);
	item->setData(0, UuidRole, QUuid::createUuid().toString(QUuid::WithoutBraces));
	item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable | Qt::ItemIsDragEnabled |
		       Qt::ItemIsDropEnabled);
	QFont f = item->font(0);
	f.setBold(true);
	item->setFont(0, f);
	return item;
}

QTreeWidgetItem *SceneTree::NewScene(const QString &uuid, const QString &name)
{
	auto *item = new QTreeWidgetItem();
	item->setText(0, name);
	item->setData(0, NameRole, name);
	item->setIcon(0, PluginIcon("icons/src-scene.svg"));
	item->setData(0, KindRole, KindScene);
	item->setData(0, UuidRole, uuid);
	/* Scenes cannot hold other entries */
	item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled);
	return item;
}

void SceneTree::SetModel(const QString &json)
{
	model = json;
	Rebuild();
}

void SceneTree::SetScenes(const QList<SceneEntry> &list, const QString &currentUuid)
{
	bool same = list.size() == scenes.size();
	for (int i = 0; same && i < list.size(); i++)
		same = list[i].uuid == scenes[i].uuid && list[i].name == scenes[i].name &&
		       list[i].note == scenes[i].note;
	current = currentUuid;

	if (same && topLevelItemCount() > 0 && pendingFolders.isEmpty()) {
		/* Only the active scene changed: move the highlight, keep the tree
		 * (a rebuild would cancel a drag that is just starting) */
		updating = true;
		QTreeWidgetItemIterator it(this);
		while (*it) {
			if ((*it)->data(0, KindRole).toString() == KindScene &&
			    (*it)->data(0, UuidRole).toString() == current) {
				setCurrentItem(*it);
				break;
			}
			++it;
		}
		MarkCurrent(this, current);
		updating = false;
		return;
	}

	scenes = list;
	Rebuild();
}

QString SceneTree::SelectedSceneUuid() const
{
	QTreeWidgetItem *item = currentItem();
	return item && item->data(0, KindRole).toString() == KindScene ? item->data(0, UuidRole).toString() : QString();
}

void SceneTree::Rebuild()
{
	updating = true;
	clear();

	QHash<QString, QString> names;
	QHash<QString, QString> notes;
	for (const SceneEntry &scene : scenes) {
		names.insert(scene.uuid, scene.name);
		notes.insert(scene.uuid, scene.note);
	}
	QHash<QString, QTreeWidgetItem *> folderById;
	auto display = [&](QTreeWidgetItem *item, const QString &uuid) {
		const QString note = notes.value(uuid);
		if (!note.isEmpty())
			item->setText(0, names.value(uuid) + QStringLiteral("   ") + QChar(0x21C4) +
						 QStringLiteral(" ") + note);
	};
	QSet<QString> placed;
	bool newlyPlaced = false;
	QTreeWidgetItem *currentItemPtr = nullptr;
	QList<QTreeWidgetItem *> expand;

	std::function<void(const QJsonArray &, QTreeWidgetItem *)> build = [&](const QJsonArray &items,
									       QTreeWidgetItem *parent) {
		for (const QJsonValue &value : items) {
			const QJsonObject obj = value.toObject();
			QTreeWidgetItem *item = nullptr;
			if (obj.value(QStringLiteral("t")).toString() == KindFolder) {
				item = NewFolder(obj.value(QStringLiteral("name")).toString());
				const QString folderId = obj.value(QStringLiteral("id")).toString();
				if (!folderId.isEmpty())
					item->setData(0, UuidRole, folderId);
				folderById.insert(item->data(0, UuidRole).toString(), item);
				if (obj.value(QStringLiteral("open")).toBool(true))
					expand << item;
			} else {
				const QString uuid = obj.value(QStringLiteral("id")).toString();
				if (!names.contains(uuid) || placed.contains(uuid))
					continue; /* scene no longer exists */
				item = NewScene(uuid, names.value(uuid));
				display(item, uuid);
				placed.insert(uuid);
				if (uuid == current)
					currentItemPtr = item;
			}
			item->setData(0, ColorRole, obj.value(QStringLiteral("color")).toString());
			if (parent)
				parent->addChild(item);
			else
				addTopLevelItem(item);
			if (obj.value(QStringLiteral("t")).toString() == KindFolder)
				build(obj.value(QStringLiteral("items")).toArray(), item);
		}
	};
	build(QJsonDocument::fromJson(model.toUtf8()).object().value(QStringLiteral("items")).toArray(), nullptr);

	/* Scenes that are not arranged yet go to the end */
	for (const SceneEntry &scene : scenes) {
		if (placed.contains(scene.uuid))
			continue;
		QTreeWidgetItem *item = NewScene(scene.uuid, scene.name);
		display(item, scene.uuid);
		/* A new scene may have a folder chosen when it was created */
		QTreeWidgetItem *folder = folderById.value(pendingFolders.take(scene.uuid));
		if (folder) {
			folder->addChild(item);
			expand << folder;
		} else {
			addTopLevelItem(item);
		}
		if (scene.uuid == current)
			currentItemPtr = item;
		newlyPlaced = newlyPlaced || folder;
	}

	for (QTreeWidgetItem *item : expand)
		item->setExpanded(true);
	MarkCurrent(this, current);
	ApplyMarks();
	if (currentItemPtr) {
		setCurrentItem(currentItemPtr);
		scrollToItem(currentItemPtr);
	}
	updating = false;
	if (newlyPlaced)
		StoreModel();
}

QString SceneTree::ColorOf(const QString &sceneUuid) const
{
	for (QTreeWidgetItemIterator it(const_cast<SceneTree *>(this)); *it; ++it) {
		if ((*it)->data(0, KindRole).toString() != KindScene ||
		    (*it)->data(0, UuidRole).toString() != sceneUuid)
			continue;
		for (QTreeWidgetItem *item = *it; item; item = item->parent()) {
			const QString color = item->data(0, ColorRole).toString();
			if (!color.isEmpty())
				return color;
		}
		return QString();
	}
	return QString();
}

void SceneTree::SetMarked(const QSet<QString> &uuids)
{
	marked = uuids;
	ApplyMarks();
}

void SceneTree::ApplyMarks()
{
	static const QIcon star = LayoutIcon(QStringLiteral("star"));
	static const QIcon scene = PluginIcon("icons/src-scene.svg");
	/* An icon change is no change of the arrangement: no itemChanged, or it
	 * would store the model and come back here again */
	const QSignalBlocker blocker(this);
	const bool wasUpdating = updating;
	updating = true;
	for (QTreeWidgetItemIterator it(this); *it; ++it) {
		if ((*it)->data(0, KindRole).toString() != KindScene)
			continue;
		const bool star_ = marked.contains((*it)->data(0, UuidRole).toString());
		if ((*it)->data(0, Qt::UserRole + 10).toBool() == star_ && !(*it)->icon(0).isNull())
			continue;
		(*it)->setData(0, Qt::UserRole + 10, star_);
		(*it)->setIcon(0, star_ ? star : scene);
	}
	updating = wasUpdating;
}

void SceneTree::StoreModel()
{
	std::function<QJsonArray(QTreeWidgetItem *)> collect = [&](QTreeWidgetItem *parent) {
		QJsonArray array;
		const int count = parent ? parent->childCount() : topLevelItemCount();
		for (int i = 0; i < count; i++) {
			QTreeWidgetItem *item = parent ? parent->child(i) : topLevelItem(i);
			QJsonObject obj;
			if (item->data(0, KindRole).toString() == KindFolder) {
				obj.insert(QStringLiteral("t"), KindFolder);
				obj.insert(QStringLiteral("id"), item->data(0, UuidRole).toString());
				obj.insert(QStringLiteral("name"), item->text(0));
				obj.insert(QStringLiteral("open"), item->isExpanded());
				obj.insert(QStringLiteral("items"), collect(item));
			} else {
				obj.insert(QStringLiteral("t"), KindScene);
				obj.insert(QStringLiteral("id"), item->data(0, UuidRole).toString());
			}
			const QString color = item->data(0, ColorRole).toString();
			if (!color.isEmpty())
				obj.insert(QStringLiteral("color"), color);
			array.append(obj);
		}
		return array;
	};
	QJsonObject root;
	root.insert(QStringLiteral("items"), collect(nullptr));
	model = QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
	emit ModelChanged();
}

void SceneTree::dropEvent(QDropEvent *event)
{
	QTreeWidget::dropEvent(event);
	StoreModel();
	/* Keep the active scene highlighted after the move */
	updating = true;
	QTreeWidgetItemIterator it(this);
	while (*it) {
		if ((*it)->data(0, UuidRole).toString() == current) {
			setCurrentItem(*it);
			break;
		}
		++it;
	}
	updating = false;
}

void SceneTree::AddFolder()
{
	QString name = T("SceneTree.NewFolder");
	QSet<QString> used;
	QTreeWidgetItemIterator it(this);
	while (*it) {
		used.insert((*it)->text(0));
		++it;
	}
	for (int i = 2; used.contains(name); i++)
		name = T("SceneTree.NewFolder") + QStringLiteral(" %1").arg(i);

	NewFolderDialog dialog(name, Folders(), CurrentFolderId(), this);
	if (dialog.exec() != QDialog::Accepted || dialog.Name().isEmpty())
		return;

	updating = true;
	QTreeWidgetItem *folder = NewFolder(dialog.Name());
	/* Looked up now: the tree may have been rebuilt while the dialog was open */
	QTreeWidgetItem *parent = FindFolder(dialog.FolderId());
	if (parent) {
		parent->insertChild(0, folder);
		parent->setExpanded(true);
	} else {
		insertTopLevelItem(0, folder);
	}
	folder->setExpanded(true);
	updating = false;
	StoreModel();
	setCurrentItem(folder);
	scrollToItem(folder);
}

void SceneTree::RemoveSelected()
{
	QTreeWidgetItem *item = currentItem();
	if (!item)
		return;
	if (item->data(0, KindRole).toString() == KindScene) {
		emit RemoveSceneRequested(item->data(0, UuidRole).toString());
		return;
	}

	/* Removing a folder keeps its contents: they move up one level */
	updating = true;
	QTreeWidgetItem *parent = item->parent();
	int index = parent ? parent->indexOfChild(item) : indexOfTopLevelItem(item);
	const QList<QTreeWidgetItem *> children = item->takeChildren();
	for (QTreeWidgetItem *child : children) {
		if (parent)
			parent->insertChild(++index, child);
		else
			insertTopLevelItem(++index, child);
	}
	delete item;
	updating = false;
	StoreModel();
}

void SceneTree::RenameSelected()
{
	QTreeWidgetItem *item = currentItem();
	if (!item)
		return;
	if (item->data(0, KindRole).toString() == KindFolder)
		editItem(item);
	else
		emit RenameSceneRequested(item->data(0, UuidRole).toString());
}

void SceneTree::SetColor(QTreeWidgetItem *item, const QString &color)
{
	if (!item)
		return;
	updating = true;
	item->setData(0, ColorRole, color);
	updating = false;
	StoreModel();
	viewport()->update();
}

void SceneTree::FillColorMenu(QMenu *menu)
{
	QTreeWidgetItem *item = currentItem();
	menu->setEnabled(item != nullptr);
	for (const NamedColor &c : Palette) {
		const QString hex = QString::fromLatin1(c.hex);
		menu->addAction(Swatch(QColor(hex)), T(c.key), this, [this, hex]() { SetColor(currentItem(), hex); });
	}
	menu->addSeparator();
	menu->addAction(T("SceneTree.ColorCustom"), this, [this]() {
		QTreeWidgetItem *target = currentItem();
		if (!target)
			return;
		const QColor start(target->data(0, ColorRole).toString());
		const QColor color = QColorDialog::getColor(start.isValid() ? start : QColor(0xD9, 0x2E, 0x45), this,
							    T("SceneTree.Color"));
		if (color.isValid())
			SetColor(target, color.name());
	});
	menu->addAction(T("SceneTree.ColorNone"), this, [this]() { SetColor(currentItem(), QString()); });
}

void SceneTree::ShowMenu(const QPoint &pos)
{
	QTreeWidgetItem *item = itemAt(pos);
	if (item)
		setCurrentItem(item);

	QMenu menu(this);
	menu.addAction(PluginIcon("icons/scene-add.svg"), T("SceneTree.AddScene"), this,
		       [this]() { emit AddSceneRequested(); });
	menu.addAction(PluginIcon("icons/folder-add.svg"), T("SceneTree.AddFolder"), this, &SceneTree::AddFolder);
	if (item) {
		menu.addSeparator();
		menu.addAction(PluginIcon("icons/rename.svg"), T("Canvas.Rename"), this, &SceneTree::RenameSelected);
		if (item->data(0, KindRole).toString() == KindScene)
			emit ExtendSceneMenu(&menu, item->data(0, UuidRole).toString());
		QMenu *colors = menu.addMenu(PluginIcon("icons/palette.svg"), T("SceneTree.Color"));
		FillColorMenu(colors);
		menu.addSeparator();
		menu.addAction(PluginIcon("icons/remove.svg"),
			       item->data(0, KindRole).toString() == KindFolder ? T("SceneTree.RemoveFolder")
										: T("Canvas.RemoveScene"),
			       this, &SceneTree::RemoveSelected);
	}
	menu.exec(viewport()->mapToGlobal(pos));
}

QTreeWidgetItem *SceneTree::FindFolder(const QString &id) const
{
	QTreeWidgetItemIterator it(const_cast<SceneTree *>(this));
	while (*it) {
		if ((*it)->data(0, KindRole).toString() == KindFolder && (*it)->data(0, UuidRole).toString() == id)
			return *it;
		++it;
	}
	return nullptr;
}

QList<FolderEntry> SceneTree::Folders() const
{
	QList<FolderEntry> folders;
	QTreeWidgetItemIterator it(const_cast<SceneTree *>(this));
	while (*it) {
		if ((*it)->data(0, KindRole).toString() == KindFolder) {
			QStringList path;
			for (QTreeWidgetItem *p = *it; p; p = p->parent())
				path.prepend(p->text(0));
			folders.append({(*it)->data(0, UuidRole).toString(), path.join(QStringLiteral(" / ")),
					(*it)->text(0), static_cast<int>(path.size()) - 1});
		}
		++it;
	}
	return folders;
}

QString SceneTree::CurrentFolderId() const
{
	QTreeWidgetItem *item = currentItem();
	if (!item)
		return QString();
	if (item->data(0, KindRole).toString() == KindFolder)
		return item->data(0, UuidRole).toString();
	return item->parent() ? item->parent()->data(0, UuidRole).toString() : QString();
}

void SceneTree::AssignToFolder(const QString &sceneUuid, const QString &folderId)
{
	if (folderId.isEmpty())
		return;
	QTreeWidgetItem *folder = FindFolder(folderId);
	if (!folder)
		return;

	/* Scene already in the tree: move it now */
	QTreeWidgetItemIterator it(this);
	while (*it) {
		if ((*it)->data(0, KindRole).toString() == KindScene &&
		    (*it)->data(0, UuidRole).toString() == sceneUuid) {
			QTreeWidgetItem *item = *it;
			updating = true;
			QTreeWidgetItem *parent = item->parent();
			if (parent)
				parent->removeChild(item);
			else
				takeTopLevelItem(indexOfTopLevelItem(item));
			folder->addChild(item);
			folder->setExpanded(true);
			if (sceneUuid == current)
				setCurrentItem(item);
			updating = false;
			StoreModel();
			return;
		}
		++it;
	}
	/* Not there yet: placed when it appears */
	pendingFolders.insert(sceneUuid, folderId);
}
