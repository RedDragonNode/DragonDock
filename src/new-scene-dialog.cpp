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
#include <QPainter>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include <algorithm>

static QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

enum FolderRoles { NameRole = Qt::UserRole + 1, DepthRole };

/* The open list shows the folders like the tree does: only the name, indented
 * by level. The closed box shows the whole path. */
class FolderDelegate : public QStyledItemDelegate {
public:
	using QStyledItemDelegate::QStyledItemDelegate;

protected:
	void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override
	{
		QStyledItemDelegate::initStyleOption(option, index);
		const QString name = index.data(NameRole).toString();
		if (name.isEmpty())
			return;
		option->text = name;
		const int indent = 16 * index.data(DepthRole).toInt();
		if (indent <= 0)
			return;
		/* An icon with free space on its left moves icon and text, but not
		 * the background of the row */
		const QSize size = option->decorationSize;
		const qreal ratio = option->widget ? option->widget->devicePixelRatioF() : 1.0;
		const QSize wide(size.width() + indent, size.height());
		QPixmap pixmap(wide * ratio);
		pixmap.setDevicePixelRatio(ratio);
		pixmap.fill(Qt::transparent);
		QPainter painter(&pixmap);
		option->icon.paint(&painter, QRect(QPoint(indent, 0), size));
		painter.end();
		option->icon = QIcon(pixmap);
		option->decorationSize = wide;
	}
};

static QComboBox *FolderBox(const QList<FolderEntry> &folders, const QString &defaultFolder, QWidget *parent)
{
	auto *box = new QComboBox(parent);
	box->addItem(T("NewScene.NoFolder"), QString());
	for (const FolderEntry &f : folders) {
		box->addItem(PluginIcon("icons/folder.svg"), f.label, f.id);
		box->setItemData(box->count() - 1, f.name, NameRole);
		box->setItemData(box->count() - 1, f.depth, DepthRole);
	}
	box->setItemDelegate(new FolderDelegate(box));
	box->setCurrentIndex(std::max(0, box->findData(defaultFolder)));
	box->setEnabled(!folders.isEmpty());
	return box;
}

/* OK and Cancel; no OK without a name */
static void AddButtons(QDialog *dialog, QVBoxLayout *layout, QLineEdit *name)
{
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
	layout->addWidget(buttons);
	QObject::connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
	QObject::connect(name, &QLineEdit::textChanged, dialog, [buttons](const QString &text) {
		buttons->button(QDialogButtonBox::Ok)->setEnabled(!text.trimmed().isEmpty());
	});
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

	folder = FolderBox(folders, defaultFolder, this);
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

	AddButtons(this, layout, name);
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

NewFolderDialog::NewFolderDialog(const QString &defaultName, const QList<FolderEntry> &folders,
				 const QString &defaultFolder, QWidget *parent)
	: QDialog(parent)
{
	setWindowTitle(T("NewFolder.Title"));
	setMinimumWidth(420);

	auto *layout = new QVBoxLayout(this);
	auto *form = new QFormLayout();

	name = new QLineEdit(defaultName, this);
	name->selectAll();
	form->addRow(T("NewFolder.Name"), name);

	folder = FolderBox(folders, defaultFolder, this);
	form->addRow(T("NewFolder.Parent"), folder);
	layout->addLayout(form);

	AddButtons(this, layout, name);
}

QString NewFolderDialog::Name() const
{
	return name->text().trimmed();
}

QString NewFolderDialog::FolderId() const
{
	return folder->currentData().toString();
}
