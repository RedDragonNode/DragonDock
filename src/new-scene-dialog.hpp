/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#pragma once

#include "scene-tree.hpp"

#include <QDialog>

class QComboBox;
class QLineEdit;

/* Name of a new scene, the folder it goes into and (for a canvas scene) the
 * OBS scene it is coupled with */
class NewSceneDialog : public QDialog {
	Q_OBJECT

public:
	NewSceneDialog(const QString &defaultName, const QList<FolderEntry> &folders, const QString &defaultFolder,
		       const QList<SceneEntry> &obsScenes, QWidget *parent = nullptr);

	QString Name() const;
	QString FolderId() const;
	QString LinkedScene() const;

private:
	QLineEdit *name;
	QComboBox *folder;
	QComboBox *link = nullptr;
};

/* Name of a new folder and the folder it goes into */
class NewFolderDialog : public QDialog {
	Q_OBJECT

public:
	NewFolderDialog(const QString &defaultName, const QList<FolderEntry> &folders, const QString &defaultFolder,
			QWidget *parent = nullptr);

	QString Name() const;
	/* Empty: top level */
	QString FolderId() const;

private:
	QLineEdit *name;
	QComboBox *folder;
};
