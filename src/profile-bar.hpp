/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#pragma once

class QWidget;

/* One button per OBS profile; a click switches to it, the current one is
 * green. Follows profiles being added, removed and renamed. */
QWidget *CreateProfileBar(QWidget *parent);
