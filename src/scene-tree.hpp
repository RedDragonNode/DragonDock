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
#include <QList>
#include <QSet>
#include <QString>
#include <QTreeWidget>

class QMenu;

struct SceneEntry {
	QString uuid;
	QString name;
	/* Extra text after the name, e.g. the coupled OBS scene */
	QString note;
};

struct FolderEntry {
	QString id;
	QString label; /* path like "Gaming / Pausen" */
	QString name;  /* only "Pausen" */
	int depth = 0; /* 0 = top level */
};

/* Scene list with folders and colours, used by the DragonDock scenes dock
 * (main canvas) and by every canvas dock. Scenes are kept by UUID, so
 * renaming a scene keeps its folder and colour. The arrangement is a small
 * JSON document that the owner stores in the scene collection. */
class SceneTree : public QTreeWidget {
	Q_OBJECT

public:
	explicit SceneTree(QWidget *parent = nullptr);

	void SetModel(const QString &json);
	QString Model() const { return model; }

	/* Scenes in OBS order and the active one */
	void SetScenes(const QList<SceneEntry> &scenes, const QString &currentUuid);
	QString SelectedSceneUuid() const;

	/* Asks for the name and the folder the new one goes into */
	void AddFolder();

	/* Folders for the "new scene" and "new folder" dialogs, and the one that
	 * fits the current selection (the selected folder or the folder of the
	 * selected scene) */
	QList<FolderEntry> Folders() const;
	QString CurrentFolderId() const;
	/* Put a scene into a folder; works also before the scene shows up */
	void AssignToFolder(const QString &sceneUuid, const QString &folderId);
	void RemoveSelected();
	void RenameSelected();
	/* Colour of a scene: its own, otherwise the one of its folder */
	QString ColorOf(const QString &sceneUuid) const;
	/* Scenes shown with a star (favourites) */
	void SetMarked(const QSet<QString> &uuids);
	/* Colour menu for the selected entry */
	void FillColorMenu(QMenu *menu);

signals:
	/* Lets the owner add entries to the context menu of a scene */
	void ExtendSceneMenu(QMenu *menu, const QString &sceneUuid);
	void SceneActivated(const QString &uuid);
	void ModelChanged();
	void AddSceneRequested();
	void RenameSceneRequested(const QString &uuid);
	void RemoveSceneRequested(const QString &uuid);

protected:
	void dropEvent(QDropEvent *event) override;

private:
	void Rebuild();
	void StoreModel();
	void ShowMenu(const QPoint &pos);
	void SetColor(QTreeWidgetItem *item, const QString &color);
	QTreeWidgetItem *NewFolder(const QString &name);
	QTreeWidgetItem *NewScene(const QString &uuid, const QString &name);

	QTreeWidgetItem *FindFolder(const QString &id) const;
	void ApplyMarks();
	QSet<QString> marked;

	QString model;
	QHash<QString, QString> pendingFolders;
	QList<SceneEntry> scenes;
	QString current;
	bool updating = false;
};
