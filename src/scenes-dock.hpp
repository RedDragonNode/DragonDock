/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#pragma once

#include <QWidget>

class SceneTree;

/* "DragonDock Szenen": the scenes of the main canvas with folders and colours.
 * Works next to (or instead of) the OBS scenes dock. */
class ScenesDock : public QWidget {
	Q_OBJECT

public:
	explicit ScenesDock(QWidget *parent = nullptr);

	/* Folder arrangement, stored in the scene collection */
	QString Model() const;
	void SetModel(const QString &json);
	SceneTree *Tree() const { return tree; }

public slots:
	void Refresh();

private:
	void Activate(const QString &uuid);
	void AddScene();
	void RenameScene(const QString &uuid);
	void RemoveScene(const QString &uuid);

	SceneTree *tree;
	bool refreshQueued = false;
};
