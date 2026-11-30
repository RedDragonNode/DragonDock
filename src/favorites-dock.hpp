/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#pragma once

#include <QList>
#include <QStringList>
#include <QWidget>

#include <functional>

class QGridLayout;
class QLabel;
class QPushButton;

/* "DragonDock Favoriten": the favourite scenes as large buttons for quick
 * switching. Favourites are chosen in the "Bauen" layout (scene menu of the
 * DragonDock scenes dock); the dock itself is only shown in the "Live" layout.
 * Stored per scene collection. */
class FavoritesDock : public QWidget {
	Q_OBJECT

public:
	explicit FavoritesDock(QWidget *parent = nullptr);

	QStringList Favorites() const { return favorites; }
	void SetFavorites(const QStringList &uuids);
	bool IsFavorite(const QString &uuid) const { return favorites.contains(uuid); }
	void SetFavorite(const QString &uuid, bool favorite);

	/* Scene colour (from the DragonDock scenes dock) */
	void SetColorLookup(std::function<QString(const QString &)> lookup) { colorOf = std::move(lookup); }

public slots:
	void Refresh();

signals:
	void FavoritesChanged();

protected:
	void resizeEvent(QResizeEvent *event) override;

private:
	void Relayout();

	QStringList favorites;
	std::function<QString(const QString &)> colorOf;
	QGridLayout *grid;
	QLabel *emptyHint;
	QList<QPushButton *> buttons;
	int columns = 0;
};
