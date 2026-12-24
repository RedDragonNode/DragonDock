/*
RedDragonNode common code for OBS Studio plugins (DragonCast, DragonDock)
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#pragma once

#include <QIcon>
#include <QString>

/* A file of the plugin's data folder (obs_module_file), empty if missing */
QString PluginFilePath(const char *file);
/* An icon of the plugin's data folder, like "icons/rename.svg". Its white
 * (#FFFFFF) turns dark with a light OBS theme; #FFF always stays white. */
QIcon PluginIcon(const char *file);
/* A text of the plugin's locale (obs_module_text) */
QString PluginText(const char *key);
