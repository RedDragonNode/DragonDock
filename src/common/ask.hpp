/*
RedDragonNode common code for OBS Studio plugins (DragonCast, DragonDock)
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#pragma once

class QString;
class QWidget;

/* A yes/no question with the buttons in the OBS language ("Ja" / "Nein");
 * Qt's own Yes/No stay English inside OBS. True for yes. */
bool AskYesNo(QWidget *parent, const QString &title, const QString &text);
