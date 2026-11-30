/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#include "profile-bar.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/bmem.h>

#include <QLayout>
#include <QPointer>
#include <QPushButton>
#include <QStringList>
#include <QTimer>
#include <QWidget>

#include <algorithm>

static QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

namespace {

/* Lays the buttons out in rows, wrapping when the page is too narrow */
class FlowLayout : public QLayout {
public:
	explicit FlowLayout(QWidget *parent) : QLayout(parent) { setContentsMargins(0, 0, 0, 0); }
	~FlowLayout() override
	{
		while (QLayoutItem *item = takeAt(0))
			delete item;
	}

	void addItem(QLayoutItem *item) override { items.append(item); }
	int count() const override { return items.size(); }
	QLayoutItem *itemAt(int i) const override { return items.value(i); }
	QLayoutItem *takeAt(int i) override { return i >= 0 && i < items.size() ? items.takeAt(i) : nullptr; }
	Qt::Orientations expandingDirections() const override { return {}; }
	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int width) const override { return Arrange(QRect(0, 0, width, 0), false); }
	void setGeometry(const QRect &rect) override
	{
		QLayout::setGeometry(rect);
		Arrange(rect, true);
	}
	QSize sizeHint() const override { return minimumSize(); }
	QSize minimumSize() const override
	{
		QSize size;
		for (QLayoutItem *item : items)
			size = size.expandedTo(item->minimumSize());
		return size;
	}

private:
	int Arrange(const QRect &rect, bool apply) const
	{
		const int gap = 6;
		int x = rect.x(), y = rect.y(), rowHeight = 0;
		for (QLayoutItem *item : items) {
			const QSize hint = item->sizeHint();
			if (x + hint.width() > rect.right() + 1 && x > rect.x()) {
				x = rect.x();
				y += rowHeight + gap;
				rowHeight = 0;
			}
			if (apply)
				item->setGeometry(QRect(QPoint(x, y), hint));
			x += hint.width() + gap;
			rowHeight = std::max(rowHeight, hint.height());
		}
		return y + rowHeight - rect.y();
	}

	QList<QLayoutItem *> items;
};

class ProfileBar : public QWidget {
public:
	explicit ProfileBar(QWidget *parent) : QWidget(parent)
	{
		flow = new FlowLayout(this);
		obs_frontend_add_event_callback(OnEvent, this);
		Rebuild();
	}
	~ProfileBar() override { obs_frontend_remove_event_callback(OnEvent, this); }

private:
	static void OnEvent(enum obs_frontend_event event, void *data)
	{
		auto *bar = static_cast<ProfileBar *>(data);
		switch (event) {
		case OBS_FRONTEND_EVENT_PROFILE_CHANGED:
		case OBS_FRONTEND_EVENT_PROFILE_LIST_CHANGED:
		case OBS_FRONTEND_EVENT_PROFILE_RENAMED:
			/* The list is not final while OBS is still in its handler */
			QTimer::singleShot(0, bar, [bar]() { bar->Rebuild(); });
			break;
		case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		case OBS_FRONTEND_EVENT_RECORDING_STARTED:
		case OBS_FRONTEND_EVENT_RECORDING_STOPPED:
		case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTED:
		case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STOPPED:
		case OBS_FRONTEND_EVENT_VIRTUALCAM_STARTED:
		case OBS_FRONTEND_EVENT_VIRTUALCAM_STOPPED:
			QTimer::singleShot(0, bar, [bar]() { bar->UpdateEnabled(); });
			break;
		default:
			break;
		}
	}

	/* OBS itself does not change the profile while its outputs run */
	static bool OutputsActive()
	{
		return obs_frontend_streaming_active() || obs_frontend_recording_active() ||
		       obs_frontend_replay_buffer_active() || obs_frontend_virtualcam_active();
	}

	void Rebuild()
	{
		QStringList names;
		if (char **list = obs_frontend_get_profiles()) {
			for (char **p = list; *p; p++)
				names << QString::fromUtf8(*p);
			bfree(list);
		}
		char *cur = obs_frontend_get_current_profile();
		const QString current = QString::fromUtf8(cur ? cur : "");
		bfree(cur);

		for (QPushButton *b : buttons)
			delete b;
		buttons.clear();

		for (const QString &name : names) {
			auto *button = new QPushButton(name, this);
			const bool active = name == current;
			button->setProperty("dragondockActive", active);
			if (active)
				button->setStyleSheet(QStringLiteral(
					"QPushButton { background-color: #2e8b3d; color: white; font-weight: bold;"
					" border: 1px solid #1f6b2c; border-radius: 4px; padding: 4px 12px; }"));
			connect(button, &QPushButton::clicked, this, [this, name]() {
				char *now = obs_frontend_get_current_profile();
				const bool same = now && name == QString::fromUtf8(now);
				bfree(now);
				if (same || OutputsActive())
					return;
				obs_frontend_set_current_profile(name.toUtf8().constData());
			});
			flow->addWidget(button);
			buttons.append(button);
		}
		UpdateEnabled();
		updateGeometry();
	}

	void UpdateEnabled()
	{
		const bool locked = OutputsActive();
		for (QPushButton *b : buttons) {
			const bool active = b->property("dragondockActive").toBool();
			b->setEnabled(active || !locked);
			b->setToolTip(active ? T("Profiles.Current")
					     : (locked ? T("Profiles.Locked") : T("Profiles.Switch")));
		}
	}

	FlowLayout *flow;
	QList<QPushButton *> buttons;
};

} // namespace

QWidget *CreateProfileBar(QWidget *parent)
{
	return new ProfileBar(parent);
}
