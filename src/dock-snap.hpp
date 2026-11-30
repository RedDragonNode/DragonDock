/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#pragma once

#include <QObject>
#include <QPoint>

#include <functional>

class QDockWidget;
class QMainWindow;
class QScreen;
class QString;

/* The number Windows gives a monitor (DISPLAY3 -> "3"), else its position */
QString DockSnapScreenNumber(QScreen *screen, int index);
/* The monitors as arranged in Windows (as in the snap popup); a click selects one */
class QWidget;
QWidget *CreateDockSnapMonitorMap(QScreen *obsScreen, QScreen *selected, std::function<void(QScreen *)> onSelect,
				  QWidget *parent);

/* Snap layouts for docks, like the ones Windows 11 shows on the maximize
 * button: small pictures of the OBS window, a click on a field puts the dock
 * there. Opened by right-clicking a dock's title bar, or from the layout bar
 * (then the dock is chosen in the popup). */
class DockSnap : public QObject {
	Q_OBJECT

public:
	static DockSnap *Instance();
	void Install(QMainWindow *window);

	/* dock may be nullptr: the popup then offers a list of docks */
	void ShowPopup(QDockWidget *dock, const QPoint &globalPos);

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
	void Place(QDockWidget *dock, Zone zone);
	/* Floating, filling part of a monitor (rel: 0..1 of its work area) */
	void PlaceOnScreen(QDockWidget *dock, class QScreen *screen, const class QRectF &rel);

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	DockSnap() = default;
	void Watch(QDockWidget *dock);

	QMainWindow *window = nullptr;
};
