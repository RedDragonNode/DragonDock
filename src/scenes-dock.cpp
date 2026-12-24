/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#include "scenes-dock.hpp"
#include "ask.hpp"
#include "scene-tree.hpp"
#include "layout-manager.hpp"
#include "new-scene-dialog.hpp"
#include "obs-style.hpp"

#include <obs-module.h>
#include <obs-frontend-api.h>

#include <QHBoxLayout>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QToolButton>
#include <QVBoxLayout>

static QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

/* The bin of the OBS sources dock; the active theme brings the icon. It has no
 * margin like our own icons: drawn at its own size (16), in a button as large as
 * the others. */
class BinButton : public QToolButton {
public:
	explicit BinButton(QWidget *parent) : QToolButton(parent)
	{
		/* Only seen with a theme that has no bin */
		setIcon(PluginIcon("icons/remove.svg"));
		ObsStyle::AddClass(this, QStringLiteral("icon-trash"));
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QStylePainter painter(this);
		QStyleOptionToolButton option;
		initStyleOption(&option);
		option.iconSize = QSize(16, 16);
		painter.drawComplexControl(QStyle::CC_ToolButton, option);
	}
};

static QToolButton *SetUp(QToolButton *b, const QString &tip)
{
	b->setIconSize(QSize(18, 18));
	b->setToolTip(tip);
	b->setAutoRaise(true);
	return b;
}

static QToolButton *IconButton(const char *icon, const QString &tip, QWidget *parent)
{
	auto *b = new QToolButton(parent);
	b->setIcon(PluginIcon(icon));
	return SetUp(b, tip);
}

ScenesDock::ScenesDock(QWidget *parent) : QWidget(parent)
{
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(2);

	tree = new SceneTree(this);
	layout->addWidget(tree, 1);

	auto *buttons = new QHBoxLayout();
	buttons->setContentsMargins(4, 2, 4, 4);
	auto *addScene = IconButton("icons/scene-add.svg", T("SceneTree.AddScene"), this);
	auto *addFolder = IconButton("icons/folder-add.svg", T("SceneTree.AddFolder"), this);
	auto *remove = SetUp(new BinButton(this), T("SceneTree.Remove"));
	auto *rename = IconButton("icons/rename.svg", T("Canvas.Rename"), this);
	auto *color = IconButton("icons/palette.svg", T("SceneTree.Color"), this);
	color->setPopupMode(QToolButton::InstantPopup);
	/* No menu arrow next to the icon */
	color->setStyleSheet(QStringLiteral("QToolButton::menu-indicator { image: none; width: 0px; }"));
	auto *colorMenu = new QMenu(color);
	color->setMenu(colorMenu);
	for (QToolButton *b : {addScene, addFolder, remove, rename, color})
		buttons->addWidget(b);
	buttons->addStretch(1);
	layout->addLayout(buttons);

	connect(addScene, &QToolButton::clicked, this, &ScenesDock::AddScene);
	connect(addFolder, &QToolButton::clicked, tree, &SceneTree::AddFolder);
	connect(remove, &QToolButton::clicked, tree, &SceneTree::RemoveSelected);
	connect(rename, &QToolButton::clicked, tree, &SceneTree::RenameSelected);
	connect(colorMenu, &QMenu::aboutToShow, this, [this, colorMenu]() {
		colorMenu->clear();
		tree->FillColorMenu(colorMenu);
	});

	connect(tree, &SceneTree::SceneActivated, this, &ScenesDock::Activate);
	connect(tree, &SceneTree::AddSceneRequested, this, &ScenesDock::AddScene);
	connect(tree, &SceneTree::RenameSceneRequested, this, &ScenesDock::RenameScene);
	connect(tree, &SceneTree::RemoveSceneRequested, this, &ScenesDock::RemoveScene);

	Refresh();
}

QString ScenesDock::Model() const
{
	return tree->Model();
}

void ScenesDock::SetModel(const QString &json)
{
	tree->SetModel(json);
}

void ScenesDock::Refresh()
{
	QList<SceneEntry> entries;
	obs_frontend_source_list list = {};
	obs_frontend_get_scenes(&list);
	for (size_t i = 0; i < list.sources.num; i++) {
		obs_source_t *source = list.sources.array[i];
		entries.append({QString::fromUtf8(obs_source_get_uuid(source)),
				QString::fromUtf8(obs_source_get_name(source))});
	}
	obs_frontend_source_list_free(&list);

	/* In studio mode the preview scene is the one being edited */
	obs_source_t *current = obs_frontend_preview_program_mode_active() ? obs_frontend_get_current_preview_scene()
									   : obs_frontend_get_current_scene();
	const QString currentUuid = current ? QString::fromUtf8(obs_source_get_uuid(current)) : QString();
	obs_source_release(current);

	tree->SetScenes(entries, currentUuid);
}

void ScenesDock::Activate(const QString &uuid)
{
	obs_source_t *scene = obs_get_source_by_uuid(uuid.toUtf8().constData());
	if (!scene)
		return;
	if (obs_frontend_preview_program_mode_active())
		obs_frontend_set_current_preview_scene(scene);
	else
		obs_frontend_set_current_scene(scene);
	obs_source_release(scene);
}

static bool NameTaken(const QString &name)
{
	obs_source_t *existing = obs_get_source_by_name(name.toUtf8().constData());
	obs_source_release(existing);
	return existing != nullptr;
}

void ScenesDock::AddScene()
{
	QString name = T("Canvas.DefaultScene");
	for (int i = 2; NameTaken(name); i++)
		name = T("Canvas.DefaultScene") + QStringLiteral(" %1").arg(i);

	NewSceneDialog dialog(name, tree->Folders(), tree->CurrentFolderId(), {}, this);
	if (dialog.exec() != QDialog::Accepted)
		return;
	name = dialog.Name();
	if (name.isEmpty())
		return;
	if (NameTaken(name)) {
		QMessageBox::warning(this, T("Canvas.AddScene"), T("Canvas.NameExists"));
		return;
	}

	/* OBS adds the new scene to its own scene list as well */
	obs_scene_t *scene = obs_scene_create(name.toUtf8().constData());
	if (!scene)
		return;
	obs_source_t *source = obs_scene_get_source(scene);
	tree->AssignToFolder(QString::fromUtf8(obs_source_get_uuid(source)), dialog.FolderId());
	if (obs_frontend_preview_program_mode_active())
		obs_frontend_set_current_preview_scene(source);
	else
		obs_frontend_set_current_scene(source);
	obs_scene_release(scene);
}

void ScenesDock::RenameScene(const QString &uuid)
{
	obs_source_t *scene = obs_get_source_by_uuid(uuid.toUtf8().constData());
	if (!scene)
		return;
	const QString oldName = QString::fromUtf8(obs_source_get_name(scene));
	bool ok = false;
	const QString name =
		QInputDialog::getText(this, T("Canvas.Rename"), T("Canvas.SceneName"), QLineEdit::Normal, oldName, &ok)
			.trimmed();
	if (ok && !name.isEmpty() && name != oldName) {
		if (NameTaken(name))
			QMessageBox::warning(this, T("Canvas.Rename"), T("Canvas.NameExists"));
		else
			obs_source_set_name(scene, name.toUtf8().constData());
	}
	obs_source_release(scene);
}

void ScenesDock::RemoveScene(const QString &uuid)
{
	obs_source_t *scene = obs_get_source_by_uuid(uuid.toUtf8().constData());
	if (!scene)
		return;
	const QString name = QString::fromUtf8(obs_source_get_name(scene));

	/* OBS always needs one scene */
	obs_frontend_source_list list = {};
	obs_frontend_get_scenes(&list);
	const size_t count = list.sources.num;
	obs_frontend_source_list_free(&list);
	if (count <= 1) {
		QMessageBox::information(this, T("Canvas.RemoveScene"), T("SceneTree.LastScene"));
		obs_source_release(scene);
		return;
	}

	if (AskYesNo(this, T("Canvas.RemoveScene"), T("Canvas.RemoveSceneText").arg(name)))
		obs_source_remove(scene);
	obs_source_release(scene);
}
