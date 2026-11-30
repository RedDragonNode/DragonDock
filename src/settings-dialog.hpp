/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#pragma once

#include "theme-manager.hpp"

#include <QDialog>

class QListWidget;
class QPushButton;
class QLabel;
class QCheckBox;
class QComboBox;

/* Tools -> DragonDock Settings (or the gear button of the layout bar):
 * dock layouts and, when no other RedDragonNode plugin does it, the design
 * of the RedDragon theme. */
class SettingsDialog : public QDialog {
	Q_OBJECT

public:
	enum Page { LayoutsPage = 0, DesignPage = 1 };

	/* The one open dialog (created on first use) */
	static void Open(int page = LayoutsPage);

	void ShowPage(int page);

protected:
	void showEvent(QShowEvent *event) override;

private:
	explicit SettingsDialog(QWidget *parent);

	QWidget *CreateDesignPage();
	QWidget *CreateLayoutsPage();

	void SetColors(const ThemeColors &colors);
	void UpdateDesignPage();

	void RefreshLayouts();
	void UpdateLayoutButtons();

	QListWidget *nav;

	ThemeColors colors;
	QPushButton *accentButton = nullptr;
	QPushButton *backgroundButton = nullptr;
	QPushButton *textButton = nullptr;
	QLabel *designStatus = nullptr;

	QListWidget *layoutList;
	QPushButton *layoutApply;
	QPushButton *layoutOverwrite;
	QPushButton *layoutRename;
	QPushButton *layoutDelete;
	QPushButton *layoutUp;
	QPushButton *layoutDown;
	QCheckBox *layoutBarVisible;
	QComboBox *layoutBarPosition;
	QComboBox *layoutIcon;

	bool centered = false;
};
