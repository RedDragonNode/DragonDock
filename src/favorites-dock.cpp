/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#include "favorites-dock.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>

#include <QColor>
#include <QGridLayout>
#include <QHash>
#include <QLabel>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QVBoxLayout>

#include <algorithm>

static QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

/* Width a button needs at least before another column is added */
static constexpr int kButtonWidth = 140;

FavoritesDock::FavoritesDock(QWidget *parent) : QWidget(parent)
{
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(4, 4, 4, 4);

	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	auto *content = new QWidget(scroll);
	auto *contentLayout = new QVBoxLayout(content);
	contentLayout->setContentsMargins(0, 0, 0, 0);
	grid = new QGridLayout();
	grid->setSpacing(6);
	contentLayout->addLayout(grid);
	emptyHint = new QLabel(T("Favorites.Empty"), content);
	emptyHint->setWordWrap(true);
	emptyHint->setAlignment(Qt::AlignCenter);
	emptyHint->setProperty("class", QStringLiteral("text-muted"));
	contentLayout->addWidget(emptyHint);
	contentLayout->addStretch(1);
	scroll->setWidget(content);
	layout->addWidget(scroll);

	Refresh();
}

void FavoritesDock::SetFavorites(const QStringList &uuids)
{
	favorites = uuids;
	favorites.removeDuplicates();
	Refresh();
}

void FavoritesDock::SetFavorite(const QString &uuid, bool favorite)
{
	if (favorite == favorites.contains(uuid))
		return;
	if (favorite)
		favorites.append(uuid);
	else
		favorites.removeAll(uuid);
	Refresh();
	emit FavoritesChanged();
}

static void Activate(const QString &uuid)
{
	obs_source_t *scene = obs_get_source_by_uuid(uuid.toUtf8().constData());
	if (!scene)
		return;
	/* Like the OBS scenes dock: in studio mode the preview changes */
	if (obs_frontend_preview_program_mode_active())
		obs_frontend_set_current_preview_scene(scene);
	else
		obs_frontend_set_current_scene(scene);
	obs_source_release(scene);
}

void FavoritesDock::Refresh()
{
	QHash<QString, QString> names;
	obs_frontend_source_list list = {};
	obs_frontend_get_scenes(&list);
	for (size_t i = 0; i < list.sources.num; i++)
		names.insert(QString::fromUtf8(obs_source_get_uuid(list.sources.array[i])),
			     QString::fromUtf8(obs_source_get_name(list.sources.array[i])));
	obs_frontend_source_list_free(&list);

	obs_source_t *currentScene = obs_frontend_preview_program_mode_active()
					     ? obs_frontend_get_current_preview_scene()
					     : obs_frontend_get_current_scene();
	const QString current = currentScene ? QString::fromUtf8(obs_source_get_uuid(currentScene)) : QString();
	obs_source_release(currentScene);

	for (QPushButton *button : buttons) {
		grid->removeWidget(button);
		button->hide();
		button->deleteLater();
	}
	buttons.clear();

	for (const QString &uuid : favorites) {
		if (!names.contains(uuid))
			continue; /* scene deleted or from another collection */
		auto *button = new QPushButton(names.value(uuid), this);
		button->setCheckable(true);
		button->setChecked(uuid == current);
		button->setMinimumHeight(44);
		button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		button->setToolTip(names.value(uuid));
		QFont f = button->font();
		f.setBold(true);
		button->setFont(f);

		/* The scene colour as a bar on the left, the active scene filled */
		const QColor color(colorOf ? colorOf(uuid) : QString());
		const QString accent = color.isValid() ? color.name() : QStringLiteral("#7A0E1C");
		button->setStyleSheet(QStringLiteral("QPushButton { border-left: 6px solid %1; padding: 6px 10px; }"
						     "QPushButton:checked { background-color: %1; color: white; }")
					      .arg(accent));
		connect(button, &QPushButton::clicked, this, [this, uuid]() {
			Activate(uuid);
			/* The scene change event refreshes the buttons; do not delete
			 * the clicked button inside its own signal */
			QMetaObject::invokeMethod(this, &FavoritesDock::Refresh, Qt::QueuedConnection);
		});
		buttons.append(button);
	}
	emptyHint->setVisible(buttons.isEmpty());
	columns = 0;
	Relayout();
}

void FavoritesDock::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	Relayout();
}

void FavoritesDock::Relayout()
{
	const int wanted = std::max(1, (width() - 16) / kButtonWidth);
	if (wanted == columns)
		return;
	columns = wanted;
	for (QPushButton *button : buttons)
		grid->removeWidget(button);
	for (int i = 0; i < buttons.size(); i++)
		grid->addWidget(buttons[i], i / columns, i % columns);
}
