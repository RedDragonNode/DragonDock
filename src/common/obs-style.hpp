/*
RedDragonNode common code for OBS Studio plugins (DragonCast, DragonDock)
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#pragma once

#include <obs.h>

#include <QFont>
#include <QIcon>
#include <QString>

class QWidget;

/* Look like OBS itself: the source icons and widget classes come from the
 * OBS window and the active OBS theme at runtime (nothing is copied). */
namespace ObsStyle {

QIcon TypeIcon(const char *sourceId);
QIcon SourceIcon(obs_source_t *source);
QIcon SceneIcon();

/* Measures of the OBS sources dock (first row), so other lists can match
 * it exactly; falls back to sensible values if OBS shows no source yet */
struct SourceRowMetrics {
	int height = 0; /* distance from one row to the next, as OBS shows it */
	QFont font;
	int iconSize = 16;
};
SourceRowMetrics SourceRow();

/* Adds a theme class (like "icon-plus" or "indicator-visibility") */
void AddClass(QWidget *widget, const QString &name);

} // namespace ObsStyle
