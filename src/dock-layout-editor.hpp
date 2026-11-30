/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#pragma once

#include <QJsonObject>
#include <QList>
#include <QRectF>
#include <QString>

class QMainWindow;

/* The Windows 11 snap layouts of a monitor: the parts (0..1 of its work
 * area) of pattern 0..DockPatternCount()-1 */
int DockPatternCount();
QList<QRectF> DockPatternFields(int pattern);

/* A split made by the user (kept for every profile in the plugin's config) */
struct CustomDockPattern {
	QString id;
	QString name;
	QList<QRectF> fields;
};
QList<CustomDockPattern> CustomDockPatterns();
void SetCustomDockPatterns(const QList<CustomDockPattern> &patterns);

/* The fields of one monitor of a saved arrangement:
 * {"pattern": n} for the built-in ones, {"custom": "<id>"} for the user's */
QList<QRectF> DockArrangementFields(const QJsonObject &monitor);

/* Full-screen editor for the active layout: bind it to a profile and/or a
 * scene collection, then drag docks into the fields of a monitor's split;
 * they are placed there at once. One dock per field. A second tab makes
 * and changes own splits. */
void OpenDockLayoutEditor(QMainWindow *window);
