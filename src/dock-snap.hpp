/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QRect>

#include <functional>

class QDockWidget;
class QMainWindow;
class QPainter;
class QRectF;
class QScreen;
class QString;

/* The number Windows gives a monitor (DISPLAY3 -> "3"), else its position */
QString DockSnapScreenNumber(QScreen *screen, int index);
/* The monitors as arranged in Windows (as in the snap popup); a click selects one */
class QWidget;
QWidget *CreateDockSnapMonitorMap(QScreen *obsScreen, QScreen *selected, std::function<void(QScreen *)> onSelect,
				  QWidget *parent);

/* Monitors and fields are drawn in white on a dark ground. A light OBS theme
 * has none: this paints it first. Nothing to do with a dark theme. */
void PaintDarkGround(QPainter &p, const QRectF &rect, double radius);

/* Every dock of the OBS window, also those in a floating window with tabs:
 * Qt puts these into a window of their own, between OBS and the dock */
QList<QDockWidget *> AllDocks(const QMainWindow *window);
/* That window, or nullptr if the dock is docked or floats alone */
QWidget *FloatingGroup(const QDockWidget *dock);
/* The dock whose tab is in front there */
QDockWidget *FrontDock(const QWidget *group);
/* Brings the tab of a dock to the front. QDockWidget::raise does nothing in a
 * floating group. */
void RaiseTab(QDockWidget *dock);

/* Snap layouts for docks, like the ones Windows 11 shows on the maximize
 * button: small pictures of the OBS window, a click on a field puts the dock
 * there. Opened by right-clicking a dock's title bar, or from the layout bar
 * (then the dock is chosen in the popup). */
class DockSnap : public QObject {
	Q_OBJECT

public:
	static DockSnap *Instance();
	void Install(QMainWindow *window);

	/* dock may be nullptr: the popup then offers a list of docks. With
	 * wholeGroup, all docks that float together with this one are placed */
	void ShowPopup(QDockWidget *dock, const QPoint &globalPos, bool wholeGroup = false);

	enum Zone {
		LeftFull,
		LeftTop,
		LeftBottom,
		RightFull,
		RightTop,
		RightBottom,
		BottomFull,
		BottomLeft,
		BottomMiddle,
		BottomRight,
		TopFull,
		Floating,
	};
	/* A dock from a floating group leaves it, unless wholeGroup is set */
	void Place(QDockWidget *dock, Zone zone, bool wholeGroup = false);
	/* Floating, filling part of a monitor (rel: 0..1 of its work area) */
	void PlaceOnScreen(QDockWidget *dock, class QScreen *screen, const class QRectF &rel, bool wholeGroup = false);
	/* The same for several docks as tabs of one window. front may be nullptr.
	 * Docks that share the window already but are not in the list leave it,
	 * unless keepOthers is set. */
	void PlaceTabs(const QList<QDockWidget *> &docks, QDockWidget *front, class QScreen *screen,
		       const class QRectF &rel, bool keepOthers = false);
	/* Out of its group, into a window of its own a little beside it */
	void TakeOut(QDockWidget *dock);

	/* Position and size of the floating windows, JSON:
	 * [{"docks": ["<object name>", …], "areas": [<Qt::DockWidgetArea>, …],
	 *   "rect": [x, y, w, h]}]. Needed on top
	 * of QMainWindow::saveState: Qt restores a group a title bar too low,
	 * again with every restart, and does not save docks at all that were
	 * taken out of a group. */
	QByteArray SaveGroups() const;
	void RestoreGroups(const QByteArray &json);
	/* A click on a floating title bar starts a drag in Qt. It ends with the next
	 * mouse move there, not with the release. Restoring a state before that
	 * crashes. Leaves a real drag alone, unless always is set. */
	void EndDrag(bool always = false);
	/* QMainWindow::saveState without old places. A dock that was in a group
	 * leaves entries behind in Qt's layout. They are saved as well, and the
	 * first one wins when the state is restored: the dock would be gone. */
	QByteArray SaveState() const;
	/* QMainWindow::restoreState for any number of floating groups. Qt 6.11
	 * dissolves all groups before it restores the next one, so that only the
	 * last one of the state would be left. */
	bool Restore(const QByteArray &state);
	/* At startup OBS has restored its state itself: once more if needed */
	void RestoreStartup();
	/* Restores the present arrangement once more. Floating docks flash up. */
	void Renew();

signals:
	/* Renew as soon as no mouse button is down */
	void RenewNeeded();

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	DockSnap() = default;
	void Watch(QDockWidget *dock);
	void WatchGroup(QDockWidget *dock);
	void UpdateGroupTitle(QWidget *group);
	void SetGroupedDragging(bool on);
	void DockBack(QDockWidget *dock);
	/* Makes every dock of a group (without one: of all groups) float alone. Qt
	 * closes a group in the middle of restoreState otherwise and leaves its
	 * last dock floating, whatever the saved state says. */
	void Ungroup(const QWidget *group = nullptr);
	void MakeTabs(const QList<QDockWidget *> &docks, const QDockWidget *front);
	void Unpark();
	bool LayoutStuck() const;
	void WatchReset();
	void Tidy();

	QMainWindow *window = nullptr;
	/* A floating dock that is about to get another parent, and where it was */
	QPointer<QDockWidget> leaving;
	QRect leavingGeometry;
	/* A floating dock while another one is dragged over it */
	QPointer<QDockWidget> hovered;
	QRect hoveredGeometry;
	/* Groups that are kept away from Qt while it restores another one */
	QList<QPointer<QWidget>> parked;
	bool ungrouping = false;
	bool tidyPending = false;
	bool groupsBeforeReset = false;
};
