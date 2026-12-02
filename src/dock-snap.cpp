/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#include "dock-snap.hpp"

#include <obs-module.h>

#include <QAction>
#include <QChildEvent>
#include <QComboBox>
#include <QLineEdit>
#include <QCompleter>
#include <QContextMenuEvent>
#include <QDockWidget>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include <algorithm>
#include <functional>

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

class SnapPopup : public QFrame {
public:
	SnapPopup(QMainWindow *window, QDockWidget *fixedDock) : QFrame(nullptr, Qt::Popup), window(window)
	{
		setAttribute(Qt::WA_DeleteOnClose);
		setObjectName(QStringLiteral("dragondockSnapPopup"));
		setStyleSheet(QStringLiteral("#dragondockSnapPopup { background: #1b1b1b; border: 1px solid #4a1018;"
					     " border-radius: 10px; }"));

		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(12, 10, 12, 10);
		layout->setSpacing(8);

		if (fixedDock) {
			dock = fixedDock;
			auto *title = new QLabel(T("Snap.Title").arg(fixedDock->windowTitle()), this);
			QFont f = title->font();
			f.setBold(true);
			title->setFont(f);
			layout->addWidget(title);
		} else {
			/* From the layout bar: choose the dock first */
			auto *row = new QHBoxLayout();
			row->addWidget(new QLabel(T("Snap.Dock"), this));
			combo = new QComboBox(this);
			QList<QDockWidget *> docks =
				window->findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly);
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
				DockSnap::Instance()->Place(target, zone.zone);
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
		if (current && current->isFloating() && current->screen())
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
					DockSnap::Instance()->PlaceOnScreen(target, screen, zone.rect);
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

static bool Shown(QDockWidget *dock)
{
	return dock->toggleViewAction()->isChecked();
}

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

DockSnap *DockSnap::Instance()
{
	static DockSnap *instance = new DockSnap();
	return instance;
}

void DockSnap::Install(QMainWindow *mainWindow)
{
	window = mainWindow;
	window->installEventFilter(this);
	for (QDockWidget *dock : window->findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly))
		Watch(dock);
}

void DockSnap::Watch(QDockWidget *dock)
{
	if (dock->property("dragondockSnap").toBool())
		return;
	dock->setProperty("dragondockSnap", true);
	dock->installEventFilter(this);
}

bool DockSnap::eventFilter(QObject *watched, QEvent *event)
{
	/* Docks added later (plugins, canvas docks) */
	if (watched == window && event->type() == QEvent::ChildAdded) {
		if (auto *dock = qobject_cast<QDockWidget *>(static_cast<QChildEvent *>(event)->child()))
			Watch(dock);
		return false;
	}

	auto *dock = qobject_cast<QDockWidget *>(watched);
	if (!dock)
		return false;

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

void DockSnap::ShowPopup(QDockWidget *dock, const QPoint &globalPos)
{
	if (!window)
		return;
	auto *popup = new SnapPopup(window, dock);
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

void DockSnap::Place(QDockWidget *dock, Zone zone)
{
	if (!window || !dock)
		return;

	dock->setFloating(false);
	switch (zone) {
	case LeftFull:
		window->addDockWidget(Qt::LeftDockWidgetArea, dock, Qt::Horizontal);
		dock->show();
		window->resizeDocks({dock}, {320}, Qt::Horizontal);
		break;
	case RightFull:
		window->addDockWidget(Qt::RightDockWidgetArea, dock, Qt::Horizontal);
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

void DockSnap::PlaceOnScreen(QDockWidget *dock, QScreen *screen, const QRectF &rel)
{
	if (!dock || !screen)
		return;
#ifdef _WIN32
	if (HMONITOR monitor = MonitorHandle(screen)) {
		dock->setFloating(true);
		dock->show();
		PlaceNative(dock, monitor, rel);
		/* Moving to a monitor with other scaling resizes the window once
		 * more: place it again when that is done */
		QPointer<QDockWidget> guard(dock);
		QTimer::singleShot(150, dock, [guard, monitor, rel]() {
			if (guard && guard->isFloating())
				PlaceNative(guard, monitor, rel);
		});
		dock->raise();
		dock->activateWindow();
		return;
	}
#endif
	const QRect area = screen->availableGeometry();
	QRect target(area.x() + qRound(rel.x() * area.width()), area.y() + qRound(rel.y() * area.height()),
		     qRound(rel.width() * area.width()), qRound(rel.height() * area.height()));

	dock->setFloating(true);
	dock->show();
	/* First onto the monitor (its scaling may differ), then the size; the
	 * frame (title bar) is part of the field */
	dock->move(target.topLeft());
	const QRect frame = dock->frameGeometry();
	const QRect inner = dock->geometry();
	const QMargins margins(inner.left() - frame.left(), inner.top() - frame.top(), frame.right() - inner.right(),
			       frame.bottom() - inner.bottom());
	dock->setGeometry(target.marginsRemoved(margins));
	dock->raise();
	dock->activateWindow();

	/* Windows places the frame a little differently (scaling, borders):
	 * measure once it is there and correct position and size */
	QPointer<QDockWidget> guard(dock);
	QTimer::singleShot(80, dock, [guard, target]() {
		if (!guard || !guard->isFloating())
			return;
		const QRect actual = guard->frameGeometry();
		const QPoint shift = target.topLeft() - actual.topLeft();
		const QSize grow = target.size() - actual.size();
		if (shift.isNull() && grow.isNull())
			return;
		guard->setGeometry(QRect(guard->geometry().topLeft() + shift, guard->geometry().size() + grow));
	});
}
