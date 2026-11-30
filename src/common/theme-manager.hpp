/*
RedDragonNode common code for OBS Studio plugins (DragonCast, DragonDock)
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#pragma once

#include <QColor>
#include <QString>

/* The plugin's OBS theme "RedDragon". Its files are copied to the user's
 * themes folder; the style "Eigener Stil" (custom) is generated from the
 * colours chosen on the plugin's Design settings page. Each plugin keeps
 * its colours in its own config folder (theme.json); if it has none yet it
 * reads DragonCast's. Only DragonDock writes the theme files: see
 * docs/integration.md. */
struct ThemeColors {
	QColor accent = QColor(0xB3, 0x17, 0x2D);
	QColor background = QColor(0x18, 0x13, 0x15);
	QColor text = QColor(0xFF, 0xFF, 0xFF);
};

namespace ThemeManager {

/* Copies the theme files and writes the custom style (at module load) */
void Install();

ThemeColors LoadColors();
void SaveColors(const ThemeColors &colors);

/* Writes the custom style and reloads the theme when RedDragon is in use */
void ApplyColors(const ThemeColors &colors);

/* True if OBS currently uses the RedDragon theme / its custom style */
bool RedDragonActive();
bool CustomStyleActive();

} // namespace ThemeManager
