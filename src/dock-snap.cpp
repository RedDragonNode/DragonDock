/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#include "dock-snap.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/config-file.h>

#include <QAbstractNativeEventFilter>
#include <QAction>
#include <QApplication>
#include <QChildEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QCursor>
#include <QDataStream>
#include <QLineEdit>
#include <QCompleter>
#include <QContextMenuEvent>
#include <QDockWidget>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLayout>
#include <QMainWindow>
#include <QMenu>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QScreen>
#include <QTabBar>
#include <QTimer>
#include <QVBoxLayout>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include <algorithm>
#include <functional>
#include <utility>

static QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

static const QColor kAccent(0xD9, 0x2E, 0x45);

static QString ZoneName(DockSnap::Zone zone)
{
	switch (zone) {
	case DockSnap::LeftFull:
		return T("Snap.LeftFull");
	case DockSnap::LeftTop:
		return T("Snap.LeftTop");
	case DockSnap::LeftBottom:
		return T("Snap.LeftBottom");
	case DockSnap::RightFull:
		return T("Snap.RightFull");
	case DockSnap::RightTop:
		return T("Snap.RightTop");
	case DockSnap::RightBottom:
		return T("Snap.RightBottom");
	case DockSnap::BottomFull:
		return T("Snap.BottomFull");
	case DockSnap::BottomLeft:
		return T("Snap.BottomLeft");
	case DockSnap::BottomMiddle:
		return T("Snap.BottomMiddle");
	case DockSnap::BottomRight:
		return T("Snap.BottomRight");
	case DockSnap::TopFull:
		return T("Snap.TopFull");
	case DockSnap::Floating:
		return T("Snap.Floating");
	}
	return QString();
}

/* ------------------------------------------------------------------------- */
/* One picture of the OBS window with clickable fields                      */

namespace {

struct TileZone {
	QRectF rect; /* relative to the inner area, 0..1 */
	DockSnap::Zone zone;
	/* Monitor templates: the field's name (the rect is the part of the screen) */
	QString name = QString();
};

class SnapTile : public QWidget {
public:
	SnapTile(const QRectF &preview, const QList<TileZone> &zones, QWidget *parent)
		: QWidget(parent),
		  preview(preview),
		  zones(zones)
	{
		setFixedSize(124, 82);
		setMouseTracking(true);
		setCursor(Qt::PointingHandCursor);
	}

	std::function<void(const TileZone &)> onClick;
	std::function<void(const QString &)> onHover;

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);

		/* The OBS window */
		const QRectF frame = QRectF(rect()).adjusted(1, 1, -1, -1);
		p.setPen(QPen(QColor(255, 255, 255, hoverIndex >= 0 ? 90 : 45), 1));
		p.setBrush(QColor(30, 30, 30));
		p.drawRoundedRect(frame, 8, 8);

		/* The preview in the middle: not a field */
		if (!preview.isEmpty()) {
			p.setPen(Qt::NoPen);
			p.setBrush(QColor(255, 255, 255, 16));
			p.drawRoundedRect(Map(preview), 4, 4);
		}

		for (int i = 0; i < zones.size(); i++) {
			const bool hover = i == hoverIndex;
			p.setPen(QPen(hover ? kAccent.lighter(130) : QColor(255, 255, 255, 70), 1));
			p.setBrush(hover ? kAccent : QColor(255, 255, 255, 38));
			p.drawRoundedRect(ZoneRect(zones[i]), 4, 4);
		}
	}

	void mouseMoveEvent(QMouseEvent *event) override
	{
		int index = -1;
		for (int i = 0; i < zones.size(); i++)
			if (ZoneRect(zones[i]).contains(event->position()))
				index = i;
		if (index != hoverIndex) {
			hoverIndex = index;
			update();
			if (onHover)
				onHover(index < 0                     ? QString()
					: zones[index].name.isEmpty() ? ZoneName(zones[index].zone)
								      : zones[index].name);
		}
	}

	void leaveEvent(QEvent *) override
	{
		hoverIndex = -1;
		update();
		if (onHover)
			onHover(QString());
	}

	void mouseReleaseEvent(QMouseEvent *event) override
	{
		if (event->button() != Qt::LeftButton)
			return;
		for (const TileZone &zone : zones)
			if (ZoneRect(zone).contains(event->position()) && onClick) {
				onClick(zone);
				return;
			}
	}

private:
	/* Monitor fields touch each other: draw them with a small gap */
	QRectF ZoneRect(const TileZone &zone) const
	{
		const QRectF r = Map(zone.rect);
		return zone.name.isEmpty() ? r : r.adjusted(1.5, 1.5, -1.5, -1.5);
	}

	QRectF Map(const QRectF &rel) const
	{
		const QRectF inner = QRectF(rect()).adjusted(7, 7, -7, -7);
		return QRectF(inner.x() + rel.x() * inner.width(), inner.y() + rel.y() * inner.height(),
			      rel.width() * inner.width(), rel.height() * inner.height());
	}

	QRectF preview;
	QList<TileZone> zones;
	int hoverIndex = -1;
};

/* All templates, like the row Windows 11 shows */
struct Template {
	QRectF preview;
	QList<TileZone> zones;
};

static QList<Template> Templates()
{
	const double side = 0.24, gap = 0.03, half = 0.485;
	const double row = 0.3, rowTop = 1.0 - row;
	return {
		{QRectF(side + gap, 0, 1 - 2 * (side + gap), 1),
		 {{QRectF(0, 0, side, 1), DockSnap::LeftFull}, {QRectF(1 - side, 0, side, 1), DockSnap::RightFull}}},
		{QRectF(side + gap, 0, 1 - side - gap, 1),
		 {{QRectF(0, 0, side, half), DockSnap::LeftTop},
		  {QRectF(0, 1 - half, side, half), DockSnap::LeftBottom}}},
		{QRectF(0, 0, 1 - side - gap, 1),
		 {{QRectF(1 - side, 0, side, half), DockSnap::RightTop},
		  {QRectF(1 - side, 1 - half, side, half), DockSnap::RightBottom}}},
		{QRectF(0, 0, 1, rowTop - gap), {{QRectF(0, rowTop, 1, row), DockSnap::BottomFull}}},
		{QRectF(0, 0, 1, rowTop - gap),
		 {{QRectF(0, rowTop, 0.32, row), DockSnap::BottomLeft},
		  {QRectF(0.34, rowTop, 0.32, row), DockSnap::BottomMiddle},
		  {QRectF(0.68, rowTop, 0.32, row), DockSnap::BottomRight}}},
		{QRectF(0, row + gap, 1, 1 - row - gap), {{QRectF(0, 0, 1, row), DockSnap::TopFull}}},
		{QRectF(0, 0, 1, 1), {{QRectF(0.25, 0.2, 0.5, 0.6), DockSnap::Floating}}},
	};
}

/* Snap layouts of Windows 11 for a monitor (the dock floats there) */
static QList<Template> MonitorTemplates()
{
	/* Exact parts of the monitor; the gaps between the fields are only drawn */
	auto z = [](double x, double y, double w, double h, const char *key) {
		return TileZone{QRectF(x, y, w, h), DockSnap::Floating, T(key)};
	};
	return {
		{QRectF(), {z(0, 0, 1, 1, "Snap.ScreenFull")}},
		{QRectF(), {z(0, 0, 0.5, 1, "Snap.ScreenLeftHalf"), z(0.5, 0, 0.5, 1, "Snap.ScreenRightHalf")}},
		{QRectF(),
		 {z(0, 0, 2.0 / 3, 1, "Snap.ScreenLeftTwoThirds"), z(2.0 / 3, 0, 1.0 / 3, 1, "Snap.ScreenRightThird")}},
		{QRectF(),
		 {z(0, 0, 1.0 / 3, 1, "Snap.ScreenLeftThird"), z(1.0 / 3, 0, 1.0 / 3, 1, "Snap.ScreenMiddleThird"),
		  z(2.0 / 3, 0, 1.0 / 3, 1, "Snap.ScreenRightThird")}},
		{QRectF(),
		 {z(0, 0, 0.5, 1, "Snap.ScreenLeftHalf"), z(0.5, 0, 0.5, 0.5, "Snap.ScreenTopRight"),
		  z(0.5, 0.5, 0.5, 0.5, "Snap.ScreenBottomRight")}},
		{QRectF(),
		 {z(0, 0, 0.5, 0.5, "Snap.ScreenTopLeft"), z(0.5, 0, 0.5, 0.5, "Snap.ScreenTopRight"),
		  z(0, 0.5, 0.5, 0.5, "Snap.ScreenBottomLeft"), z(0.5, 0.5, 0.5, 0.5, "Snap.ScreenBottomRight")}},
		{QRectF(), {z(0, 0, 1, 0.5, "Snap.ScreenTopHalf"), z(0, 0.5, 1, 0.5, "Snap.ScreenBottomHalf")}},
	};
}

/* The number Windows uses (DISPLAY4 -> 4), else the position in the list */
#ifdef _WIN32
static HMONITOR MonitorHandle(QScreen *screen)
{
	if (auto *native = screen->nativeInterface<QNativeInterface::QWindowsScreen>())
		return native->handle();
	return nullptr;
}
#endif

static QString ScreenNumber(QScreen *screen, int index)
{
	QString name = screen->name();
#ifdef _WIN32
	/* Windows' own number: DISPLAY3 -> 3 */
	if (HMONITOR monitor = MonitorHandle(screen)) {
		MONITORINFOEXW info = {};
		info.cbSize = sizeof(info);
		if (GetMonitorInfoW(monitor, &info))
			name = QString::fromWCharArray(info.szDevice);
	}
#endif
	int end = name.size();
	int start = end;
	while (start > 0 && name[start - 1].isDigit())
		start--;
	return start < end ? name.mid(start) : QString::number(index + 1);
}

} // namespace

QString DockSnapScreenNumber(QScreen *screen, int index)
{
	return ScreenNumber(screen, index);
}

void PaintDarkGround(QPainter &p, const QRectF &rect, double radius)
{
	if (obs_frontend_is_theme_dark())
		return;
	p.setPen(Qt::NoPen);
	p.setBrush(QColor(43, 43, 43));
	p.drawRoundedRect(rect, radius, radius);
}

namespace {

/* The monitors as arranged in Windows; a click selects one */
class MonitorMap : public QWidget {
public:
	MonitorMap(QScreen *obsScreen, QScreen *selected, QWidget *parent)
		: QWidget(parent),
		  obsScreen(obsScreen),
		  selected(selected)
	{
		screens = QGuiApplication::screens();
		for (QScreen *screen : screens)
			bounds = bounds.united(screen->geometry());
		setFixedHeight(96);
		setMouseTracking(true);
		setCursor(Qt::PointingHandCursor);
	}

	QScreen *Selected() const { return selected; }
	std::function<void(QScreen *)> onSelect;

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		for (int i = 0; i < screens.size(); i++) {
			QScreen *screen = screens[i];
			const QRectF r = Map(screen->geometry());
			const bool isSelected = screen == selected;
			const bool isHover = screen == hover;
			PaintDarkGround(p, r, 4);
			p.setPen(QPen(isSelected ? kAccent.lighter(130) : QColor(255, 255, 255, isHover ? 110 : 60),
				      1.5));
			p.setBrush(isSelected ? kAccent : QColor(255, 255, 255, isHover ? 45 : 25));
			p.drawRoundedRect(r, 4, 4);
			p.setPen(Qt::white);
			QFont f = font();
			f.setBold(true);
			p.setFont(f);
			const QString number = ScreenNumber(screen, i);
			const QString label = screen == obsScreen ? QStringLiteral("%1  OBS").arg(number) : number;
			p.drawText(r, Qt::AlignCenter, label);
		}
	}

	void mouseMoveEvent(QMouseEvent *event) override
	{
		QScreen *found = At(event->position());
		if (found != hover) {
			hover = found;
			setToolTip(found ? QStringLiteral("%1 (%2x%3)")
						   .arg(found->name())
						   .arg(found->size().width())
						   .arg(found->size().height())
					 : QString());
			update();
		}
	}

	void mouseReleaseEvent(QMouseEvent *event) override
	{
		if (QScreen *found = At(event->position())) {
			selected = found;
			update();
			if (onSelect)
				onSelect(found);
		}
	}

private:
	QRectF Map(const QRect &g) const
	{
		if (bounds.isEmpty())
			return QRectF();
		const double scale = std::min((width() - 4.0) / bounds.width(), (height() - 4.0) / bounds.height());
		const double offX = (width() - bounds.width() * scale) / 2;
		const double offY = (height() - bounds.height() * scale) / 2;
		return QRectF(offX + (g.x() - bounds.x()) * scale, offY + (g.y() - bounds.y()) * scale,
			      g.width() * scale, g.height() * scale)
			.adjusted(2, 2, -2, -2);
	}

	QScreen *At(const QPointF &pos) const
	{
		for (QScreen *screen : screens)
			if (Map(screen->geometry()).contains(pos))
				return screen;
		return nullptr;
	}

	QList<QScreen *> screens;
	QRect bounds;
	QScreen *obsScreen;
	QScreen *selected;
	QScreen *hover = nullptr;
};

static bool Shown(QDockWidget *dock)
{
	return dock->toggleViewAction()->isChecked();
}

/* The shown docks of a floating group */
static QList<QDockWidget *> GroupMembers(const QWidget *group)
{
	QList<QDockWidget *> members;
	for (QDockWidget *member : group->findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly))
		if (Shown(member))
			members << member;
	return members;
}

/* The shown docks that float together with this one, itself included */
static QList<QDockWidget *> MembersOf(QDockWidget *dock)
{
	QWidget *group = FloatingGroup(dock);
	if (!group)
		return {dock};
	QList<QDockWidget *> members = GroupMembers(group);
	if (!members.contains(dock))
		members << dock;
	return members;
}

static QStringList DockNames(const QWidget *group)
{
	QStringList names;
	for (const QDockWidget *dock : group->findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly))
		names << dock->objectName();
	names.sort();
	return names;
}

class SnapPopup : public QFrame {
public:
	SnapPopup(QMainWindow *window, QDockWidget *fixedDock, bool wholeGroup)
		: QFrame(nullptr, Qt::Popup),
		  window(window),
		  wholeGroup(wholeGroup)
	{
		setAttribute(Qt::WA_DeleteOnClose);
		setObjectName(QStringLiteral("dragondockSnapPopup"));
		QString style = QStringLiteral("#dragondockSnapPopup { background: #1b1b1b; border: 1px solid #4a1018;"
					       " border-radius: 10px; }");
		/* Always dark: the dark text of a light theme would not be readable */
		if (!obs_frontend_is_theme_dark())
			style += QStringLiteral("#dragondockSnapPopup QLabel { color: #e0e0e0; }");
		setStyleSheet(style);

		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(12, 10, 12, 10);
		layout->setSpacing(8);

		if (fixedDock) {
			dock = fixedDock;
			QStringList names{fixedDock->windowTitle()};
			if (wholeGroup) {
				names.clear();
				for (QDockWidget *member : MembersOf(fixedDock))
					names << member->windowTitle();
			}
			auto *title = new QLabel(T("Snap.Title").arg(names.join(QStringLiteral(" + "))), this);
			QFont f = title->font();
			f.setBold(true);
			title->setFont(f);
			layout->addWidget(title);
		} else {
			/* From the layout bar: choose the dock first */
			auto *row = new QHBoxLayout();
			row->addWidget(new QLabel(T("Snap.Dock"), this));
			combo = new QComboBox(this);
			QList<QDockWidget *> docks = AllDocks(window);
			docks.erase(std::remove_if(docks.begin(), docks.end(),
						   [](QDockWidget *d) { return d->windowTitle().isEmpty(); }),
				    docks.end());
			std::sort(docks.begin(), docks.end(), [](QDockWidget *a, QDockWidget *b) {
				return QString::localeAwareCompare(a->windowTitle(), b->windowTitle()) < 0;
			});
			for (QDockWidget *d : docks)
				combo->addItem(d->windowTitle(), QVariant::fromValue<QObject *>(d));
			/* Type to search: any part of the name, case ignored */
			combo->setEditable(true);
			combo->setInsertPolicy(QComboBox::NoInsert);
			combo->lineEdit()->setPlaceholderText(T("Snap.Search"));
			combo->completer()->setFilterMode(Qt::MatchContains);
			combo->completer()->setCaseSensitivity(Qt::CaseInsensitive);
			combo->completer()->setCompletionMode(QCompleter::PopupCompletion);
			/* Opens empty, with the placeholder: no dock chosen yet */
			combo->setCurrentIndex(-1);
			combo->setEditText(QString());
			row->addWidget(combo, 1);
			QTimer::singleShot(0, combo, [c = combo]() { c->setFocus(); });
			layout->addLayout(row);
		}

		auto *tiles = new QHBoxLayout();
		tiles->setSpacing(8);
		for (const Template &t : Templates()) {
			auto *tile = new SnapTile(t.preview, t.zones, this);
			tile->onHover = [this](const QString &text) {
				hint->setText(text.isEmpty() ? T("Snap.Hint") : text);
			};
			tile->onClick = [this](const TileZone &zone) {
				QDockWidget *target = Target();
				if (!target) {
					AskForDock();
					return;
				}
				close();
				DockSnap::Instance()->Place(target, zone.zone, this->wholeGroup);
			};
			tiles->addWidget(tile);
		}
		layout->addLayout(tiles);

		hint = new QLabel(T("Snap.Hint"), this);
		hint->setAlignment(Qt::AlignCenter);
		hint->setProperty("class", QStringLiteral("text-muted"));
		layout->addWidget(hint);

		/* Second part: a monitor, also outside of OBS */
		auto *line = new QFrame(this);
		line->setFrameShape(QFrame::HLine);
		line->setStyleSheet(QStringLiteral("color: rgba(255, 255, 255, 40);"));
		layout->addWidget(line);
		auto *monitorTitle = new QLabel(T("Snap.MonitorTitle"), this);
		QFont bold = monitorTitle->font();
		bold.setBold(true);
		monitorTitle->setFont(bold);
		layout->addWidget(monitorTitle);

		QScreen *obsScreen = window->screen();
		QScreen *start = obsScreen;
		QDockWidget *current = Target();
		if (current && current->window() != window && current->screen())
			start = current->screen();
		else
			for (QScreen *screen : QGuiApplication::screens())
				if (screen != obsScreen) {
					start = screen;
					break;
				}
		auto *map = new MonitorMap(obsScreen, start, this);
		layout->addWidget(map);

		auto *monitorTiles = new QHBoxLayout();
		monitorTiles->setSpacing(8);
		for (const Template &t : MonitorTemplates()) {
			auto *tile = new SnapTile(t.preview, t.zones, this);
			tile->onHover = [this](const QString &text) {
				hint->setText(text.isEmpty() ? T("Snap.Hint") : T("Snap.OnMonitor").arg(text));
			};
			tile->onClick = [this, map](const TileZone &zone) {
				QDockWidget *target = Target();
				if (!target) {
					AskForDock();
					return;
				}
				QScreen *screen = map->Selected();
				close();
				if (screen)
					DockSnap::Instance()->PlaceOnScreen(target, screen, zone.rect,
									    this->wholeGroup);
			};
			monitorTiles->addWidget(tile);
		}
		layout->addLayout(monitorTiles);
	}

private:
	QDockWidget *Target() const
	{
		if (dock)
			return dock;
		if (!combo)
			return nullptr;
		if (combo->currentIndex() >= 0 && combo->currentText() == combo->itemText(combo->currentIndex()))
			return qobject_cast<QDockWidget *>(combo->currentData().value<QObject *>());
		/* Typed without picking: the dock whose name matches, if only one does */
		const QString text = combo->currentText().trimmed();
		if (text.isEmpty())
			return nullptr;
		int found = -1;
		for (int i = 0; i < combo->count(); i++) {
			const QString name = combo->itemText(i);
			if (name.compare(text, Qt::CaseInsensitive) == 0)
				return qobject_cast<QDockWidget *>(combo->itemData(i).value<QObject *>());
			if (name.contains(text, Qt::CaseInsensitive))
				found = found == -1 ? i : -2;
		}
		return found >= 0 ? qobject_cast<QDockWidget *>(combo->itemData(found).value<QObject *>()) : nullptr;
	}

	void AskForDock()
	{
		hint->setText(T("Snap.ChooseDock"));
		combo->setFocus();
		combo->showPopup();
	}

	QMainWindow *window;
	const bool wholeGroup;
	QPointer<QDockWidget> dock;
	QComboBox *combo = nullptr;
	QLabel *hint = nullptr;
};

/* Docks that share a place in an area: one visible dock plus its tabs */
struct Group {
	QDockWidget *rep;
	QList<QDockWidget *> members;
	QRect geometry;
};

static QList<Group> Groups(QMainWindow *window, Qt::DockWidgetArea area, QDockWidget *exclude, Qt::Orientation orient)
{
	QList<Group> groups;
	QList<QDockWidget *> seen;
	const QList<QDockWidget *> docks = window->findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly);
	for (QDockWidget *dock : docks) {
		if (dock == exclude || seen.contains(dock) || dock->isFloating() || !Shown(dock) ||
		    window->dockWidgetArea(dock) != area)
			continue;
		Group group;
		group.members << dock;
		for (QDockWidget *other : window->tabifiedDockWidgets(dock))
			if (other != exclude && Shown(other) && !group.members.contains(other))
				group.members << other;
		/* The tab that is in front: hidden tabs keep an off-screen geometry */
		group.rep = dock;
		for (QDockWidget *member : group.members)
			if (!member->visibleRegion().isEmpty())
				group.rep = member;
		group.geometry = group.rep->geometry();
		seen << group.members;
		groups << group;
	}
	std::sort(groups.begin(), groups.end(), [orient](const Group &a, const Group &b) {
		return orient == Qt::Vertical ? a.geometry.y() < b.geometry.y() : a.geometry.x() < b.geometry.x();
	});
	return groups;
}

} // namespace

QWidget *CreateDockSnapMonitorMap(QScreen *obsScreen, QScreen *selected, std::function<void(QScreen *)> onSelect,
				  QWidget *parent)
{
	auto *map = new MonitorMap(obsScreen, selected, parent);
	map->onSelect = std::move(onSelect);
	return map;
}

/* ------------------------------------------------------------------------- */

QWidget *FloatingGroup(const QDockWidget *dock)
{
	/* A private class of Qt, known by its name only */
	QWidget *parent = dock ? dock->parentWidget() : nullptr;
	return parent && !dock->isWindow() && parent->inherits("QDockWidgetGroupWindow") ? parent : nullptr;
}

QList<QDockWidget *> AllDocks(const QMainWindow *window)
{
	/* Not simply every QDockWidget below the window: a dock may contain a
	 * window with docks of its own */
	QList<QDockWidget *> docks = window->findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly);
	for (QWidget *child : window->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly))
		if (child->inherits("QDockWidgetGroupWindow"))
			docks << child->findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly);
	return docks;
}

DockSnap *DockSnap::Instance()
{
	static DockSnap *instance = new DockSnap();
	return instance;
}

static void InstallGroupTitleFilter();

void DockSnap::Install(QMainWindow *mainWindow)
{
	window = mainWindow;
	SetGroupedDragging(true);
	InstallGroupTitleFilter();
	WatchReset();
	window->installEventFilter(this);
	for (QDockWidget *dock : AllDocks(window))
		Watch(dock);
}

/* Where a dock was in the main window before it floated */
constexpr const char *AREA_PROPERTY = "dragondockArea";

void DockSnap::Watch(QDockWidget *dock)
{
	if (dock->property("dragondockSnap").toBool())
		return;
	dock->setProperty("dragondockSnap", true);
	dock->installEventFilter(this);
	/* Pulled out of the window: from here on it may be dropped onto others */
	connect(dock, &QDockWidget::topLevelChanged, this, [this, dock]() {
		SetGroupedDragging(true);
		/* Qt forgets it once the dock is in a group */
		if (const auto area = window->dockWidgetArea(dock); area != Qt::NoDockWidgetArea)
			dock->setProperty(AREA_PROPERTY, static_cast<int>(area));
	});
	/* Also when another tab comes to the front */
	connect(dock, &QDockWidget::visibilityChanged, this, [this, dock]() { UpdateGroupTitle(FloatingGroup(dock)); });
	WatchGroup(dock);
}

/* With this option floating docks can be dropped onto each other and become
 * tabs, as OBS allows inside its window. But it also makes the title of a
 * docked tab move all tabs at once, which OBS does not do: off for that. */
void DockSnap::SetGroupedDragging(bool on)
{
	QMainWindow::DockOptions options = window->dockOptions();
	options.setFlag(QMainWindow::GroupedDragging, on);
	if (options != window->dockOptions())
		window->setDockOptions(options);
}

/* The title bar of a floating group belongs to the group's window */
void DockSnap::WatchGroup(QDockWidget *dock)
{
	QWidget *group = FloatingGroup(dock);
	if (!group || group->property("dragondockSnap").toBool())
		return;
	group->setProperty("dragondockSnap", true);
	group->installEventFilter(this);
}

/* The docks to be seen in a group: all but the tabs behind others */
static QList<QDockWidget *> DocksInView(const QWidget *group)
{
	QList<QDockWidget *> docks;
	for (QDockWidget *dock : group->findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly))
		if (Shown(dock) && group->rect().intersects(dock->geometry()))
			docks << dock;
	std::sort(docks.begin(), docks.end(),
		  [](QDockWidget *a, QDockWidget *b) { return a->x() != b->x() ? a->x() < b->x() : a->y() < b->y(); });
	return docks;
}

QDockWidget *FrontDock(const QWidget *group)
{
	return group ? DocksInView(group).value(0) : nullptr;
}

void RaiseTab(QDockWidget *dock)
{
	const QWidget *group = FloatingGroup(dock);
	if (!group) {
		dock->raise();
		return;
	}
	for (QTabBar *bar : group->findChildren<QTabBar *>(QString(), Qt::FindDirectChildrenOnly))
		for (int i = 0; i < bar->count(); i++)
			/* Qt keeps the address of the dock with its tab */
			if (bar->tabData(i).value<quintptr>() == reinterpret_cast<quintptr>(dock))
				bar->setCurrentIndex(i);
}

/* Qt names a group after its front tab only. With docks side by side it has
 * no title, and Windows shows the one of the OBS window. */
void DockSnap::UpdateGroupTitle(QWidget *group)
{
	if (!group)
		return;
	/* Once Qt has arranged the docks */
	QTimer::singleShot(0, group, [group]() {
		QStringList names;
		for (const QDockWidget *dock : DocksInView(group))
			names << dock->windowTitle();
		const QString title = names.join(QStringLiteral(" + "));
		if (!title.isEmpty() && title != group->windowTitle())
			group->setWindowTitle(title);
#ifdef _WIN32
		/* OBS does not let its own docks be closed: no working X then */
		bool closable = true;
		for (const QDockWidget *dock : GroupMembers(group))
			closable = closable && dock->features().testFlag(QDockWidget::DockWidgetClosable);
		EnableMenuItem(GetSystemMenu(reinterpret_cast<HWND>(group->winId()), FALSE), SC_CLOSE,
			       MF_BYCOMMAND | (closable ? MF_ENABLED : MF_GRAYED));
#endif
	});
}

#ifdef _WIN32
/* Right-click on the title bar of a floating group. Unlike a single dock it has
 * a window menu, which Windows opens before Qt gets to see the click. */
class GroupTitleFilter : public QAbstractNativeEventFilter {
public:
	bool nativeEventFilter(const QByteArray &, void *message, qintptr *result) override
	{
		const MSG *msg = static_cast<MSG *>(message);
		if ((msg->message != WM_NCRBUTTONDOWN && msg->message != WM_NCRBUTTONUP) || msg->wParam != HTCAPTION)
			return false;
		QWidget *group = QWidget::find(reinterpret_cast<WId>(msg->hwnd));
		if (!group || !group->inherits("QDockWidgetGroupWindow"))
			return false;
		const QList<QDockWidget *> docks = DocksInView(group);
		if (docks.isEmpty())
			return false;
		if (msg->message == WM_NCRBUTTONUP) {
			QPointer<QDockWidget> dock(docks.first());
			QTimer::singleShot(0, dock, [dock, pos = QCursor::pos()]() {
				if (dock)
					DockSnap::Instance()->ShowPopup(dock, pos, true);
			});
		}
		/* Not set for messages straight from the queue */
		if (result)
			*result = 0;
		return true;
	}
};
#endif

static void InstallGroupTitleFilter()
{
#ifdef _WIN32
	static GroupTitleFilter filter;
	qApp->installNativeEventFilter(&filter);
#endif
}

QByteArray DockSnap::SaveGroups() const
{
	QJsonArray groups;
	const auto add = [this, &groups](const QStringList &names, const QRect &g) {
		QJsonArray areas;
		for (const QString &name : names) {
			const auto *dock = window->findChild<QDockWidget *>(name);
			areas.append(dock ? dock->property(AREA_PROPERTY).toInt() : 0);
		}
		groups.append(QJsonObject{{QStringLiteral("docks"), QJsonArray::fromStringList(names)},
					  {QStringLiteral("areas"), areas},
					  {QStringLiteral("rect"), QJsonArray{g.x(), g.y(), g.width(), g.height()}}});
	};
	if (window) {
		for (const QWidget *group : window->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly)) {
			if (!group->inherits("QDockWidgetGroupWindow"))
				continue;
			add(DockNames(group), group->geometry());
		}
		for (QDockWidget *dock : AllDocks(window))
			if (dock->isFloating() && Shown(dock) && !dock->objectName().isEmpty())
				add({dock->objectName()}, dock->geometry());
	}
	return groups.isEmpty() ? QByteArray() : QJsonDocument(groups).toJson(QJsonDocument::Compact);
}

static QList<QWidget *> GroupWindows(const QMainWindow *window)
{
	QList<QWidget *> groups;
	for (QWidget *child : window->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly))
		if (child->inherits("QDockWidgetGroupWindow") && !DockNames(child).isEmpty())
			groups << child;
	return groups;
}

void DockSnap::EndDrag(bool always)
{
	if (!window || (!always && QGuiApplication::mouseButtons() != Qt::NoButton))
		return;
	QList<QWidget *> windows = GroupWindows(window);
	for (QDockWidget *dock : AllDocks(window))
		if (dock->isWindow())
			windows << dock;
	for (QWidget *w : windows) {
		QMouseEvent move(QEvent::NonClientAreaMouseMove, QPointF(), QPointF(w->pos()), Qt::NoButton,
				 Qt::NoButton, Qt::NoModifier);
		QCoreApplication::sendEvent(w, &move);
	}
}

void DockSnap::Ungroup(const QWidget *group)
{
	if (!window)
		return;
	EndDrag();
	ungrouping = true;
	for (QDockWidget *dock : AllDocks(window))
		if (const QWidget *own = FloatingGroup(dock); own && (!group || own == group))
			dock->setFloating(true);
	ungrouping = false;
}

/* Double click on a floating title bar. Qt can't dock what was in a group: it
 * has no place for it any more. Tabs stay together. */
void DockSnap::DockBack(QDockWidget *dock)
{
	/* Docks locked in OBS stay where they are */
	if (!dock->features().testFlag(QDockWidget::DockWidgetMovable))
		return;
	/* The button may still be down from the second click */
	EndDrag(true);
	QList<QDockWidget *> members{dock};
	if (QWidget *group = FloatingGroup(dock)) {
		members = MembersOf(dock);
		Ungroup(group);
	}
	if (LayoutStuck())
		Renew();
	QDockWidget *first = members.first();
	if (window->dockWidgetArea(first) == Qt::NoDockWidgetArea) {
		auto area = static_cast<Qt::DockWidgetArea>(first->property(AREA_PROPERTY).toInt());
		if (area == Qt::NoDockWidgetArea)
			area = Qt::BottomDockWidgetArea;
		window->addDockWidget(area, first);
	}
	for (QDockWidget *member : members) {
		if (member != first)
			window->tabifyDockWidget(first, member);
		member->setFloating(false);
		member->show();
	}
	dock->raise();
}

/* An entry of a dock in a saved window state: its name (length and UTF-16),
 * flags and four numbers */
struct SavedPlace {
	qsizetype pos;
	quint8 flags;
	qint32 numbers[4];
};

/* From QDockAreaLayout */
constexpr quint8 SAVED_VISIBLE = 0x01;
constexpr quint8 SAVED_FLOATING = 0x02;
constexpr quint8 SAVED_IN_GROUP = 0x04;

static QByteArray SavedName(const QString &name)
{
	QByteArray bytes;
	QDataStream stream(&bytes, QIODevice::WriteOnly);
	stream << name;
	return bytes;
}

static QList<SavedPlace> SavedPlaces(const QByteArray &state, const QByteArray &name)
{
	QList<SavedPlace> places;
	for (qsizetype pos = state.indexOf(name); pos >= 0; pos = state.indexOf(name, pos + name.size())) {
		QDataStream stream(state.mid(pos + name.size(), 17));
		SavedPlace place{pos, 0, {}};
		stream >> place.flags;
		for (qint32 &number : place.numbers)
			stream >> number;
		if (stream.status() == QDataStream::Ok)
			places << place;
	}
	return places;
}

/* Whether this entry is where the dock is now, not where it once was */
static bool IsCurrentPlace(const SavedPlace &place, const QDockWidget *dock)
{
	const qint32 *n = place.numbers;
	if (dock->isWindow())
		return (place.flags & SAVED_FLOATING) && QRect(n[0], n[1], n[2], n[3]) == dock->geometry();
	/* Old places have no minimum and maximum size */
	return !(place.flags & SAVED_FLOATING) && n[3] != 0;
}

QByteArray DockSnap::SaveState() const
{
	if (!window)
		return {};
	QByteArray state = window->saveState();
	for (const QDockWidget *dock : AllDocks(window)) {
		if (dock->objectName().isEmpty())
			continue;
		const QByteArray name = SavedName(dock->objectName());
		QList<SavedPlace> places = SavedPlaces(state, name);
		/* The place in the group, and one to dock back to */
		places.removeIf([](const SavedPlace &place) { return place.flags & SAVED_IN_GROUP; });
		if (places.size() < 2)
			continue;
		qsizetype keep = 0;
		for (qsizetype i = 0; i < places.size() && !FloatingGroup(dock); i++) {
			if (IsCurrentPlace(places[i], dock)) {
				keep = i;
				break;
			}
		}
		/* Qt skips entries without a name */
		for (qsizetype i = places.size() - 1; i >= 0; i--)
			if (i != keep)
				state.replace(places[i].pos, name.size(), SavedName(QStringLiteral("")));
	}
	return state;
}

/* A saved window state: the main window, the floating groups, the toolbars */
struct StateParts {
	QByteArray head;
	QList<QByteArray> groups;
	QList<QStringList> groupDocks;
	QByteArray tail;
};

/* From QMainWindow, QDockAreaLayout */
constexpr quint8 MARK_VERSION = 0xff;
constexpr quint8 MARK_DOCKS = 0xfd;
constexpr quint8 MARK_SEQUENCE = 0xfc;
constexpr quint8 MARK_WIDGET = 0xfb;
constexpr quint8 MARK_TABS = 0xfa;
constexpr quint8 MARK_GROUP = 0xf9;
constexpr int SAVED_NUMBERS = 4 * sizeof(qint32);

/* Reads past a list of docks, with the lists in it */
static bool SkipDocks(QDataStream &stream, QStringList *names = nullptr)
{
	quint8 marker = 0, orientation = 0;
	qint32 front = 0, count = 0;
	stream >> marker;
	if (marker == MARK_TABS)
		stream >> front;
	else if (marker != MARK_SEQUENCE)
		return false;
	stream >> orientation >> count;
	for (qint32 i = 0; i < count; i++) {
		stream >> marker;
		if (stream.status() != QDataStream::Ok)
			return false;
		if (marker == MARK_WIDGET) {
			QString name;
			quint8 flags = 0;
			stream >> name >> flags;
			stream.skipRawData(SAVED_NUMBERS);
			if (names && !name.isEmpty())
				*names << name;
		} else if (marker == MARK_SEQUENCE) {
			stream.skipRawData(SAVED_NUMBERS);
			if (!SkipDocks(stream, names))
				return false;
		} else {
			return false;
		}
	}
	return stream.status() == QDataStream::Ok;
}

static bool SplitState(const QByteArray &state, StateParts &parts)
{
	QDataStream stream(state);
	stream.setVersion(QDataStream::Qt_5_0);
	qint32 versionMark = 0, version = 0, areas = 0;
	quint8 marker = 0;
	stream >> versionMark >> version >> marker >> areas;
	if (versionMark != MARK_VERSION || marker != MARK_DOCKS)
		return false;
	for (qint32 i = 0; i < areas; i++) {
		stream.skipRawData(3 * sizeof(qint32)); /* which one, its size */
		if (!SkipDocks(stream))
			return false;
	}
	stream.skipRawData(6 * sizeof(qint32)); /* size of the middle, the corners */
	if (stream.status() != QDataStream::Ok)
		return false;
	qint64 pos = stream.device()->pos();
	parts.head = state.left(pos);
	while (pos < state.size() && static_cast<quint8>(state[pos]) == MARK_GROUP) {
		stream.skipRawData(1 + SAVED_NUMBERS);
		QStringList names;
		if (!SkipDocks(stream, &names))
			return false;
		parts.groupDocks << names;
		const qint64 end = stream.device()->pos();
		parts.groups << state.mid(pos, end - pos);
		pos = end;
	}
	parts.tail = state.mid(pos);
	return true;
}

/* Qt skips entries without a name */
static void ForgetPlaces(QByteArray &state, const QString &dock)
{
	const QByteArray name = SavedName(dock);
	const QList<SavedPlace> places = SavedPlaces(state, name);
	for (qsizetype i = places.size() - 1; i >= 0; i--)
		state.replace(places[i].pos, name.size(), SavedName(QStringLiteral("")));
}

bool DockSnap::Restore(const QByteArray &state)
{
	if (!window)
		return false;
	/* Hidden first: each would be shown as a window of its own for a moment,
	 * and that takes long */
	QList<QPointer<QDockWidget>> unknown;
	for (QDockWidget *dock : AllDocks(window)) {
		if (!FloatingGroup(dock) || dock->isHidden())
			continue;
		/* The state does not show it again */
		if (!state.contains(SavedName(dock->objectName())))
			unknown << dock;
		dock->hide();
	}
	Ungroup();
	const auto showUnknown = [&unknown]() {
		for (const QPointer<QDockWidget> &dock : std::as_const(unknown))
			if (dock)
				dock->show();
	};
	StateParts parts;
	if (!SplitState(state, parts) || parts.groups.isEmpty()) {
		const bool ok = window->restoreState(state);
		showUnknown();
		return ok;
	}

	/* Qt leaves docks out of a group that float and have no place in the main
	 * window. Those that have one would keep it beside the group, and make the
	 * main window larger. So first: neither floating nor placed. */
	for (const QStringList &names : std::as_const(parts.groupDocks)) {
		for (QDockWidget *dock : AllDocks(window)) {
			if (!names.contains(dock->objectName()))
				continue;
			dock->hide();
			if (dock->isWindow()) {
				if (window->dockWidgetArea(dock) == Qt::NoDockWidgetArea)
					window->addDockWidget(Qt::LeftDockWidgetArea, dock);
				dock->setFloating(false);
			}
			window->removeDockWidget(dock);
		}
	}

	/* One group per round. Those that are done wait below another window: Qt
	 * does not find them there. They come back as soon as Qt has made the
	 * window of the next group (see Unpark), or it would take their tab bars. */
	QMainWindow parking;
	bool ok = true;
	for (qsizetype i = 0; i < parts.groups.size(); i++) {
		QList<QPair<QPointer<QWidget>, QRect>> done;
		if (i > 0) {
			for (QWidget *group : GroupWindows(window)) {
				done.append({group, group->geometry()});
				parked << group;
				group->setParent(&parking, group->windowFlags());
			}
		}
		/* The docks of the groups to come would be docked until then, and make
		 * the main window larger */
		QByteArray head = parts.head;
		for (qsizetype later = i + 1; later < parts.groups.size(); later++)
			for (const QString &dock : std::as_const(parts.groupDocks[later]))
				ForgetPlaces(head, dock);
		ok = window->restoreState(head + parts.groups[i] + parts.tail) && ok;
		Unpark();
		for (const auto &[group, geometry] : done) {
			if (!group)
				continue;
			group->setGeometry(geometry);
			group->show();
		}
	}
	showUnknown();
	return ok;
}

void DockSnap::Unpark()
{
	const QList<QPointer<QWidget>> groups = std::exchange(parked, {});
	for (const QPointer<QWidget> &group : groups)
		if (group)
			group->setParent(window, group->windowFlags());
}

static QByteArray SavedByObs(const char *name)
{
	config_t *config = obs_frontend_get_user_config();
	const char *saved = config ? config_get_string(config, "BasicWindow", name) : nullptr;
	return QByteArray::fromBase64(saved ? saved : "");
}

void DockSnap::RestoreStartup()
{
	const QByteArray state = SavedByObs("DockState");
	StateParts parts;
	if (!window || !SplitState(state, parts) || parts.groups.size() < 2)
		return;
	Restore(state);
	window->layout()->activate();
	/* The docks of the lost groups were docked meanwhile: they may have made the
	 * window larger */
	if (!window->isMaximized() && !window->isFullScreen())
		window->restoreGeometry(SavedByObs("geometry"));
}

/* Tabs that float can only be made with the mouse in Qt. Or by restoring a
 * state that has them. */
void DockSnap::MakeTabs(const QList<QDockWidget *> &docks, const QDockWidget *front)
{
	EndDrag(true);
	/* Out of the groups they are in. One that is left alone there floats alone. */
	for (const QWidget *group : GroupWindows(window)) {
		const QRect geometry = group->geometry();
		QList<QDockWidget *> rest = group->findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly);
		if (!rest.removeIf([&docks](QDockWidget *dock) { return docks.contains(dock); }))
			continue;
		ungrouping = true;
		for (QDockWidget *dock : docks)
			if (FloatingGroup(dock) == group)
				dock->setFloating(true);
		if (rest.size() == 1) {
			rest.first()->setFloating(true);
			rest.first()->setGeometry(geometry);
		}
		ungrouping = false;
	}

	const QByteArray groups = SaveGroups();
	QByteArray state = SaveState();
	QByteArray list;
	QDataStream stream(&list, QIODevice::WriteOnly);
	stream.setVersion(QDataStream::Qt_5_0);
	const QRect geometry = docks.first()->geometry();
	/* A row with one item, the tabs: as Qt makes it when a dock is dropped */
	stream << MARK_GROUP << geometry << MARK_SEQUENCE << quint8(Qt::Horizontal) << qint32(1) << MARK_SEQUENCE
	       << qint32(0) << qint32(-1) << qint32(0) << qint32(0) << MARK_TABS
	       << qint32(std::max<qsizetype>(0, docks.indexOf(front))) << quint8(Qt::Horizontal)
	       << qint32(docks.size());
	for (QDockWidget *dock : docks) {
		if (const auto area = window->dockWidgetArea(dock); area != Qt::NoDockWidgetArea)
			dock->setProperty(AREA_PROPERTY, static_cast<int>(area));
		stream << MARK_WIDGET << dock->objectName() << quint8(SAVED_VISIBLE | SAVED_IN_GROUP) << qint32(0)
		       << qint32(-1) << qint32(0) << qint32(QWIDGETSIZE_MAX);
		/* Nowhere else */
		ForgetPlaces(state, dock->objectName());
	}
	StateParts parts;
	if (!SplitState(state, parts))
		return;
	Restore(parts.head + parts.groups.join() + list + parts.tail);
	window->layout()->invalidate();
	window->layout()->activate();
	RestoreGroups(groups);
}

void DockSnap::PlaceTabs(const QList<QDockWidget *> &docks, QDockWidget *front, QScreen *screen, const QRectF &rel,
			 bool keepOthers)
{
	if (!window || docks.isEmpty())
		return;
	const QWidget *group = FloatingGroup(docks.first());
	bool together = group || docks.size() == 1;
	for (QDockWidget *dock : docks)
		together = together && FloatingGroup(dock) == group;
	const bool others = group && GroupMembers(group).size() > docks.size();
	if (docks.size() > 1 && (!together || (others && !keepOthers)))
		MakeTabs(docks, front);
	else if (front && !keepOthers)
		RaiseTab(front);
	PlaceOnScreen(docks.first(), screen, rel, docks.size() > 1 || keepOthers);
}

void DockSnap::TakeOut(QDockWidget *dock)
{
	const QWidget *group = FloatingGroup(dock);
	if (!group)
		return;
	const QRect geometry = group->geometry().adjusted(40, 40, 0, 0);
	EndDrag(true);
	dock->setFloating(true);
	dock->setGeometry(geometry);
}

void DockSnap::Renew()
{
	if (!window)
		return;
	EndDrag(true);
	/* Without its old places, a list of tabs may forget the one in front */
	QList<QDockWidget *> front;
	for (QDockWidget *dock : AllDocks(window))
		if (dock->isVisible() && !dock->visibleRegion().isEmpty())
			front << dock;
	const QByteArray groups = SaveGroups();
	Restore(SaveState());
	/* It has the size from before a drag */
	window->layout()->invalidate();
	window->layout()->activate();
	RestoreGroups(groups);
	for (QDockWidget *dock : front)
		if (!dock->isWindow())
			dock->raise();
}

/* After a dock was dragged out, Qt 6.11 no longer arranges the main window: it
 * keeps an old state until the next drop or restoreState. A dock placed now
 * would stay invisible. Also without this plugin. */
bool DockSnap::LayoutStuck() const
{
	QLayout *layout = window->layout();
	const QRect rect = layout->geometry();
	layout->setGeometry(rect.adjusted(0, 0, 0, 1));
	if (layout->geometry() == rect)
		return true;
	layout->setGeometry(rect);
	return false;
}

/* Once the docks have settled, not in the middle of a drag */
void DockSnap::Tidy()
{
	if (tidyPending)
		return;
	tidyPending = true;
	QTimer::singleShot(100, this, [this]() {
		tidyPending = false;
		if (QGuiApplication::mouseButtons() != Qt::NoButton)
			Tidy();
		else if (SaveState() != window->saveState())
			emit RenewNeeded();
	});
}

/* "Reset Docks" of OBS restores a state too, but does not know about groups:
 * then it has to be done once more, without them */
void DockSnap::WatchReset()
{
	auto *action = window->findChild<QAction *>(QStringLiteral("resetDocks"));
	auto *menu = window->findChild<QMenu *>(QStringLiteral("menuDocks"));
	if (!action || !menu)
		return;
	connect(menu, &QMenu::aboutToShow, this, [this]() {
		EndDrag();
		groupsBeforeReset = !GroupWindows(window).isEmpty();
	});
	connect(action, &QAction::triggered, this, [this]() {
		/* Still there: the user said no */
		if (groupsBeforeReset && GroupWindows(window).isEmpty())
			QMetaObject::invokeMethod(window, "on_resetDocks_triggered", Q_ARG(bool, true));
		groupsBeforeReset = false;
	});
}

void DockSnap::RestoreGroups(const QByteArray &json)
{
	if (!window || json.isEmpty())
		return;
	QHash<QString, QWidget *> windows;
	for (QWidget *group : GroupWindows(window))
		windows.insert(DockNames(group).join(QChar('\n')), group);

	for (const QJsonValue &value : QJsonDocument::fromJson(json).array()) {
		const QJsonObject saved = value.toObject();
		const QStringList names = saved.value(QStringLiteral("docks")).toVariant().toStringList();
		const QJsonArray r = saved.value(QStringLiteral("rect")).toArray();
		const QRect rect(r.at(0).toInt(), r.at(1).toInt(), r.at(2).toInt(), r.at(3).toInt());
		const QJsonArray areas = saved.value(QStringLiteral("areas")).toArray();
		for (qsizetype i = 0; i < names.size() && i < areas.size(); i++)
			if (auto *dock = window->findChild<QDockWidget *>(names[i]); dock && areas[i].toInt())
				dock->setProperty(AREA_PROPERTY, areas[i].toInt());
		/* Not onto a monitor that is gone */
		const bool usable = rect.isValid() && QGuiApplication::screenAt(rect.center());
		if (names.size() == 1) {
			for (QDockWidget *dock : AllDocks(window)) {
				if (dock->objectName() != names.first() || Shown(dock))
					continue;
				dock->setFloating(true);
				if (usable)
					dock->setGeometry(rect);
				dock->show();
				if (!usable)
					continue;
				/* Once more, now that the window has its title bar */
				dock->setGeometry(rect);
			}
		} else if (QWidget *group = windows.value(names.join(QChar('\n'))); group && usable) {
			group->setGeometry(rect);
		}
	}
}

bool DockSnap::eventFilter(QObject *watched, QEvent *event)
{
	/* Docks added later (plugins, canvas docks) */
	if (watched == window && event->type() == QEvent::ChildAdded) {
		QObject *child = static_cast<QChildEvent *>(event)->child();
		if (auto *dock = qobject_cast<QDockWidget *>(child))
			Watch(dock);
		/* The window of a floating group, not yet known as one */
		else if (child->isWidgetType() && static_cast<QWidget *>(child)->windowType() == Qt::Tool)
			Unpark();
		return false;
	}
	if (watched == window && event->type() == QEvent::Resize) {
		QTimer::singleShot(0, this, [this]() {
			if (window->isVisible() && !window->isMinimized() &&
			    window->layout()->geometry().bottomRight() != window->contentsRect().bottomRight())
				emit RenewNeeded();
		});
		return false;
	}

	auto *dock = qobject_cast<QDockWidget *>(watched);
	if (!dock) {
		switch (event->type()) {
		case QEvent::LayoutRequest:
		case QEvent::Resize:
		case QEvent::Show:
		case QEvent::WindowTitleChange:
			if (watched->inherits("QDockWidgetGroupWindow"))
				UpdateGroupTitle(static_cast<QWidget *>(watched));
			break;
		case QEvent::NonClientAreaMouseButtonDblClick:
			if (watched->inherits("QDockWidgetGroupWindow") &&
			    static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
				const QList<QDockWidget *> docks = DocksInView(static_cast<QWidget *>(watched));
				if (docks.isEmpty())
					break;
				/* Not in here: the window goes away */
				QTimer::singleShot(0, docks.first(), [this, dock = docks.first()]() {
					if (FloatingGroup(dock))
						DockBack(dock);
				});
				return true;
			}
			break;
		default:
			break;
		}
		return false;
	}

	switch (event->type()) {
	case QEvent::ParentAboutToChange:
		leaving = dock->isWindow() ? dock : nullptr;
		leavingGeometry = dock->geometry();
		/* The last dock of a group: Qt closes the group's window and gives
		 * the dock one that is smaller by a title bar */
		if (QWidget *parent = dock->parentWidget();
		    parent && parent->inherits("QDockWidgetGroupWindow") && DockNames(parent).size() == 1)
			leavingGeometry = parent->geometry();
		return false;
	case QEvent::ParentChange:
		WatchGroup(dock);
		Tidy();
		if (QWidget *group = FloatingGroup(dock)) {
			/* Another dock is dragged over this floating one: Qt makes a
			 * window for both, but a tiny one in the middle of OBS. It
			 * belongs where this dock was. Not while a saved arrangement is
			 * restored. */
			const bool alone =
				group->findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly).size() == 1;
			if (alone && leaving == dock && (QGuiApplication::mouseButtons() & Qt::LeftButton)) {
				if (hovered != dock)
					hoveredGeometry = leavingGeometry;
				hovered = dock;
				group->setGeometry(hoveredGeometry);
			} else {
				/* Dropped: they stay together */
				if (hovered)
					emit RenewNeeded();
				hovered = nullptr;
			}
		} else if (leaving == dock && !ungrouping) {
			/* Alone again. Also after another dock was only dragged across it:
			 * then it is as small as it was with the gap for the other one. */
			const QRect geometry = hovered == dock ? hoveredGeometry : leavingGeometry;
			QTimer::singleShot(0, dock, [this, dock, geometry]() {
				if (hovered == dock)
					hovered = nullptr;
				if (dock->isFloating())
					dock->setGeometry(geometry);
			});
		}
		leaving = nullptr;
		return false;
	case QEvent::MouseButtonPress:
		if (static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton)
			SetGroupedDragging(dock->isWindow());
		return false;
	case QEvent::MouseButtonRelease:
	case QEvent::NonClientAreaMouseButtonPress:
		SetGroupedDragging(true);
		return false;
	case QEvent::NonClientAreaMouseButtonDblClick:
		if (static_cast<QMouseEvent *>(event)->button() != Qt::LeftButton || !dock->isFloating() ||
		    window->dockWidgetArea(dock) != Qt::NoDockWidgetArea)
			return false;
		QTimer::singleShot(0, dock, [this, dock]() { DockBack(dock); });
		return true;
	default:
		break;
	}

	/* A floating dock's title bar counts as window frame: no context menu
	 * event there, only the raw right click */
	if (event->type() == QEvent::NonClientAreaMouseButtonRelease && dock->isFloating()) {
		auto *mouse = static_cast<QMouseEvent *>(event);
		if (mouse->button() != Qt::RightButton)
			return false;
		ShowPopup(dock, mouse->globalPosition().toPoint());
		return true;
	}
	if (event->type() != QEvent::ContextMenu)
		return false;

	/* Only on the title bar. Also with locked docks: placing is a deliberate
	 * click, not an accidental drag */
	auto *menuEvent = static_cast<QContextMenuEvent *>(event);
	const int contentTop = dock->widget() ? dock->widget()->geometry().top() : 0;
	if (menuEvent->pos().y() >= contentTop)
		return false;

	ShowPopup(dock, menuEvent->globalPos());
	return true;
}

void DockSnap::ShowPopup(QDockWidget *dock, const QPoint &globalPos, bool wholeGroup)
{
	if (!window)
		return;
	auto *popup = new SnapPopup(window, dock, wholeGroup);
	popup->adjustSize();

	/* Below the click, kept on the screen */
	QRect geometry(globalPos + QPoint(-popup->width() / 2, 12), popup->size());
	if (QScreen *screen = window->screen()) {
		const QRect avail = screen->availableGeometry();
		geometry.moveLeft(std::clamp(geometry.left(), avail.left(), avail.right() - geometry.width()));
		geometry.moveTop(std::clamp(geometry.top(), avail.top(), avail.bottom() - geometry.height()));
	}
	popup->move(geometry.topLeft());
	popup->show();

	/* The real size is known once it is shown: keep it fully on the screen,
	 * above the click if there is no room below */
	QPointer<QWidget> guard(popup);
	QPointer<QMainWindow> win(window);
	QTimer::singleShot(0, popup, [guard, win, globalPos]() {
		if (!guard || !win)
			return;
		QScreen *screen = QGuiApplication::screenAt(globalPos);
		if (!screen)
			screen = win->screen();
		const QRect avail = screen->availableGeometry();
		QRect g = guard->frameGeometry();
		if (g.bottom() > avail.bottom())
			g.moveBottom(std::max(avail.top() + g.height() - 1, globalPos.y() - 12));
		g.moveBottom(std::min(g.bottom(), avail.bottom()));
		g.moveTop(std::max(g.top(), avail.top()));
		g.moveLeft(std::clamp(g.left(), avail.left(), std::max(avail.left(), avail.right() - g.width())));
		guard->move(g.topLeft());
	});
}

/* Put the dock into its area at position index (along orient), behind
 * index-1; docks that were there move after it, tabs stay together */
static void InsertAt(QMainWindow *window, QDockWidget *dock, Qt::DockWidgetArea area, Qt::Orientation orient, int index)
{
	const QList<Group> groups = Groups(window, area, dock, orient);
	/* Keep the width (left/right) or height (top/bottom) of the area */
	const bool sideArea = area == Qt::LeftDockWidgetArea || area == Qt::RightDockWidgetArea;
	const int extent =
		groups.isEmpty() ? 0 : (sideArea ? groups.first().geometry.width() : groups.first().geometry.height());
	window->addDockWidget(area, dock, orient);
	dock->setFloating(false);
	dock->show();
	if (index < 0 || index >= groups.size()) {
		if (extent > 0)
			window->resizeDocks({dock}, {extent}, sideArea ? Qt::Horizontal : Qt::Vertical);
		return;
	}

	QDockWidget *previous = dock;
	for (int i = index; i < groups.size(); i++) {
		const Group &group = groups[i];
		window->splitDockWidget(previous, group.rep, orient);
		for (QDockWidget *member : group.members)
			if (member != group.rep)
				window->tabifyDockWidget(group.rep, member);
		group.rep->raise();
		previous = group.rep;
	}
	if (extent > 0)
		window->resizeDocks({dock}, {extent}, sideArea ? Qt::Horizontal : Qt::Vertical);
}

void DockSnap::Place(QDockWidget *dock, Zone zone, bool wholeGroup)
{
	if (!window || !dock)
		return;

	if (QWidget *group = FloatingGroup(dock)) {
		if (wholeGroup && zone == Floating) {
			QRect g(QPoint(), group->size().expandedTo(QSize(360, 420)));
			g.moveCenter(window->geometry().center());
			group->setGeometry(g);
			group->raise();
			return;
		}
		if (wholeGroup) {
			/* This dock first, the others become its tabs again */
			const QList<QDockWidget *> members = MembersOf(dock);
			Ungroup(group);
			Place(dock, zone);
			for (QDockWidget *member : members) {
				if (member == dock)
					continue;
				/* Qt only docks what has a place in the main window */
				window->tabifyDockWidget(dock, member);
				member->setFloating(false);
				member->show();
			}
			dock->raise();
			return;
		}
		/* Out of the group: a window of its own first */
		dock->setFloating(true);
	}

	if (zone != Floating && LayoutStuck())
		Renew();
	dock->setFloating(false);
	switch (zone) {
	case LeftFull:
		window->addDockWidget(Qt::LeftDockWidgetArea, dock, Qt::Horizontal);
		dock->setFloating(false);
		dock->show();
		window->resizeDocks({dock}, {320}, Qt::Horizontal);
		break;
	case RightFull:
		window->addDockWidget(Qt::RightDockWidgetArea, dock, Qt::Horizontal);
		dock->setFloating(false);
		dock->show();
		window->resizeDocks({dock}, {320}, Qt::Horizontal);
		break;
	case LeftTop:
		InsertAt(window, dock, Qt::LeftDockWidgetArea, Qt::Vertical, 0);
		break;
	case LeftBottom:
		InsertAt(window, dock, Qt::LeftDockWidgetArea, Qt::Vertical, -1);
		break;
	case RightTop:
		InsertAt(window, dock, Qt::RightDockWidgetArea, Qt::Vertical, 0);
		break;
	case RightBottom:
		InsertAt(window, dock, Qt::RightDockWidgetArea, Qt::Vertical, -1);
		break;
	case BottomFull:
		window->addDockWidget(Qt::BottomDockWidgetArea, dock, Qt::Vertical);
		dock->setFloating(false);
		dock->show();
		window->resizeDocks({dock}, {240}, Qt::Vertical);
		break;
	case BottomLeft:
		InsertAt(window, dock, Qt::BottomDockWidgetArea, Qt::Horizontal, 0);
		break;
	case BottomMiddle: {
		const int count = Groups(window, Qt::BottomDockWidgetArea, dock, Qt::Horizontal).size();
		InsertAt(window, dock, Qt::BottomDockWidgetArea, Qt::Horizontal, (count + 1) / 2);
		break;
	}
	case BottomRight:
		InsertAt(window, dock, Qt::BottomDockWidgetArea, Qt::Horizontal, -1);
		break;
	case TopFull:
		window->addDockWidget(Qt::TopDockWidgetArea, dock, Qt::Vertical);
		dock->setFloating(false);
		dock->show();
		window->resizeDocks({dock}, {200}, Qt::Vertical);
		break;
	case Floating: {
		dock->setFloating(true);
		dock->show();
		QRect g(QPoint(), QSize(std::max(dock->width(), 360), std::max(dock->height(), 420)));
		g.moveCenter(window->geometry().center());
		dock->setGeometry(g);
		break;
	}
	}
	dock->raise();
}

#ifdef _WIN32
/* Native placement: the monitor's work area in real pixels, without the
 * invisible resize borders Windows adds around the window */
static void PlaceNative(QWidget *window, HMONITOR monitor, const QRectF &rel)
{
	MONITORINFO info = {};
	info.cbSize = sizeof(info);
	if (!GetMonitorInfoW(monitor, &info))
		return;
	const RECT work = info.rcWork;
	const int w = work.right - work.left, h = work.bottom - work.top;
	RECT target;
	target.left = work.left + (LONG)qRound(rel.x() * w);
	target.top = work.top + (LONG)qRound(rel.y() * h);
	target.right = work.left + (LONG)qRound((rel.x() + rel.width()) * w);
	target.bottom = work.top + (LONG)qRound((rel.y() + rel.height()) * h);

	HWND hwnd = reinterpret_cast<HWND>(window->winId());
	RECT outer, visible;
	GetWindowRect(hwnd, &outer);
	visible = outer;
	using DwmAttr = HRESULT(WINAPI *)(HWND, DWORD, PVOID, DWORD);
	static DwmAttr dwmAttr = reinterpret_cast<DwmAttr>(
		reinterpret_cast<void *>(GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmGetWindowAttribute")));
	if (dwmAttr)
		dwmAttr(hwnd, 9 /* DWMWA_EXTENDED_FRAME_BOUNDS */, &visible, sizeof(visible));

	const LONG left = visible.left - outer.left, top = visible.top - outer.top;
	const LONG right = outer.right - visible.right, bottom = outer.bottom - visible.bottom;
	SetWindowPos(hwnd, nullptr, target.left - left, target.top - top, (target.right - target.left) + left + right,
		     (target.bottom - target.top) + top + bottom, SWP_NOZORDER | SWP_NOACTIVATE);
}
#endif

void DockSnap::PlaceOnScreen(QDockWidget *dock, QScreen *screen, const QRectF &rel, bool wholeGroup)
{
	if (!dock || !screen)
		return;
	/* The window to move: the dock itself, or the one it shares with others */
	QWidget *win = wholeGroup ? FloatingGroup(dock) : nullptr;
	if (!win) {
		dock->setFloating(true);
		win = dock;
	}
	win->show();
#ifdef _WIN32
	if (HMONITOR monitor = MonitorHandle(screen)) {
		PlaceNative(win, monitor, rel);
		/* Moving to a monitor with other scaling resizes the window once
		 * more: place it again when that is done */
		QPointer<QWidget> guard(win);
		QTimer::singleShot(150, win, [guard, monitor, rel]() {
			if (guard && guard->isWindow())
				PlaceNative(guard, monitor, rel);
		});
		win->raise();
		win->activateWindow();
		return;
	}
#endif
	const QRect area = screen->availableGeometry();
	QRect target(area.x() + qRound(rel.x() * area.width()), area.y() + qRound(rel.y() * area.height()),
		     qRound(rel.width() * area.width()), qRound(rel.height() * area.height()));

	/* First onto the monitor (its scaling may differ), then the size; the
	 * frame (title bar) is part of the field */
	win->move(target.topLeft());
	const QRect frame = win->frameGeometry();
	const QRect inner = win->geometry();
	const QMargins margins(inner.left() - frame.left(), inner.top() - frame.top(), frame.right() - inner.right(),
			       frame.bottom() - inner.bottom());
	win->setGeometry(target.marginsRemoved(margins));
	win->raise();
	win->activateWindow();

	/* Windows places the frame a little differently (scaling, borders):
	 * measure once it is there and correct position and size */
	QPointer<QWidget> guard(win);
	QTimer::singleShot(80, win, [guard, target]() {
		if (!guard || !guard->isWindow())
			return;
		const QRect actual = guard->frameGeometry();
		const QPoint shift = target.topLeft() - actual.topLeft();
		const QSize grow = target.size() - actual.size();
		if (shift.isNull() && grow.isNull())
			return;
		guard->setGeometry(QRect(guard->geometry().topLeft() + shift, guard->geometry().size() + grow));
	});
}
