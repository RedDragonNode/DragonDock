/*
RedDragonNode common code for OBS Studio plugins (DragonCast, DragonDock)
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#include "ask.hpp"

#include <obs-module.h>

#include <QMessageBox>
#include <QPushButton>

bool AskYesNo(QWidget *parent, const QString &title, const QString &text)
{
	QMessageBox box(QMessageBox::Question, title, text, QMessageBox::NoButton, parent);
	QPushButton *yes = box.addButton(QString::fromUtf8(obs_module_text("Common.Yes")), QMessageBox::YesRole);
	QPushButton *no = box.addButton(QString::fromUtf8(obs_module_text("Common.No")), QMessageBox::NoRole);
	box.setDefaultButton(no);
	box.setEscapeButton(no);
	box.exec();
	return box.clickedButton() == yes;
}
