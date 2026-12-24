/*
RedDragonNode common code for OBS Studio plugins (DragonCast, DragonDock)
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#include "plugin-file.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>

#include <QApplication>
#include <QBuffer>
#include <QFile>
#include <QIconEngine>
#include <QImageReader>
#include <QPainter>
#include <QPixmapCache>
#include <QStyle>
#include <QStyleOption>

/* The icons are drawn for dark OBS themes, with white (#FFFFFF) lines. With a
 * light theme these lines are dark, like the icons of OBS itself. Decided
 * whenever an icon is painted, so a change of the theme needs no new icons. */
class PluginIconEngine : public QIconEngine {
public:
	explicit PluginIconEngine(const QString &path) : path(path), icon(path) {}

	QIconEngine *clone() const override { return new PluginIconEngine(*this); }
	QString key() const override { return QStringLiteral("RedDragonNodePluginIcon"); }
	bool isNull() override { return icon.isNull(); }

	QSize actualSize(const QSize &size, QIcon::Mode mode, QIcon::State state) override
	{
		return icon.actualSize(size, mode, state);
	}

	void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State state) override
	{
		if (obs_frontend_is_theme_dark()) {
			icon.paint(painter, rect, Qt::AlignCenter, mode, state);
			return;
		}
		const qreal scale = painter->device() ? painter->device()->devicePixelRatio() : 1.0;
		const QPixmap pixmap = LightPixmap(rect.size(), mode, scale);
		const QSize size = pixmap.deviceIndependentSize().toSize();
		painter->drawPixmap(QStyle::alignedRect(Qt::LeftToRight, Qt::AlignCenter, size, rect), pixmap);
	}

	QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
	{
		return scaledPixmap(size, mode, state, 1.0);
	}

	QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state, qreal scale) override
	{
		return obs_frontend_is_theme_dark() ? icon.pixmap(size, scale, mode, state)
						    : LightPixmap(size, mode, scale);
	}

private:
	QPixmap LightPixmap(const QSize &size, QIcon::Mode mode, qreal scale) const
	{
		const QString id = QStringLiteral("reddragonnode-light|%1|%2x%3|%4|%5|%6")
					   .arg(path)
					   .arg(size.width())
					   .arg(size.height())
					   .arg(scale)
					   .arg(mode)
					   .arg(QApplication::palette().cacheKey());
		QPixmap pixmap;
		if (QPixmapCache::find(id, &pixmap))
			return pixmap;

		QFile file(path);
		if (!file.open(QIODevice::ReadOnly))
			return pixmap;
		QByteArray svg = file.readAll();
		svg.replace("#FFFFFF", "#202020");
		QBuffer buffer(&svg);
		QImageReader reader(&buffer, "svg");
		reader.setScaledSize(reader.size().scaled((QSizeF(size) * scale).toSize(), Qt::KeepAspectRatio));
		pixmap = QPixmap::fromImage(reader.read());
		pixmap.setDevicePixelRatio(scale);
		if (mode != QIcon::Normal && !pixmap.isNull()) {
			/* Greyed out or highlighted by the style, as Qt does it */
			QStyleOption option;
			option.palette = QApplication::palette();
			pixmap = QApplication::style()->generatedIconPixmap(mode, pixmap, &option);
		}
		QPixmapCache::insert(id, pixmap);
		return pixmap;
	}

	QString path;
	QIcon icon;
};

QString PluginFilePath(const char *file)
{
	char *path = obs_module_file(file);
	const QString result = QString::fromUtf8(path ? path : "");
	bfree(path);
	return result;
}

QIcon PluginIcon(const char *file)
{
	const QString path = PluginFilePath(file);
	if (path.isEmpty())
		return QIcon();
	/* The plugin's own logo keeps its colours */
	return QByteArray(file).startsWith("icons/") ? QIcon(new PluginIconEngine(path)) : QIcon(path);
}

QString PluginText(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}
