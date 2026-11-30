/*
RedDragonNode common code for OBS Studio plugins (DragonCast, DragonDock)
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#include "plugin-file.hpp"

#include <obs-module.h>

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
	return path.isEmpty() ? QIcon() : QIcon(path);
}

QString PluginText(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}
