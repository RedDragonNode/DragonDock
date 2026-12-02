/*
RedDragonNode common code for OBS Studio plugins (DragonCast, DragonDock)
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#include "obs-style.hpp"
#include "plugin-file.hpp"

#include <obs-frontend-api.h>
#include <plugin-support.h>

#include <QAbstractItemModel>
#include <QApplication>
#include <QLabel>
#include <QListView>
#include <QStyle>
#include <QVariant>
#include <QWidget>

#include <cstring>

static QIcon MainWindowIcon(const char *property)
{
	auto *window = static_cast<QWidget *>(obs_frontend_get_main_window());
	const QVariant value = window ? window->property(property) : QVariant();
	return value.canConvert<QIcon>() ? value.value<QIcon>() : QIcon();
}

namespace ObsStyle {

QIcon TypeIcon(const char *id)
{
	if (!id)
		return MainWindowIcon("defaultIcon");
	if (strcmp(id, "scene") == 0)
		return MainWindowIcon("sceneIcon");
	if (strcmp(id, "group") == 0)
		return MainWindowIcon("groupIcon");

	const char *property = "defaultIcon";
	switch (obs_source_get_icon_type(id)) {
	case OBS_ICON_TYPE_IMAGE:
		property = "imageIcon";
		break;
	case OBS_ICON_TYPE_COLOR:
		property = "colorIcon";
		break;
	case OBS_ICON_TYPE_SLIDESHOW:
		property = "slideshowIcon";
		break;
	case OBS_ICON_TYPE_AUDIO_INPUT:
		property = "audioInputIcon";
		break;
	case OBS_ICON_TYPE_AUDIO_OUTPUT:
		property = "audioOutputIcon";
		break;
	case OBS_ICON_TYPE_PROCESS_AUDIO_OUTPUT:
		property = "audioProcessOutputIcon";
		break;
	case OBS_ICON_TYPE_DESKTOP_CAPTURE:
		property = "desktopCapIcon";
		break;
	case OBS_ICON_TYPE_WINDOW_CAPTURE:
		property = "windowCapIcon";
		break;
	case OBS_ICON_TYPE_GAME_CAPTURE:
		property = "gameCapIcon";
		break;
	case OBS_ICON_TYPE_CAMERA:
		property = "cameraIcon";
		break;
	case OBS_ICON_TYPE_TEXT:
		property = "textIcon";
		break;
	case OBS_ICON_TYPE_MEDIA:
		property = "mediaIcon";
		break;
	case OBS_ICON_TYPE_BROWSER:
		property = "browserIcon";
		break;
	default:
		break;
	}
	QIcon icon = MainWindowIcon(property);
	return icon.isNull() ? PluginIcon("icons/src-default.svg") : icon;
}

QIcon SourceIcon(obs_source_t *source)
{
	if (obs_source_is_group(source))
		return TypeIcon("group");
	if (obs_source_is_scene(source))
		return TypeIcon("scene");
	return TypeIcon(obs_source_get_unversioned_id(source));
}

QIcon SceneIcon()
{
	return TypeIcon("scene");
}

SourceRowMetrics SourceRow()
{
	static SourceRowMetrics cached;
	SourceRowMetrics m;
	m.font = QApplication::font();

	auto *window = static_cast<QWidget *>(obs_frontend_get_main_window());
	auto *list = window ? window->findChild<QListView *>(QStringLiteral("sources")) : nullptr;
	if (list && list->model() && list->model()->rowCount() > 0) {
		const QModelIndex first = list->model()->index(0, 0);
		QWidget *row = list->indexWidget(first);
		/* Row to row distance including the gap OBS leaves between rows */
		if (list->model()->rowCount() > 1)
			m.height = list->visualRect(list->model()->index(1, 0)).top() - list->visualRect(first).top();
		else
			m.height = list->visualRect(first).height() + 2 * list->spacing();
		if (m.height <= 0)
			m.height = row ? row->height() : list->sizeHintForRow(0);
		if (row) {
			if (auto *label = row->findChild<QLabel *>(QString(), Qt::FindDirectChildrenOnly)) {
				m.font = label->font();
				for (QLabel *l : row->findChildren<QLabel *>()) {
					if (!l->pixmap().isNull()) {
						m.iconSize = l->pixmap().deviceIndependentSize().toSize().height();
					} else {
						m.font = l->font();
					}
				}
			}
		}
		if (m.height > 0)
			cached = m;
	}
	if (false)
		obs_log(LOG_INFO, "source row metrics: list=%d rows=%d height=%d font=%.1f icon=%d", list ? 1 : 0,
			list && list->model() ? list->model()->rowCount() : -1, m.height, m.font.pointSizeF(),
			m.iconSize);
	if (m.height <= 0) {
		if (cached.height > 0)
			return cached;
		/* Same idea as the theme: text height plus padding */
		m.height = QFontMetrics(m.font).height() + 14;
	}
	return m;
}

void AddClass(QWidget *widget, const QString &name)
{
	QStringList classes = widget->property("class").toString().split(QChar(' '), Qt::SkipEmptyParts);
	if (!classes.contains(name))
		classes << name;
	widget->setProperty("class", classes.join(QChar(' ')));
	widget->style()->unpolish(widget);
	widget->style()->polish(widget);
}

} // namespace ObsStyle
