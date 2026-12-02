/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#include "settings-dialog.hpp"
#include "ask.hpp"
#include "dock-layout-editor.hpp"
#include "integration.hpp"
#include "layout-manager.hpp"
#include "profile-bar.hpp"

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <plugin-support.h>

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMainWindow>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <algorithm>

static QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

static QString Sep()
{
	return QStringLiteral(" ") + QChar(0x00B7) + QStringLiteral(" ");
}

static QLabel *PageTitle(const QString &text, QWidget *parent)
{
	auto *label = new QLabel(text, parent);
	QFont f = label->font();
	f.setBold(true);
	f.setPointSizeF(f.pointSizeF() * 1.25);
	label->setFont(f);
	return label;
}

static QPointer<SettingsDialog> openDialog;

void SettingsDialog::Open(int page)
{
	if (!openDialog)
		openDialog = new SettingsDialog(static_cast<QWidget *>(obs_frontend_get_main_window()));
	openDialog->ShowPage(page);
	openDialog->show();
	openDialog->raise();
	openDialog->activateWindow();
}

SettingsDialog::SettingsDialog(QWidget *parent) : QDialog(parent)
{
	setWindowTitle(T("Settings.Title"));
	setWindowIcon(PluginIcon("icon.svg"));
	setAttribute(Qt::WA_DeleteOnClose);
	resize(900, 760);

	auto *layout = new QVBoxLayout(this);
	auto *body = new QHBoxLayout();

	nav = new QListWidget(this);
	const struct {
		const char *title;
		int page;
	} entries[] = {{"Settings.Layouts", LayoutsPage}, {"Settings.Design", DesignPage}};
	for (const auto &e : entries) {
		auto *item = new QListWidgetItem(T(e.title), nav);
		item->setData(Qt::UserRole, e.page);
	}
	nav->setFixedWidth(170);
	QFont navFont = nav->font();
	navFont.setPointSizeF(navFont.pointSizeF() * 1.1);
	nav->setFont(navFont);
	nav->setSpacing(3);

	auto *stack = new QStackedWidget(this);
	stack->addWidget(CreateLayoutsPage());
	stack->addWidget(CreateDesignPage());

	body->addWidget(nav);
	body->addWidget(stack, 1);
	layout->addLayout(body, 1);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
	layout->addWidget(buttons);

	/* Copyright and licence, as GPL v2 section 2c asks of interactive programs */
	auto *copyright = new QLabel(T("Footer.Copyright").arg(QString::fromUtf8(PLUGIN_VERSION)), this);
	copyright->setEnabled(false);
	copyright->setAlignment(Qt::AlignCenter);
	layout->addWidget(copyright);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);

	connect(nav, &QListWidget::currentRowChanged, this, [this, stack](int row) {
		const int page = row >= 0 ? nav->item(row)->data(Qt::UserRole).toInt() : 0;
		/* The OBS theme may have been changed in the meantime */
		if (page == DesignPage)
			UpdateDesignPage();
		stack->setCurrentIndex(page);
	});
	ShowPage(LayoutsPage);
}

void SettingsDialog::ShowPage(int page)
{
	for (int row = 0; row < nav->count(); row++)
		if (nav->item(row)->data(Qt::UserRole).toInt() == page)
			nav->setCurrentRow(row);
}

void SettingsDialog::showEvent(QShowEvent *event)
{
	QDialog::showEvent(event);
	if (centered)
		return;
	centered = true;

	QScreen *screen = parentWidget() ? parentWidget()->screen() : QGuiApplication::primaryScreen();
	if (!screen)
		return;
	const QRect avail = screen->availableGeometry();
	const QSize frame = frameGeometry().size() - size();
	resize(std::min(width(), avail.width() - frame.width()), std::min(height(), avail.height() - frame.height()));
	QRect g = frameGeometry();
	g.moveCenter(avail.center());
	move(g.topLeft());
}

/* ------------------------------------------------------------------------- */

QWidget *SettingsDialog::CreateDesignPage()
{
	auto *page = new QWidget(this);
	auto *layout = new QVBoxLayout(page);
	layout->setContentsMargins(8, 0, 0, 0);
	layout->addWidget(PageTitle(T("Settings.Design"), page));

	auto *hint = new QLabel(T("Theme.Hint"), page);
	hint->setWordWrap(true);
	layout->addWidget(hint);

	designStatus = new QLabel(page);
	designStatus->setWordWrap(true);
	layout->addWidget(designStatus);

	/* Presets = the shipped styles */
	auto *presets = new QHBoxLayout();
	presets->addWidget(new QLabel(T("Theme.Presets"), page));
	struct Preset {
		const char *key;
		QColor accent;
		QColor background;
	};
	const Preset list[] = {
		{"Theme.PresetRed", QColor(0xB3, 0x17, 0x2D), QColor(0x18, 0x13, 0x15)},
		{"Theme.PresetEmber", QColor(0xCC, 0x46, 0x14), QColor(0x18, 0x13, 0x15)},
		{"Theme.PresetNight", QColor(0xB3, 0x17, 0x2D), QColor(0x0E, 0x0E, 0x10)},
		{"Theme.PresetPurple", QColor(0x7A, 0x2C, 0xC9), QColor(0x15, 0x12, 0x1A)},
	};
	for (const Preset &preset : list) {
		auto *button = new QPushButton(T(preset.key), page);
		const QColor accent = preset.accent;
		const QColor background = preset.background;
		connect(button, &QPushButton::clicked, this, [this, accent, background]() {
			ThemeColors c;
			c.accent = accent;
			c.background = background;
			SetColors(c);
		});
		presets->addWidget(button);
	}
	presets->addStretch(1);
	layout->addLayout(presets);

	auto *form = new QFormLayout();
	auto colorButton = [this, page, form](const char *label, QColor ThemeColors::*member) {
		auto *button = new QPushButton(page);
		button->setMinimumWidth(160);
		connect(button, &QPushButton::clicked, this, [this, label, member]() {
			const QColor color = QColorDialog::getColor(colors.*member, this, T(label));
			if (!color.isValid())
				return;
			ThemeColors c = colors;
			c.*member = color;
			SetColors(c);
		});
		form->addRow(T(label), button);
		return button;
	};
	accentButton = colorButton("Theme.Accent", &ThemeColors::accent);
	backgroundButton = colorButton("Theme.Background", &ThemeColors::background);
	textButton = colorButton("Theme.Text", &ThemeColors::text);
	layout->addLayout(form);

	auto *dockNote = new QLabel(T("Theme.DockNote"), page);
	dockNote->setWordWrap(true);
	layout->addWidget(dockNote);
	layout->addStretch(1);

	colors = ThemeManager::LoadColors();
	UpdateDesignPage();
	return page;
}

void SettingsDialog::SetColors(const ThemeColors &newColors)
{
	colors = newColors;
	ThemeManager::ApplyColors(colors);
	UpdateDesignPage();
}

void SettingsDialog::UpdateDesignPage()
{
	if (!designStatus)
		return;
	auto paint = [](QPushButton *button, const QColor &color) {
		const QColor textColor = color.lightnessF() < 0.55 ? Qt::white : Qt::black;
		button->setText(color.name().toUpper());
		button->setStyleSheet(QStringLiteral("QPushButton { background: %1; color: %2; border: 1px solid %2; }")
					      .arg(color.name(), textColor.name()));
	};
	paint(accentButton, colors.accent);
	paint(backgroundButton, colors.background);
	paint(textButton, colors.text);

	if (ThemeManager::CustomStyleActive())
		designStatus->setText(T("Theme.StatusCustom"));
	else if (ThemeManager::RedDragonActive())
		designStatus->setText(T("Theme.StatusOtherStyle"));
	else
		designStatus->setText(T("Theme.StatusInactive"));
}

/* ------------------------------------------------------------------------- */

QWidget *SettingsDialog::CreateLayoutsPage()
{
	auto *page = new QWidget(this);
	auto *layout = new QVBoxLayout(page);
	layout->setContentsMargins(8, 0, 0, 0);
	layout->addWidget(PageTitle(T("Settings.Layouts"), page));

	auto *hint = new QLabel(T("Layouts.Hint"), page);
	hint->setWordWrap(true);
	layout->addWidget(hint);

	/* Layouts can be bound to a profile: switch profiles right here */
	layout->addWidget(CreateProfileBar(page));

	auto *row = new QHBoxLayout();
	layoutList = new QListWidget(page);
	layoutList->setSpacing(2);
	row->addWidget(layoutList, 1);

	auto *buttons = new QVBoxLayout();
	auto *add = new QPushButton(T("Layouts.SaveCurrent"), page);
	layoutApply = new QPushButton(T("Layouts.Apply"), page);
	layoutOverwrite = new QPushButton(T("Layouts.Overwrite"), page);
	layoutRename = new QPushButton(T("Canvas.Rename"), page);
	layoutDelete = new QPushButton(T("Delete"), page);
	layoutUp = new QPushButton(T("Canvas.MoveUp"), page);
	layoutDown = new QPushButton(T("Canvas.MoveDown"), page);
	auto *editor = new QPushButton(T("Layouts.OpenEditor"), page);
	for (QPushButton *b : {add, layoutApply, layoutOverwrite, layoutRename, layoutDelete})
		buttons->addWidget(b);
	buttons->addSpacing(12);
	buttons->addWidget(layoutUp);
	buttons->addWidget(layoutDown);
	buttons->addSpacing(12);
	buttons->addWidget(editor);
	buttons->addStretch(1);
	row->addLayout(buttons);
	layout->addLayout(row, 1);

	auto *iconRow = new QHBoxLayout();
	iconRow->addWidget(new QLabel(T("Layouts.Icon"), page));
	layoutIcon = new QComboBox(page);
	layoutIcon->setIconSize(QSize(20, 20));
	for (const QString &id : LayoutIconIds())
		layoutIcon->addItem(LayoutIcon(id), T(QStringLiteral("Layouts.Icon.%1").arg(id).toUtf8().constData()),
				    id);
	iconRow->addWidget(layoutIcon);
	iconRow->addStretch(1);
	layout->addLayout(iconRow);

	auto *barRow = new QHBoxLayout();
	layoutBarVisible = new QCheckBox(T("Layouts.ShowBar"), page);
	layoutBarPosition = new QComboBox(page);
	layoutBarPosition->addItem(T("Layouts.Top"), (int)Qt::TopToolBarArea);
	layoutBarPosition->addItem(T("Layouts.Bottom"), (int)Qt::BottomToolBarArea);
	layoutBarPosition->addItem(T("Layouts.Left"), (int)Qt::LeftToolBarArea);
	layoutBarPosition->addItem(T("Layouts.Right"), (int)Qt::RightToolBarArea);
	barRow->addWidget(layoutBarVisible);
	barRow->addSpacing(12);
	barRow->addWidget(new QLabel(T("Layouts.Position"), page));
	barRow->addWidget(layoutBarPosition);
	barRow->addStretch(1);
	layout->addLayout(barRow);

	LayoutManager *manager = LayoutManager::Instance();
	auto index = [this]() {
		return layoutList->currentRow();
	};

	connect(add, &QPushButton::clicked, this, [this, manager]() {
		bool ok = false;
		const QString name = QInputDialog::getText(this, T("Layouts.SaveCurrent"), T("Layouts.Name"),
							   QLineEdit::Normal, QString(), &ok);
		if (ok && !name.trimmed().isEmpty() && !manager->Add(name))
			QMessageBox::warning(this, T("Layouts.SaveCurrent"), T("Layouts.NameExists"));
	});
	connect(layoutApply, &QPushButton::clicked, this,
		[this, manager, index]() { manager->RequestApply(index(), this); });
	connect(layoutList, &QListWidget::itemDoubleClicked, this,
		[this, manager, index]() { manager->RequestApply(index(), this); });
	connect(layoutOverwrite, &QPushButton::clicked, this, [this, manager, index]() {
		const int i = index();
		if (i < 0)
			return;
		if (AskYesNo(this, T("Layouts.Overwrite"), T("Layouts.OverwriteText").arg(manager->Layouts()[i].name)))
			manager->Overwrite(i);
	});
	connect(layoutRename, &QPushButton::clicked, this, [this, manager, index]() {
		const int i = index();
		if (i < 0)
			return;
		bool ok = false;
		const QString name = QInputDialog::getText(this, T("Canvas.Rename"), T("Layouts.Name"),
							   QLineEdit::Normal, manager->Layouts()[i].name, &ok);
		if (ok && !name.trimmed().isEmpty() && !manager->Rename(i, name))
			QMessageBox::warning(this, T("Canvas.Rename"), T("Layouts.NameExists"));
	});
	connect(layoutDelete, &QPushButton::clicked, this, [this, manager, index]() {
		const int i = index();
		if (i < 0)
			return;
		if (AskYesNo(this, T("Layouts.DeleteTitle"), T("Layouts.DeleteText").arg(manager->Layouts()[i].name)))
			manager->Remove(i);
	});
	connect(layoutUp, &QPushButton::clicked, this, [this, manager, index]() {
		const int i = index();
		manager->Move(i, -1);
		layoutList->setCurrentRow(i - 1);
	});
	connect(layoutDown, &QPushButton::clicked, this, [this, manager, index]() {
		const int i = index();
		manager->Move(i, 1);
		layoutList->setCurrentRow(i + 1);
	});
	connect(editor, &QPushButton::clicked, this,
		[]() { OpenDockLayoutEditor(static_cast<QMainWindow *>(obs_frontend_get_main_window())); });
	connect(layoutList, &QListWidget::currentRowChanged, this, &SettingsDialog::UpdateLayoutButtons);
	connect(layoutList, &QListWidget::itemChanged, this, [this, manager](QListWidgetItem *item) {
		manager->SetShowInBar(layoutList->row(item), item->checkState() == Qt::Checked);
	});
	connect(layoutBarVisible, &QCheckBox::toggled, manager, &LayoutManager::SetBarVisible);
	connect(layoutBarPosition, &QComboBox::currentIndexChanged, this, [this, manager](int) {
		manager->SetBarArea((Qt::ToolBarArea)layoutBarPosition->currentData().toInt());
	});
	connect(layoutIcon, &QComboBox::currentIndexChanged, this, [this, manager, index](int) {
		if (index() >= 0)
			manager->SetIcon(index(), layoutIcon->currentData().toString());
	});
	connect(manager, &LayoutManager::Changed, this, &SettingsDialog::RefreshLayouts);

	RefreshLayouts();
	return page;
}

void SettingsDialog::RefreshLayouts()
{
	LayoutManager *manager = LayoutManager::Instance();
	const int selected = layoutList->currentRow();

	/* No itemChanged while the items are built (an unset check box would
	 * otherwise switch "show in bar" off) */
	layoutList->blockSignals(true);
	layoutList->clear();
	const QList<DockLayout> layouts = manager->Layouts();
	for (const DockLayout &l : layouts) {
		auto *item = new QListWidgetItem(LayoutIcon(l.icon), l.name, layoutList);
		/* Check box: shown in the layout bar (always for "Live" and "Bauen") */
		if (l.builtin.isEmpty())
			item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
		else
			item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
		item->setCheckState(l.showInBar ? Qt::Checked : Qt::Unchecked);
		item->setToolTip(l.builtin.isEmpty() ? T("Layouts.ShowInBarTip") : T("Layouts.BuiltinTip"));
		if (l.name == manager->Active()) {
			item->setText(l.name + Sep() + T("Layouts.Active"));
			QFont f = item->font();
			f.setBold(true);
			item->setFont(f);
		}
	}
	layoutList->setCurrentRow(std::min(std::max(selected, layouts.isEmpty() ? -1 : 0), (int)layouts.size() - 1));
	layoutList->blockSignals(false);

	layoutBarVisible->blockSignals(true);
	layoutBarVisible->setChecked(manager->BarVisible());
	layoutBarVisible->blockSignals(false);
	layoutBarPosition->blockSignals(true);
	layoutBarPosition->setCurrentIndex(std::max(0, layoutBarPosition->findData((int)manager->BarArea())));
	layoutBarPosition->blockSignals(false);

	UpdateLayoutButtons();
}

void SettingsDialog::UpdateLayoutButtons()
{
	const int i = layoutList->currentRow();
	const bool has = i >= 0;
	layoutApply->setEnabled(has);
	layoutOverwrite->setEnabled(has);
	const bool builtin = has && !LayoutManager::Instance()->Layouts()[i].builtin.isEmpty();
	layoutRename->setEnabled(has && !builtin);
	layoutDelete->setEnabled(has && !builtin);
	layoutDelete->setToolTip(builtin ? T("Layouts.BuiltinTip") : QString());
	layoutRename->setToolTip(builtin ? T("Layouts.BuiltinTip") : QString());
	layoutUp->setEnabled(has && i > 0);
	layoutDown->setEnabled(has && i < layoutList->count() - 1);

	layoutIcon->setEnabled(has && !builtin);
	layoutIcon->setToolTip(builtin ? T("Layouts.BuiltinTip") : QString());
	layoutIcon->blockSignals(true);
	if (has)
		layoutIcon->setCurrentIndex(
			std::max(0, layoutIcon->findData(LayoutManager::Instance()->Layouts()[i].icon)));
	layoutIcon->blockSignals(false);
}
