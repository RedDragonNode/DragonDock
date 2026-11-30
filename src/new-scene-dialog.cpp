/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#include "new-scene-dialog.hpp"
#include "layout-manager.hpp"

#include <obs-module.h>

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

static QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

NewSceneDialog::NewSceneDialog(const QString &defaultName, const QList<FolderEntry> &folders,
			       const QString &defaultFolder, const QList<SceneEntry> &obsScenes, QWidget *parent)
	: QDialog(parent)
{
	setWindowTitle(T("Canvas.AddScene"));
	setMinimumWidth(420);

	auto *layout = new QVBoxLayout(this);
	auto *form = new QFormLayout();

	name = new QLineEdit(defaultName, this);
	name->selectAll();
	form->addRow(T("Canvas.SceneName"), name);

	folder = new QComboBox(this);
	folder->addItem(T("NewScene.NoFolder"), QString());
	for (const FolderEntry &f : folders)
		folder->addItem(PluginIcon("icons/folder.svg"), f.label, f.id);
	folder->setCurrentIndex(std::max(0, folder->findData(defaultFolder)));
	folder->setEnabled(!folders.isEmpty());
	form->addRow(T("NewScene.Folder"), folder);

	/* Only for canvas scenes: switch along with an OBS scene */
	if (!obsScenes.isEmpty()) {
		link = new QComboBox(this);
		link->addItem(T("NewScene.NoLink"), QString());
		for (const SceneEntry &s : obsScenes)
			link->addItem(s.name, s.uuid);
		link->setToolTip(T("Link.Tip"));
		form->addRow(T("NewScene.Link"), link);
	}
	layout->addLayout(form);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	layout->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	connect(name, &QLineEdit::textChanged, this, [buttons](const QString &text) {
		buttons->button(QDialogButtonBox::Ok)->setEnabled(!text.trimmed().isEmpty());
	});
}

QString NewSceneDialog::Name() const
{
	return name->text().trimmed();
}

QString NewSceneDialog::FolderId() const
{
	return folder->currentData().toString();
}

QString NewSceneDialog::LinkedScene() const
{
	return link ? link->currentData().toString() : QString();
}
