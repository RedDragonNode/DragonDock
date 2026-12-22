/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QRectF>
#include <QString>
#include <QStringList>

class QMainWindow;
class QScreen;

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
/* Whether a floating window is in such a field */
bool InDockField(const QRect &window, const QScreen *screen, const QRectF &rel);

/* The docks (object names) in one of these fields. Several of them share a
 * floating window as tabs, front is the one to be seen. */
struct DockField {
	QStringList docks;
	QString front;

	void Add(const QStringList &names, const QString &inFront);
	/* false if none of them was in it */
	bool Remove(const QStringList &names);
};
/* "fields" of a monitor: per field "" (free), "<dock>" or
 * {"tabs": ["<dock>", ...], "front": "<dock>"} */
QList<DockField> DockArrangementDocks(const QJsonObject &monitor);
QJsonArray DockArrangementJson(const QList<DockField> &fields);

/* Full-screen editor for the active layout: bind it to a profile and/or a
 * scene collection, then drag docks into the fields of a monitor's split;
 * they are placed there at once. Several docks in one field become tabs. A
 * second tab makes and changes own splits. */
void OpenDockLayoutEditor(QMainWindow *window);
