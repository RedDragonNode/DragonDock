/*
DragonDock - extended docks for OBS Studio
Copyright (C) 2026 RedDragonNode

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#include "dock-layout-editor.hpp"
#include "ask.hpp"
#include "dock-snap.hpp"
#include "layout-manager.hpp"
#include "integration.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/platform.h>

#include <QAbstractButton>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QDockWidget>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHash>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QSignalBlocker>
#include <QMainWindow>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QTabWidget>
#include <QKeySequence>
#include <QFrame>
#include <QScrollArea>
#include <QShortcut>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

static QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

static const char *kDockMime = "application/x-dragondock-dock";
static const QColor kAccent(0xD9, 0x2E, 0x45);

/* ---- Splits -------------------------------------------------------------- */

int DockPatternCount()
{
	return 7;
}

QList<QRectF> DockPatternFields(int pattern)
{
	switch (pattern) {
	case 1:
		return {QRectF(0, 0, 0.5, 1), QRectF(0.5, 0, 0.5, 1)};
	case 2:
		return {QRectF(0, 0, 2.0 / 3, 1), QRectF(2.0 / 3, 0, 1.0 / 3, 1)};
	case 3:
		return {QRectF(0, 0, 1.0 / 3, 1), QRectF(1.0 / 3, 0, 1.0 / 3, 1), QRectF(2.0 / 3, 0, 1.0 / 3, 1)};
	case 4:
		return {QRectF(0, 0, 0.5, 1), QRectF(0.5, 0, 0.5, 0.5), QRectF(0.5, 0.5, 0.5, 0.5)};
	case 5:
		return {QRectF(0, 0, 0.5, 0.5), QRectF(0.5, 0, 0.5, 0.5), QRectF(0, 0.5, 0.5, 0.5),
			QRectF(0.5, 0.5, 0.5, 0.5)};
	case 6:
		return {QRectF(0, 0, 1, 0.5), QRectF(0, 0.5, 1, 0.5)};
	default:
		return {QRectF(0, 0, 1, 1)};
	}
}

static QString PatternFile()
{
	char *path = obs_module_config_path("dock-patterns.json");
	const QString file = QString::fromUtf8(path ? path : "");
	bfree(path);
	return file;
}

QList<CustomDockPattern> CustomDockPatterns()
{
	QList<CustomDockPattern> list;
	QFile file(PatternFile());
	if (!file.open(QIODevice::ReadOnly))
		return list;
	for (const QJsonValue &v : QJsonDocument::fromJson(file.readAll()).array()) {
		const QJsonObject o = v.toObject();
		CustomDockPattern p;
		p.id = o.value(QStringLiteral("id")).toString();
		p.name = o.value(QStringLiteral("name")).toString();
		for (const QJsonValue &f : o.value(QStringLiteral("fields")).toArray()) {
			const QJsonArray a = f.toArray();
			if (a.size() == 4)
				p.fields << QRectF(a[0].toDouble(), a[1].toDouble(), a[2].toDouble(), a[3].toDouble());
		}
		if (!p.id.isEmpty())
			list << p;
	}
	return list;
}

void SetCustomDockPatterns(const QList<CustomDockPattern> &patterns)
{
	QJsonArray array;
	for (const CustomDockPattern &p : patterns) {
		QJsonArray fields;
		for (const QRectF &f : p.fields)
			fields.append(QJsonArray{f.x(), f.y(), f.width(), f.height()});
		array.append(QJsonObject{{QStringLiteral("id"), p.id},
					 {QStringLiteral("name"), p.name},
					 {QStringLiteral("fields"), fields}});
	}
	const QString path = PatternFile();
	QDir().mkpath(QFileInfo(path).absolutePath());
	QFile file(path);
	if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
		file.write(QJsonDocument(array).toJson());
}

/* "3" for a built-in split, the id for an own one */
static QList<QRectF> FieldsOfKey(const QString &key)
{
	bool number = false;
	const int pattern = key.toInt(&number);
	if (number)
		return DockPatternFields(pattern);
	for (const CustomDockPattern &p : CustomDockPatterns())
		if (p.id == key)
			return p.fields;
	return DockPatternFields(0);
}

QList<QRectF> DockArrangementFields(const QJsonObject &monitor)
{
	const QString custom = monitor.value(QStringLiteral("custom")).toString();
	if (!custom.isEmpty())
		return FieldsOfKey(custom);
	return DockPatternFields(monitor.value(QStringLiteral("pattern")).toInt());
}

void DockField::Add(const QStringList &names, const QString &inFront)
{
	for (const QString &name : names)
		if (!docks.contains(name))
			docks << name;
	front = inFront;
}

bool DockField::Remove(const QStringList &names)
{
	if (!docks.removeIf([&names](const QString &name) { return names.contains(name); }))
		return false;
	if (!docks.contains(front))
		front = docks.value(0);
	return true;
}

/* Whether a floating window is in a field of the editor. One that does not get
 * as small as the field still starts in its corner. */
bool InDockField(const QRect &window, const QScreen *screen, const QRectF &rel)
{
	const QRect avail = screen->availableGeometry();
	const QRectF field(avail.x() + rel.x() * avail.width(), avail.y() + rel.y() * avail.height(),
			   rel.width() * avail.width(), rel.height() * avail.height());
	const QPointF corner = window.topLeft() - field.topLeft();
	return field.contains(window.center()) || (std::abs(corner.x()) < 40 && std::abs(corner.y()) < 60);
}

QList<DockField> DockArrangementDocks(const QJsonObject &monitor)
{
	QList<DockField> list;
	for (const QJsonValue &value : monitor.value(QStringLiteral("fields")).toArray()) {
		DockField field;
		if (value.isObject()) {
			const QJsonObject o = value.toObject();
			for (const QJsonValue &name : o.value(QStringLiteral("tabs")).toArray())
				if (!name.toString().isEmpty())
					field.docks << name.toString();
			field.front = o.value(QStringLiteral("front")).toString();
		} else if (!value.toString().isEmpty()) {
			field.docks << value.toString();
		}
		if (!field.docks.contains(field.front))
			field.front = field.docks.value(0);
		list << field;
	}
	return list;
}

QJsonArray DockArrangementJson(const QList<DockField> &fields)
{
	QJsonArray array;
	for (const DockField &field : fields) {
		if (field.docks.size() > 1)
			array.append(QJsonObject{{QStringLiteral("tabs"), QJsonArray::fromStringList(field.docks)},
						 {QStringLiteral("front"), field.front}});
		else
			array.append(field.docks.value(0));
	}
	return array;
}

namespace {

/* Wraps its items into rows */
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
		QSize size(0, 30);
		for (QLayoutItem *item : items)
			size = size.expandedTo(item->minimumSize());
		return size;
	}

private:
	int Arrange(const QRect &rect, bool apply) const
	{
		const int gap = 8;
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

/* Grey explanations, readable on light and dark */
QString HintStyle()
{
	return obs_frontend_is_theme_dark() ? QStringLiteral("color: #999") : QStringLiteral("color: #555");
}

/* A dock in the list: drag it into a field */
class DockChip : public QLabel {
public:
	DockChip(const QString &dockName, const QString &title, QWidget *parent)
		: QLabel(title, parent),
		  dockName(dockName)
	{
		setCursor(Qt::OpenHandCursor);
		setStyleSheet(
			QStringLiteral("QLabel { padding: 8px 14px; border-radius: 6px;"
				       " border: 1px solid rgba(%1,0.25); background: rgba(%1,0.06); }"
				       "QLabel:hover { border-color: #D92E45; background: rgba(217,46,69,0.18); }")
				.arg(obs_frontend_is_theme_dark() ? QStringLiteral("255,255,255")
								  : QStringLiteral("0,0,0")));
	}

protected:
	void mousePressEvent(QMouseEvent *event) override
	{
		if (event->button() == Qt::LeftButton)
			pressPos = event->position().toPoint();
	}

	void mouseMoveEvent(QMouseEvent *event) override
	{
		if (!(event->buttons() & Qt::LeftButton) ||
		    (event->position().toPoint() - pressPos).manhattanLength() < QApplication::startDragDistance())
			return;
		auto *drag = new QDrag(this);
		auto *mime = new QMimeData();
		mime->setData(QString::fromLatin1(kDockMime), dockName.toUtf8());
		drag->setMimeData(mime);
		drag->setPixmap(grab());
		drag->setHotSpot(event->position().toPoint());
		drag->exec(Qt::MoveAction);
	}

private:
	QString dockName;
	QPoint pressPos;
};

/* A small picture of a split */
class PatternButton : public QAbstractButton {
public:
	PatternButton(const QList<QRectF> &fields, const QString &tip, QWidget *parent)
		: QAbstractButton(parent),
		  fields(fields)
	{
		setCheckable(true);
		setFixedSize(96, 60);
		setCursor(Qt::PointingHandCursor);
		setToolTip(tip);
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		const QRectF frame = QRectF(rect()).adjusted(2, 2, -2, -2);
		PaintDarkGround(p, frame, 6);
		p.setPen(QPen(isChecked() ? kAccent : QColor(255, 255, 255, underMouse() ? 120 : 60), 2));
		p.setBrush(isChecked() ? QColor(217, 46, 69, 40) : Qt::transparent);
		p.drawRoundedRect(frame, 6, 6);
		const QRectF inner = frame.adjusted(6, 6, -6, -6);
		for (const QRectF &f : fields) {
			const QRectF r(inner.x() + f.x() * inner.width(), inner.y() + f.y() * inner.height(),
				       f.width() * inner.width(), f.height() * inner.height());
			p.setPen(Qt::NoPen);
			p.setBrush(QColor(255, 255, 255, isChecked() ? 140 : 80));
			p.drawRoundedRect(r.adjusted(1.5, 1.5, -1.5, -1.5), 2, 2);
		}
	}

	void enterEvent(QEnterEvent *) override { update(); }
	void leaveEvent(QEvent *) override { update(); }

private:
	QList<QRectF> fields;
};

/* The monitor shape inside a widget */
static QRectF MonitorRect(const QRect &widget, const QSize &aspect)
{
	const QRectF area = QRectF(widget).adjusted(20, 10, -20, -10);
	const double ratio = (double)aspect.width() / std::max(1, aspect.height());
	double w = area.width(), h = w / ratio;
	if (h > area.height()) {
		h = area.height();
		w = h * ratio;
	}
	return QRectF(area.center().x() - w / 2, area.center().y() - h / 2, w, h);
}

/* The selected monitor large, with the fields of its split: drop a dock into a
 * field, drag it from one field to another, the x takes it out. Several docks
 * in one field are tabs: a click brings one to the front, beside them all of
 * them can be dragged at once. */
class FieldsView : public QWidget {
public:
	explicit FieldsView(QWidget *parent) : QWidget(parent)
	{
		setAcceptDrops(true);
		setMouseTracking(true);
		setMinimumHeight(240);
	}

	QSize aspect = QSize(16, 9);
	QList<QRectF> fields;
	QList<DockField> docks; /* per field */
	std::function<QString(const QString &)> titleOf;
	std::function<void(int field, const QStringList &docks)> onDrop;
	std::function<void(int field, const QString &dock)> onRemove;
	std::function<void(int field, const QString &dock)> onFront;

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		const QRectF screen = MonitorRect(rect(), aspect);
		PaintDarkGround(p, screen, 10);
		p.setPen(QPen(QColor(255, 255, 255, 70), 2));
		p.setBrush(QColor(0, 0, 0, 90));
		p.drawRoundedRect(screen, 10, 10);
		for (int i = 0; i < fields.size(); i++) {
			const QRectF r = FieldRect(i);
			const qsizetype count = Names(i).size();
			const bool hot = i == dropField || (i == hoverField && count);
			p.setPen(QPen(hot ? kAccent : QColor(255, 255, 255, 90), hot ? 3 : 1.5,
				      count ? Qt::SolidLine : Qt::DashLine));
			p.setBrush(count ? QColor(217, 46, 69, count > 1 ? 40 : 70)
					 : QColor(255, 255, 255, i == dropField ? 30 : 10));
			p.drawRoundedRect(r, 8, 8);
			p.setFont(font());
			if (!count) {
				p.setPen(QColor(255, 255, 255, 120));
				p.drawText(r, Qt::AlignCenter | Qt::TextWordWrap, T("DockEditor.DropHere"));
				continue;
			}
			if (i == dropField) {
				p.setPen(Qt::white);
				p.drawText(r.adjusted(10, 10, -10, -10), Qt::AlignHCenter | Qt::AlignBottom,
					   T("DockEditor.DropTab"));
			}
			if (count == 1) {
				QFont f = font();
				f.setBold(true);
				f.setPointSizeF(f.pointSizeF() * 1.3);
				p.setFont(f);
				p.setPen(Qt::white);
				p.drawText(r.adjusted(10, 10, -10, -10), Qt::AlignCenter | Qt::TextWordWrap,
					   Title(Names(i).first()));
				PaintClose(p, i, 0);
				continue;
			}
			for (int k = 0; k < count; k++)
				PaintTab(p, i, k);
		}
	}

	void dragEnterEvent(QDragEnterEvent *event) override
	{
		if (event->mimeData()->hasFormat(QString::fromLatin1(kDockMime)))
			event->acceptProposedAction();
	}

	void dragMoveEvent(QDragMoveEvent *event) override
	{
		dropField = FieldAt(event->position());
		if (dropField >= 0)
			event->acceptProposedAction();
		else
			event->ignore();
		update();
	}

	void dragLeaveEvent(QDragLeaveEvent *) override
	{
		dropField = -1;
		update();
	}

	void dropEvent(QDropEvent *event) override
	{
		const int f = FieldAt(event->position());
		dropField = -1;
		update();
		if (f < 0)
			return;
		const QString names = QString::fromUtf8(event->mimeData()->data(QString::fromLatin1(kDockMime)));
		event->acceptProposedAction();
		if (onDrop)
			onDrop(f, names.split(QChar('\n'), Qt::SkipEmptyParts));
	}

	void mouseMoveEvent(QMouseEvent *event) override
	{
		const QPointF pos = event->position();
		if ((event->buttons() & Qt::LeftButton) && pressField >= 0 &&
		    (pos.toPoint() - pressPos).manhattanLength() >= QApplication::startDragDistance()) {
			/* Drag a placed dock into another field, or all of this one */
			QStringList names = Names(pressField);
			if (pressTab >= 0)
				names = names.mid(pressTab, 1);
			pressField = -1;
			if (!names.isEmpty()) {
				auto *drag = new QDrag(this);
				auto *mime = new QMimeData();
				mime->setData(QString::fromLatin1(kDockMime), names.join(QChar('\n')).toUtf8());
				drag->setMimeData(mime);
				drag->exec(Qt::MoveAction);
			}
			return;
		}
		const int field = FieldAt(pos);
		const int tab = TabAt(field, pos);
		const bool close = tab >= 0 && CloseRect(field, tab).contains(pos);
		if (field != hoverField || tab != hoverTab || close != hoverClose) {
			hoverField = field;
			hoverTab = tab;
			hoverClose = close;
			setCursor(close ? Qt::PointingHandCursor
					: (Names(field).isEmpty() ? Qt::ArrowCursor : Qt::OpenHandCursor));
			update();
		}
	}

	void leaveEvent(QEvent *) override
	{
		hoverField = hoverTab = -1;
		hoverClose = false;
		update();
	}

	void mousePressEvent(QMouseEvent *event) override
	{
		if (event->button() != Qt::LeftButton)
			return;
		const QPointF pos = event->position();
		const int field = FieldAt(pos);
		const int tab = TabAt(field, pos);
		if (tab >= 0 && CloseRect(field, tab).contains(pos)) {
			if (onRemove)
				onRemove(field, Names(field).value(tab));
			return;
		}
		pressField = field;
		pressTab = tab;
		pressPos = pos.toPoint();
	}

	void mouseReleaseEvent(QMouseEvent *event) override
	{
		const int field = std::exchange(pressField, -1);
		if (event->button() == Qt::LeftButton && field >= 0 && pressTab >= 0 && Names(field).size() > 1 &&
		    onFront)
			onFront(field, Names(field).value(pressTab));
	}

private:
	QStringList Names(int field) const { return docks.value(field).docks; }

	QString Title(const QString &name) const { return titleOf ? titleOf(name) : name; }

	QRectF FieldRect(int i) const
	{
		const QRectF s = MonitorRect(rect(), aspect).adjusted(8, 8, -8, -8);
		const QRectF f = fields[i];
		return QRectF(s.x() + f.x() * s.width(), s.y() + f.y() * s.height(), f.width() * s.width(),
			      f.height() * s.height())
			.adjusted(5, 5, -5, -5);
	}

	/* One dock fills the field, several are listed one below the other */
	QRectF TabRect(int i, int tab) const
	{
		const QRectF r = FieldRect(i);
		const qsizetype count = Names(i).size();
		if (count < 2)
			return r;
		const double gap = 5;
		const QRectF area = r.adjusted(12, 12, -12, -12);
		const double h = std::clamp((area.height() - (count - 1) * gap) / count, 12.0, 36.0);
		const double w = std::min(area.width(), 380.0);
		const double top = area.center().y() - (count * h + (count - 1) * gap) / 2;
		return QRectF(area.center().x() - w / 2, top + tab * (h + gap), w, h);
	}

	QRectF CloseRect(int i, int tab) const
	{
		const QRectF r = TabRect(i, tab);
		if (Names(i).size() < 2)
			return QRectF(r.right() - 32, r.top() + 8, 24, 24);
		const double size = std::min(20.0, r.height() - 2);
		return QRectF(r.right() - size - 8, r.center().y() - size / 2, size, size);
	}

	void PaintClose(QPainter &p, int i, int tab) const
	{
		const QRectF x = CloseRect(i, tab);
		const double arm = x.width() * 0.21;
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(0, 0, 0, hoverClose && i == hoverField && tab == hoverTab ? 200 : 120));
		p.drawEllipse(x);
		p.setPen(QPen(Qt::white, 2));
		p.drawLine(x.center() + QPointF(-arm, -arm), x.center() + QPointF(arm, arm));
		p.drawLine(x.center() + QPointF(arm, -arm), x.center() + QPointF(-arm, arm));
	}

	void PaintTab(QPainter &p, int i, int tab) const
	{
		const QRectF r = TabRect(i, tab);
		const QString name = Names(i)[tab];
		const bool front = name == docks[i].front;
		const bool hot = i == hoverField && tab == hoverTab;
		p.setPen(QPen(hot ? kAccent : QColor(255, 255, 255, front ? 140 : 50), hot ? 2 : 1));
		p.setBrush(front ? QColor(217, 46, 69, 170) : QColor(0, 0, 0, 110));
		p.drawRoundedRect(r, 6, 6);

		QRectF text = r.adjusted(12, 0, -36, 0);
		if (front) {
			/* Only where there is room for it */
			const QString hint = T("DockEditor.InFront");
			const double width = QFontMetricsF(font()).horizontalAdvance(hint) + 10;
			if (text.width() > width + 120) {
				p.setFont(font());
				p.setPen(QColor(255, 255, 255, 170));
				p.drawText(text, Qt::AlignRight | Qt::AlignVCenter, hint);
				text.setRight(text.right() - width);
			}
		}
		QFont f = font();
		f.setBold(front);
		p.setFont(f);
		p.setPen(front ? QColor(Qt::white) : QColor(255, 255, 255, 180));
		p.drawText(text, Qt::AlignLeft | Qt::AlignVCenter,
			   QFontMetricsF(f).elidedText(Title(name), Qt::ElideRight, text.width()));
		PaintClose(p, i, tab);
	}

	int FieldAt(const QPointF &pos) const
	{
		for (int i = 0; i < fields.size(); i++)
			if (FieldRect(i).contains(pos))
				return i;
		return -1;
	}

	int TabAt(int field, const QPointF &pos) const
	{
		if (field < 0)
			return -1;
		for (int k = 0; k < Names(field).size(); k++)
			if (TabRect(field, k).contains(pos))
				return k;
		return -1;
	}

	int dropField = -1;
	int hoverField = -1;
	int hoverTab = -1;
	bool hoverClose = false;
	int pressField = -1;
	int pressTab = -1;
	QPoint pressPos;
};

/* Making an own split: click a field to select it, split it, drag any of
 * its four edges (fields on the same line move along), click free space to
 * put a field there again */
class SplitCanvas : public QWidget {
public:
	explicit SplitCanvas(QWidget *parent) : QWidget(parent)
	{
		setMouseTracking(true);
		setMinimumHeight(240);
		setFocusPolicy(Qt::ClickFocus);
	}

	QSize aspect = QSize(16, 9);
	QList<QRectF> fields;
	int selected = -1;
	/* Before a change (for undo) and after it */
	std::function<void()> onBeforeChange;
	std::function<void()> onChanged;
	std::function<void()> onSelected;

	/* The free parts, as cells of the grid all field edges make */
	QList<QRectF> FreeCells() const
	{
		QList<QRectF> cells;
		const QList<double> xs = Lines(true), ys = Lines(false);
		for (int i = 0; i + 1 < xs.size(); i++)
			for (int j = 0; j + 1 < ys.size(); j++) {
				const QRectF c(QPointF(xs[i], ys[j]), QPointF(xs[i + 1], ys[j + 1]));
				if (c.width() > 1e-4 && c.height() > 1e-4 && !Covered(c.center()))
					cells << c;
			}
		return cells;
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		const QRectF screen = MonitorRect(rect(), aspect);
		PaintDarkGround(p, screen, 10);
		p.setPen(QPen(QColor(255, 255, 255, 70), 2));
		p.setBrush(QColor(0, 0, 0, 90));
		p.drawRoundedRect(screen, 10, 10);

		/* Free space: dashed, a click puts a field there */
		QFont small = font();
		for (const QRectF &c : FreeCells()) {
			const QRectF r = ToWidget(c).adjusted(3, 3, -3, -3);
			p.setPen(QPen(QColor(255, 255, 255, hoverFree && r.contains(hoverPos) ? 160 : 70), 1.5,
				      Qt::DashLine));
			p.setBrush(hoverFree && r.contains(hoverPos) ? QColor(255, 255, 255, 25) : Qt::transparent);
			p.drawRect(r);
			p.setFont(small);
			p.setPen(QColor(255, 255, 255, 140));
			p.drawText(r, Qt::AlignCenter | Qt::TextWordWrap, T("DockEditor.FieldAddHere"));
		}

		QFont f = font();
		f.setBold(true);
		f.setPointSizeF(f.pointSizeF() * 1.4);
		p.setFont(f);
		for (int i = 0; i < fields.size(); i++) {
			const QRectF r = ToWidget(fields[i]).adjusted(2, 2, -2, -2);
			const bool sel = i == selected;
			p.setPen(QPen(sel ? kAccent : QColor(255, 255, 255, 110), sel ? 3 : 1.5));
			p.setBrush(sel ? QColor(217, 46, 69, 70) : QColor(255, 255, 255, 18));
			p.drawRect(r);
			p.setPen(QColor(255, 255, 255, 190));
			p.drawText(r, Qt::AlignCenter,
				   QStringLiteral("%1\n%2 × %3 %")
					   .arg(i + 1)
					   .arg(qRound(fields[i].width() * 100))
					   .arg(qRound(fields[i].height() * 100)));
		}
	}

	void mousePressEvent(QMouseEvent *event) override
	{
		if (event->button() != Qt::LeftButton)
			return;
		const QPointF pos = event->position();
		int field = -1;
		int side = EdgeAt(pos, field);
		if (side >= 0) {
			StartDrag(field, side);
			return;
		}
		const QPointF rel = ToRel(pos);
		for (int i = 0; i < fields.size(); i++)
			if (fields[i].contains(rel)) {
				selected = i;
				update();
				if (onSelected)
					onSelected();
				return;
			}
		/* Free space: a field there, as large as the free part allows */
		if (rel.x() >= 0 && rel.x() <= 1 && rel.y() >= 0 && rel.y() <= 1 && !Covered(rel)) {
			const QRectF added = FreeRegionAt(rel);
			if (!added.isEmpty()) {
				if (onBeforeChange)
					onBeforeChange();
				fields << added;
				selected = fields.size() - 1;
				update();
				if (onChanged)
					onChanged();
				return;
			}
		}
		selected = -1;
		update();
		if (onSelected)
			onSelected();
	}

	void mouseMoveEvent(QMouseEvent *event) override
	{
		const QPointF pos = event->position();
		if (dragging && (event->buttons() & Qt::LeftButton)) {
			MoveEdge(pos);
			return;
		}
		int field = -1;
		const int side = EdgeAt(pos, field);
		const QPointF rel = ToRel(pos);
		const bool free = side < 0 && rel.x() >= 0 && rel.x() <= 1 && rel.y() >= 0 && rel.y() <= 1 &&
				  !Covered(rel);
		if (free != hoverFree || free) {
			hoverFree = free;
			hoverPos = pos;
			update();
		}
		setCursor(side == 0 || side == 1 ? Qt::SplitHCursor
			  : side >= 2            ? Qt::SplitVCursor
			  : free                 ? Qt::PointingHandCursor
						 : Qt::ArrowCursor);
	}

	void mouseReleaseEvent(QMouseEvent *) override
	{
		if (dragging) {
			dragging = false;
			if (moved && onChanged)
				onChanged();
		}
	}

	void leaveEvent(QEvent *) override
	{
		hoverFree = false;
		update();
	}

private:
	static bool Same(double a, double b) { return std::abs(a - b) < 1e-4; }

	QRectF Inner() const { return MonitorRect(rect(), aspect).adjusted(8, 8, -8, -8); }

	QRectF ToWidget(const QRectF &f) const
	{
		const QRectF s = Inner();
		return QRectF(s.x() + f.x() * s.width(), s.y() + f.y() * s.height(), f.width() * s.width(),
			      f.height() * s.height());
	}

	QPointF ToRel(const QPointF &pos) const
	{
		const QRectF s = Inner();
		return QPointF((pos.x() - s.x()) / s.width(), (pos.y() - s.y()) / s.height());
	}

	bool Covered(const QPointF &rel) const
	{
		for (const QRectF &f : fields)
			if (f.contains(rel))
				return true;
		return false;
	}

	/* 0, 1 and every field edge, sorted */
	QList<double> Lines(bool vertical) const
	{
		QList<double> lines{0.0, 1.0};
		for (const QRectF &f : fields)
			for (double v :
			     vertical ? QList<double>{f.left(), f.right()} : QList<double>{f.top(), f.bottom()})
				if (std::none_of(lines.begin(), lines.end(), [v](double e) { return Same(e, v); }))
					lines << v;
		std::sort(lines.begin(), lines.end());
		return lines;
	}

	/* The largest free rectangle of grid cells around a point */
	QRectF FreeRegionAt(const QPointF &rel) const
	{
		const QList<double> xs = Lines(true), ys = Lines(false);
		int ci = -1, cj = -1;
		for (int i = 0; i + 1 < xs.size(); i++)
			if (rel.x() >= xs[i] && rel.x() <= xs[i + 1])
				ci = i;
		for (int j = 0; j + 1 < ys.size(); j++)
			if (rel.y() >= ys[j] && rel.y() <= ys[j + 1])
				cj = j;
		if (ci < 0 || cj < 0)
			return QRectF();
		auto freeCell = [&](int i, int j) {
			return !Covered(QPointF((xs[i] + xs[i + 1]) / 2, (ys[j] + ys[j + 1]) / 2));
		};
		auto freeBlock = [&](int i0, int i1, int j0, int j1) {
			for (int i = i0; i <= i1; i++)
				for (int j = j0; j <= j1; j++)
					if (!freeCell(i, j))
						return false;
			return true;
		};
		int i0 = ci, i1 = ci, j0 = cj, j1 = cj;
		while (i1 + 2 < xs.size() && freeBlock(i1 + 1, i1 + 1, j0, j1))
			i1++;
		while (i0 > 0 && freeBlock(i0 - 1, i0 - 1, j0, j1))
			i0--;
		while (j1 + 2 < ys.size() && freeBlock(i0, i1, j1 + 1, j1 + 1))
			j1++;
		while (j0 > 0 && freeBlock(i0, i1, j0 - 1, j0 - 1))
			j0--;
		return QRectF(QPointF(xs[i0], ys[j0]), QPointF(xs[i1 + 1], ys[j1 + 1]));
	}

	/* side 0 left, 1 right, 2 top, 3 bottom of a field near the mouse */
	int EdgeAt(const QPointF &pos, int &field) const
	{
		double best = 7;
		int side = -1;
		for (int i = 0; i < fields.size(); i++) {
			const QRectF r = ToWidget(fields[i]);
			const bool inY = pos.y() >= r.top() - 2 && pos.y() <= r.bottom() + 2;
			const bool inX = pos.x() >= r.left() - 2 && pos.x() <= r.right() + 2;
			const double d[4] = {inY ? std::abs(pos.x() - r.left()) : 1e9,
					     inY ? std::abs(pos.x() - r.right()) : 1e9,
					     inX ? std::abs(pos.y() - r.top()) : 1e9,
					     inX ? std::abs(pos.y() - r.bottom()) : 1e9};
			for (int k = 0; k < 4; k++)
				if (d[k] < best) {
					best = d[k];
					side = k;
					field = i;
				}
		}
		return side;
	}

	static double EdgeOf(const QRectF &f, int side)
	{
		switch (side) {
		case 0:
			return f.left();
		case 1:
			return f.right();
		case 2:
			return f.top();
		default:
			return f.bottom();
		}
	}

	/* The edges on the same line that touch each other move together */
	void StartDrag(int field, int side)
	{
		dragVertical = side < 2;
		dragValue = EdgeOf(fields[field], side);
		group.clear();
		group << qMakePair(field, side);
		bool grew = true;
		while (grew) {
			grew = false;
			for (int i = 0; i < fields.size(); i++)
				for (int s : dragVertical ? QList<int>{0, 1} : QList<int>{2, 3}) {
					if (group.contains(qMakePair(i, s)) || !Same(EdgeOf(fields[i], s), dragValue))
						continue;
					for (const auto &g : group) {
						const QRectF a = fields[i], b = fields[g.first];
						const bool touch = dragVertical ? a.top() <= b.bottom() + 1e-4 &&
											  b.top() <= a.bottom() + 1e-4
										: a.left() <= b.right() + 1e-4 &&
											  b.left() <= a.right() + 1e-4;
						if (touch) {
							group << qMakePair(i, s);
							grew = true;
							break;
						}
					}
				}
		}
		dragging = true;
		moved = false;
	}

	void MoveEdge(const QPointF &pos)
	{
		const QPointF rel = ToRel(pos);
		double v = std::round((dragVertical ? rel.x() : rel.y()) * 100.0) / 100.0;
		double lo = 0.0, hi = 1.0;
		auto overlaps = [this](const QRectF &a, const QRectF &b) {
			return dragVertical ? a.top() < b.bottom() - 1e-4 && b.top() < a.bottom() - 1e-4
					    : a.left() < b.right() - 1e-4 && b.left() < a.right() - 1e-4;
		};
		for (const auto &g : group) {
			const QRectF f = fields[g.first];
			const bool nearSide = g.second == 0 || g.second == 2;
			const double farEdge = dragVertical ? (nearSide ? f.right() : f.left())
							    : (nearSide ? f.bottom() : f.top());
			/* At least 5 % of the monitor per field */
			if (nearSide)
				hi = std::min(hi, farEdge - 0.05);
			else
				lo = std::max(lo, farEdge + 0.05);
			/* Not into other fields beside it */
			for (int i = 0; i < fields.size(); i++) {
				if (i == g.first || !overlaps(fields[i], f))
					continue;
				bool inGroup = false;
				for (const auto &o : group)
					inGroup = inGroup || o.first == i;
				if (inGroup)
					continue;
				const QRectF o = fields[i];
				const double oNear = dragVertical ? o.left() : o.top();
				const double oFar = dragVertical ? o.right() : o.bottom();
				if (nearSide && oFar <= dragValue + 1e-4)
					lo = std::max(lo, oFar);
				if (!nearSide && oNear >= dragValue - 1e-4)
					hi = std::min(hi, oNear);
			}
		}
		if (lo > hi)
			return;
		v = std::clamp(v, lo, hi);
		if (Same(v, dragValue))
			return;
		if (!moved) {
			moved = true;
			if (onBeforeChange)
				onBeforeChange();
		}
		for (const auto &g : group) {
			QRectF &f = fields[g.first];
			switch (g.second) {
			case 0:
				f.setLeft(v);
				break;
			case 1:
				f.setRight(v);
				break;
			case 2:
				f.setTop(v);
				break;
			default:
				f.setBottom(v);
				break;
			}
		}
		dragValue = v;
		update();
	}

	bool dragging = false;
	bool moved = false;
	bool dragVertical = false;
	double dragValue = 0;
	QList<QPair<int, int>> group;
	bool hoverFree = false;
	QPointF hoverPos;
};

/* The top of the arrangement tab: binding top left, monitors top right, the
 * docks under the binding; they run beside the monitors and continue below
 * them over the whole width */
class HeadArea : public QWidget {
public:
	explicit HeadArea(QWidget *parent) : QWidget(parent)
	{
		QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Fixed);
		policy.setHeightForWidth(true);
		setSizePolicy(policy);
	}

	QWidget *bindBlock = nullptr;
	QWidget *monitorBlock = nullptr;
	QLabel *docksTitle = nullptr;
	QLabel *emptyLabel = nullptr;
	QList<QWidget *> chips;

	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int w) const override { return Arrange(w, false); }
	QSize sizeHint() const override { return QSize(800, Arrange(std::max(width(), 800), false)); }

	void Relayout()
	{
		updateGeometry();
		Arrange(width(), true);
	}

protected:
	void resizeEvent(QResizeEvent *) override { Arrange(width(), true); }

private:
	int Arrange(int w, bool apply) const
	{
		const int gap = 12, chipGap = 8;
		const QSize mon = monitorBlock->sizeHint();
		const int monX = w - mon.width();
		const int leftW = std::max(100, monX - gap);
		const int bindH = bindBlock->hasHeightForWidth() ? bindBlock->heightForWidth(leftW)
								 : bindBlock->sizeHint().height();
		if (apply) {
			monitorBlock->setGeometry(monX, 0, mon.width(), mon.height());
			bindBlock->setGeometry(0, 0, leftW, bindH);
		}
		int y = bindH + gap;
		const QSize title = docksTitle->sizeHint();
		if (apply)
			docksTitle->setGeometry(0, y, title.width(), title.height());
		y += title.height() + 6;
		int x = 0, rowH = 0;
		for (QWidget *chip : chips) {
			const QSize s = chip->sizeHint();
			/* Beside the monitors only up to them, below them the full width */
			const int limit = y < mon.height() ? leftW : w;
			if (x > 0 && x + s.width() > limit) {
				x = 0;
				y += rowH + chipGap;
				rowH = 0;
			}
			if (apply)
				chip->setGeometry(x, y, s.width(), s.height());
			x += s.width() + chipGap;
			rowH = std::max(rowH, s.height());
		}
		if (chips.isEmpty()) {
			const QSize e = emptyLabel->sizeHint();
			if (apply)
				emptyLabel->setGeometry(0, y, e.width(), e.height());
			rowH = e.height();
		}
		if (apply)
			emptyLabel->setVisible(chips.isEmpty());
		return std::max(mon.height(), y + rowH);
	}
};

/* Split buttons top to bottom; without room they wrap into further columns,
 * growing right (Windows splits) or left (own splits) */
class ColumnBox : public QWidget {
public:
	ColumnBox(bool fromRight, QWidget *parent) : QWidget(parent), fromRight(fromRight)
	{
		setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
	}

	QList<QWidget *> items;

	void Relayout() { Arrange(); }

protected:
	void resizeEvent(QResizeEvent *) override { Arrange(); }

private:
	void Arrange()
	{
		const int itemW = 96, itemH = 60, gap = 8;
		const int rows = std::max(1, (height() + gap) / (itemH + gap));
		const int cols = std::max(1, ((int)items.size() + rows - 1) / rows);
		const int w = cols * itemW + (cols - 1) * gap;
		if (minimumWidth() != w)
			setFixedWidth(w);
		for (int i = 0; i < items.size(); i++) {
			const int c = i / rows, r = i % rows;
			const int x = fromRight ? w - itemW - c * (itemW + gap) : c * (itemW + gap);
			items[i]->setGeometry(x, r * (itemH + gap), itemW, itemH);
		}
	}

	bool fromRight;
};

struct MonitorSetup {
	/* "3" for a built-in split, else the id of an own one */
	QString key = QStringLiteral("1");
	QList<DockField> fields;
};

class DockLayoutEditor : public QWidget {
public:
	explicit DockLayoutEditor(QMainWindow *main)
		/* Always in front while it is open */
		: QWidget(nullptr, Qt::Window | Qt::WindowStaysOnTopHint),
		  main(main)
	{
		setAttribute(Qt::WA_DeleteOnClose);
		setWindowTitle(T("DockEditor.Title"));
		layoutIndex = LayoutManager::Instance()->ActiveLayoutIndex();
		const QList<DockLayout> layouts = LayoutManager::Instance()->Layouts();
		const DockLayout current = layoutIndex >= 0 ? layouts[layoutIndex] : DockLayout();
		customs = CustomDockPatterns();

		auto *outer = new QVBoxLayout(this);
		outer->setContentsMargins(40, 28, 40, 28);
		outer->setSpacing(14);

		/* Title and the two ways out */
		auto *head = new QHBoxLayout();
		auto *title = new QLabel(T("DockEditor.Heading").arg(current.name), this);
		QFont big = title->font();
		big.setBold(true);
		big.setPointSizeF(big.pointSizeF() * 1.6);
		title->setFont(big);
		head->addWidget(title, 1);
		auto *cancel = new QPushButton(T("DockEditor.Cancel"), this);
		auto *apply = new QPushButton(T("DockEditor.Apply"), this);
		apply->setDefault(true);
		apply->setEnabled(layoutIndex >= 0);
		head->addWidget(cancel);
		head->addWidget(apply);
		outer->addLayout(head);

		tabs = new QTabWidget(this);
		tabs->addTab(CreateArrangeTab(current), T("DockEditor.TabArrange"));
		tabs->addTab(CreateSplitsTab(), T("DockEditor.TabSplits"));
		outer->addWidget(tabs, 1);

		LoadArrangement(current.arrangement);

		connect(cancel, &QPushButton::clicked, this, [this]() { Cancel(); });
		connect(apply, &QPushButton::clicked, this, [this]() { Save(); });

		QScreen *obsScreen = main ? main->screen() : nullptr;
		SelectScreen(obsScreen ? obsScreen : QGuiApplication::screens().value(0));
		RebuildChips();
		ShowSplit(customs.isEmpty() ? -1 : 0);
	}

protected:
	void keyPressEvent(QKeyEvent *event) override
	{
		if (event->key() == Qt::Key_Escape)
			Cancel();
		else
			QWidget::keyPressEvent(event);
	}

private:
	QLabel *SectionTitle(const QString &text, QWidget *parent)
	{
		auto *l = new QLabel(text, parent);
		QFont f = l->font();
		f.setBold(true);
		l->setFont(f);
		return l;
	}

	/* ---- Tab 1: arrangement ---- */

	QWidget *CreateArrangeTab(const DockLayout &current)
	{
		auto *page = new QWidget(this);
		auto *outer = new QVBoxLayout(page);
		outer->setContentsMargins(12, 14, 12, 12);
		outer->setSpacing(12);

		/* Top: binding left, monitors right, the docks under the binding */
		head = new HeadArea(page);
		auto *bindBlock = new QWidget(head);
		auto *bindCol = new QVBoxLayout(bindBlock);
		bindCol->setContentsMargins(0, 0, 0, 0);
		auto *bind = new QHBoxLayout();
		bind->addWidget(new QLabel(T("DockEditor.BindProfile"), bindBlock));
		profileCombo = new QComboBox(bindBlock);
		profileCombo->addItem(T("DockEditor.AnyProfile"), QString());
		FillNames(profileCombo, obs_frontend_get_profiles());
		Select(profileCombo, current.bindProfile);
		bind->addWidget(profileCombo);
		bind->addSpacing(20);
		bind->addWidget(new QLabel(T("DockEditor.BindCollection"), bindBlock));
		collectionCombo = new QComboBox(bindBlock);
		collectionCombo->addItem(T("DockEditor.AnyCollection"), QString());
		FillNames(collectionCombo, obs_frontend_get_scene_collections());
		Select(collectionCombo, current.bindCollection);
		bind->addWidget(collectionCombo);
		bind->addStretch(1);
		bindCol->addLayout(bind);
		auto *bindInfo = new QLabel(T("DockEditor.BindInfo"), bindBlock);
		bindInfo->setWordWrap(true);
		bindInfo->setStyleSheet(HintStyle());
		bindCol->addWidget(bindInfo);
		head->bindBlock = bindBlock;

		/* The monitors as arranged in Windows, at the right edge */
		auto *monitorBlock = new QWidget(head);
		auto *monitorCol = new QVBoxLayout(monitorBlock);
		monitorCol->setContentsMargins(0, 0, 0, 0);
		monitorCol->addWidget(SectionTitle(T("DockEditor.Monitor"), monitorBlock), 0, Qt::AlignRight);
		QScreen *obsScreen = main ? main->screen() : nullptr;
		QWidget *map = CreateDockSnapMonitorMap(
			obsScreen, obsScreen, [this](QScreen *s) { SelectScreen(s); }, monitorBlock);
		map->setFixedSize(360, 130);
		monitorCol->addWidget(map, 0, Qt::AlignRight);
		head->monitorBlock = monitorBlock;

		head->docksTitle = SectionTitle(T("DockEditor.Docks"), head);
		head->emptyLabel = new QLabel(T("DockEditor.AllPlaced"), head);
		head->emptyLabel->setStyleSheet(HintStyle());
		outer->addWidget(head);

		/* Windows splits left, the monitor in the middle, own splits right,
		 * all as high as the space the docks leave */
		auto *row = new QHBoxLayout();
		row->setSpacing(12);
		auto column = [this, page](const QString &title, bool fromRight, ColumnBox *&box, QWidget *&frame) {
			frame = new QWidget(page);
			auto *col = new QVBoxLayout(frame);
			col->setContentsMargins(0, 0, 0, 0);
			col->addWidget(SectionTitle(title, frame), 0, fromRight ? Qt::AlignRight : Qt::AlignLeft);
			box = new ColumnBox(fromRight, frame);
			col->addWidget(box, 1);
			return frame;
		};
		QWidget *builtinFrame = nullptr;
		row->addWidget(column(T("DockEditor.Pattern"), false, patternBox, builtinFrame));
		view = new FieldsView(page);
		view->titleOf = [this](const QString &name) {
			return TitleOf(name);
		};
		view->onDrop = [this](int field, const QStringList &docks) {
			Assign(field, docks);
		};
		view->onRemove = [this](int field, const QString &dock) {
			Remove(field, dock);
		};
		view->onFront = [this](int field, const QString &dock) {
			BringToFront(field, dock);
		};
		row->addWidget(view, 1);
		row->addWidget(column(T("DockEditor.OwnPatterns"), true, customPatternBox, customFrame));
		outer->addLayout(row, 1);

		RebuildPatternButtons();
		return page;
	}

	static void FillNames(QComboBox *combo, char **list)
	{
		if (!list)
			return;
		for (char **p = list; *p; p++)
			combo->addItem(QString::fromUtf8(*p), QString::fromUtf8(*p));
		bfree(list);
	}

	static void Select(QComboBox *combo, const QString &value)
	{
		const int i = combo->findData(value);
		combo->setCurrentIndex(i >= 0 ? i : 0);
	}

	QList<QRectF> Fields(const QString &key) const
	{
		bool number = false;
		const int pattern = key.toInt(&number);
		if (number)
			return DockPatternFields(pattern);
		for (const CustomDockPattern &p : customs)
			if (p.id == key)
				return p.fields;
		return DockPatternFields(0);
	}

	void RebuildPatternButtons()
	{
		for (ColumnBox *box : {patternBox, customPatternBox}) {
			qDeleteAll(box->items);
			box->items.clear();
		}
		patternButtons.clear();
		auto add = [this](ColumnBox *box, const QString &key, const QList<QRectF> &fields, const QString &tip) {
			auto *b = new PatternButton(fields, tip, box);
			b->setProperty("key", key);
			b->show();
			box->items.append(b);
			patternButtons.append(b);
			connect(b, &QAbstractButton::clicked, this, [this, key]() { SetPattern(key); });
		};
		for (int i = 0; i < DockPatternCount(); i++)
			add(patternBox, QString::number(i), DockPatternFields(i), QString());
		for (const CustomDockPattern &p : customs)
			add(customPatternBox, p.id, p.fields, p.name);
		patternBox->Relayout();
		customPatternBox->Relayout();
		/* Own splits only when there are some */
		customFrame->setVisible(!customs.isEmpty());
		UpdatePatternChecks();
	}

	void UpdatePatternChecks()
	{
		const QString key = Current().key;
		for (QAbstractButton *b : patternButtons)
			b->setChecked(b->property("key").toString() == key);
	}

	QList<QDockWidget *> Docks() const
	{
		QList<QDockWidget *> list;
		if (!main)
			return list;
		for (QDockWidget *d : AllDocks(main)) {
			/* Docks their plugin keeps out of the editor (see docs/integration.md) */
			if (d->objectName().isEmpty() || d->windowTitle().isEmpty() ||
			    !Integration::Dock(d->objectName()).editor)
				continue;
			list.append(d);
		}
		std::sort(list.begin(), list.end(), [](QDockWidget *a, QDockWidget *b) {
			return a->windowTitle().localeAwareCompare(b->windowTitle()) < 0;
		});
		return list;
	}

	QString TitleOf(const QString &name) const
	{
		QDockWidget *d = main ? main->findChild<QDockWidget *>(name) : nullptr;
		return d ? d->windowTitle() : name;
	}

	bool IsPlaced(const QString &name) const
	{
		for (const MonitorSetup &m : setups)
			for (const DockField &f : m.fields)
				if (f.docks.contains(name))
					return true;
		return false;
	}

	void RebuildChips()
	{
		qDeleteAll(head->chips);
		head->chips.clear();
		for (QDockWidget *d : Docks()) {
			if (IsPlaced(d->objectName()))
				continue;
			auto *chip = new DockChip(d->objectName(), d->windowTitle(), head);
			chip->show();
			head->chips.append(chip);
		}
		head->Relayout();
	}

	void LoadArrangement(const QByteArray &json)
	{
		const QJsonObject root = QJsonDocument::fromJson(json).object();
		for (auto it = root.begin(); it != root.end(); ++it) {
			const QJsonObject o = it.value().toObject();
			MonitorSetup m;
			const QString custom = o.value(QStringLiteral("custom")).toString();
			m.key = custom.isEmpty()
					? QString::number(std::clamp(o.value(QStringLiteral("pattern")).toInt(1), 0,
								     DockPatternCount() - 1))
					: custom;
			m.fields = DockArrangementDocks(o);
			Fit(m);
			setups.insert(it.key(), m);
		}
		AddTabsMadeByHand();
	}

	/* Docks that were dragged onto a dock of a field belong to it as well, also
	 * when they were in another field before */
	void AddTabsMadeByHand()
	{
		QHash<const QWidget *, DockField *> homes;
		QList<DockField *> all;
		for (auto it = setups.begin(); it != setups.end(); ++it) {
			const QScreen *screen = ScreenOf(it.key());
			const QList<QRectF> rects = Fields(it.value().key);
			QList<DockField> &fields = it.value().fields;
			for (int f = 0; f < fields.size() && f < rects.size(); f++) {
				all << &fields[f];
				for (const QString &name : std::as_const(fields[f].docks)) {
					const QDockWidget *d = Dock(name);
					const QWidget *group = d ? FloatingGroup(d) : nullptr;
					if (group && screen && !homes.contains(group) &&
					    InDockField(group->geometry(), screen, rects[f]))
						homes.insert(group, &fields[f]);
				}
			}
		}
		/* A group dragged away from its field as a whole */
		for (DockField *field : std::as_const(all)) {
			const QDockWidget *d = Dock(field->docks.value(0));
			const QWidget *group = d ? FloatingGroup(d) : nullptr;
			if (group && !homes.contains(group))
				homes.insert(group, field);
		}
		const QList<QDockWidget *> known = Docks();
		for (auto it = homes.begin(); it != homes.end(); ++it) {
			const QWidget *group = it.key();
			DockField *home = it.value();
			for (const QDockWidget *d : known) {
				const QString name = d->objectName();
				if (FloatingGroup(d) != group || !d->toggleViewAction()->isChecked() ||
				    home->docks.contains(name))
					continue;
				for (DockField *other : std::as_const(all))
					other->Remove({name});
				home->docks << name;
			}
			const QDockWidget *front = FrontDock(group);
			if (front && home->docks.contains(front->objectName()))
				home->front = front->objectName();
		}
	}

	QByteArray Arrangement() const
	{
		QJsonObject root;
		for (auto it = setups.begin(); it != setups.end(); ++it) {
			bool any = false;
			for (const DockField &f : it.value().fields)
				any = any || !f.docks.isEmpty();
			if (!any)
				continue;
			QJsonObject o{{QStringLiteral("fields"), DockArrangementJson(it.value().fields)}};
			bool number = false;
			const int pattern = it.value().key.toInt(&number);
			if (number)
				o.insert(QStringLiteral("pattern"), pattern);
			else
				o.insert(QStringLiteral("custom"), it.value().key);
			root.insert(it.key(), o);
		}
		return QJsonDocument(root).toJson(QJsonDocument::Compact);
	}

	/* As many slots as the split has fields */
	void Fit(MonitorSetup &m) const
	{
		const int n = Fields(m.key).size();
		while (m.fields.size() > n)
			m.fields.removeLast();
		while (m.fields.size() < n)
			m.fields << DockField();
	}

	MonitorSetup &Current()
	{
		const QString key = selectedScreen ? selectedScreen->name() : QString();
		if (!setups.contains(key)) {
			MonitorSetup m;
			Fit(m);
			setups.insert(key, m);
		}
		return setups[key];
	}

	void SelectScreen(QScreen *s)
	{
		if (!s)
			return;
		selectedScreen = s;
		view->aspect = s->availableGeometry().size();
		if (splitCanvas)
			splitCanvas->aspect = view->aspect;
		ShowCurrent();
	}

	void ShowCurrent()
	{
		MonitorSetup &m = Current();
		Fit(m);
		UpdatePatternChecks();
		view->fields = Fields(m.key);
		view->docks = m.fields;
		view->update();
	}

	/* Another split for this monitor: docks keep their place where it still
	 * exists, the others go back to the list */
	void SetPattern(const QString &key)
	{
		MonitorSetup &m = Current();
		m.key = key;
		Fit(m);
		PlaceAll(m);
		ShowCurrent();
		RebuildChips();
	}

	void PlaceAll(const MonitorSetup &m)
	{
		for (int i = 0; i < m.fields.size(); i++)
			PlaceField(m, i, selectedScreen);
	}

	QDockWidget *Dock(const QString &name) const
	{
		return main && !name.isEmpty() ? main->findChild<QDockWidget *>(name) : nullptr;
	}

	/* Right away on the real monitor */
	void PlaceField(const MonitorSetup &m, int field, QScreen *screen)
	{
		const QList<QRectF> rects = Fields(m.key);
		QList<QDockWidget *> docks;
		for (const QString &name : m.fields.value(field).docks)
			if (QDockWidget *d = Dock(name))
				docks << d;
		if (docks.isEmpty() || !screen || field >= rects.size())
			return;
		DockSnap::Instance()->PlaceTabs(docks, Dock(m.fields[field].front), screen, rects[field]);
		/* The docks were raised: the editor stays in front */
		QTimer::singleShot(350, this, [this]() {
			raise();
			activateWindow();
		});
	}

	void Assign(int field, const QStringList &docks)
	{
		MonitorSetup &m = Current();
		if (field < 0 || field >= m.fields.size() || docks.isEmpty())
			return;
		DockField &target = m.fields[field];
		if (std::all_of(docks.begin(), docks.end(),
				[&target](const QString &name) { return target.docks.contains(name); }))
			return;
		QString front = docks.last();
		/* From another field, here or on another monitor. What stays there is
		 * placed again: it may be a single dock now. */
		QList<std::function<void()>> left;
		for (auto it = setups.begin(); it != setups.end(); ++it) {
			for (int i = 0; i < it.value().fields.size(); i++) {
				DockField &other = it.value().fields[i];
				if (&other == &target)
					continue;
				const QString otherFront = other.front;
				if (!other.Remove(docks))
					continue;
				if (docks.contains(otherFront))
					front = otherFront;
				if (!other.docks.isEmpty())
					left << [this, setup = &it.value(), i, screen = ScreenOf(it.key())]() {
						PlaceField(*setup, i, screen);
					};
			}
		}
		target.Add(docks, front);
		PlaceField(m, field, selectedScreen);
		for (const auto &place : left)
			place();
		ShowCurrent();
		RebuildChips();
	}

	static QScreen *ScreenOf(const QString &name)
	{
		for (QScreen *s : QGuiApplication::screens())
			if (s->name() == name)
				return s;
		return nullptr;
	}

	void Remove(int field, const QString &dock)
	{
		MonitorSetup &m = Current();
		if (field < 0 || field >= m.fields.size() || !m.fields[field].Remove({dock}))
			return;
		/* A single dock stays where it is, a tab leaves the others */
		if (!m.fields[field].docks.isEmpty()) {
			if (QDockWidget *d = Dock(dock))
				DockSnap::Instance()->TakeOut(d);
			PlaceField(m, field, selectedScreen);
		}
		ShowCurrent();
		RebuildChips();
	}

	void BringToFront(int field, const QString &dock)
	{
		MonitorSetup &m = Current();
		if (field < 0 || field >= m.fields.size() || !m.fields[field].docks.contains(dock))
			return;
		m.fields[field].front = dock;
		if (QDockWidget *d = Dock(dock))
			RaiseTab(d);
		ShowCurrent();
	}

	/* ---- Tab 2: own splits ---- */

	QWidget *CreateSplitsTab()
	{
		auto *page = new QWidget(this);
		auto *outer = new QHBoxLayout(page);
		outer->setContentsMargins(12, 14, 12, 12);
		outer->setSpacing(16);

		auto *left = new QVBoxLayout();
		left->addWidget(SectionTitle(T("DockEditor.SplitList"), page));
		splitList = new QListWidget(page);
		splitList->setFixedWidth(260);
		left->addWidget(splitList, 1);
		auto *newSplit = new QPushButton(T("DockEditor.SplitNew"), page);
		renameSplit = new QPushButton(T("DockEditor.SplitRename"), page);
		deleteSplit = new QPushButton(T("DockEditor.SplitDelete"), page);
		left->addWidget(newSplit);
		left->addWidget(renameSplit);
		left->addWidget(deleteSplit);
		outer->addLayout(left);

		auto *right = new QVBoxLayout();
		auto *help = new QLabel(T("DockEditor.SplitHelp"), page);
		help->setWordWrap(true);
		help->setStyleSheet(HintStyle());
		/* Help and tools stay at the top, the empty hint takes the rest */
		help->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
		right->addWidget(help);
		auto *tools = new QHBoxLayout();
		/* Back and forward through the changes of this split */
		undoButton = new QPushButton(QString(QChar(0x21B6)) + QStringLiteral(" ") + T("DockEditor.Undo"), page);
		redoButton = new QPushButton(T("DockEditor.Redo") + QStringLiteral(" ") + QString(QChar(0x21B7)), page);
		undoButton->setToolTip(QStringLiteral("Ctrl+Z"));
		redoButton->setToolTip(QStringLiteral("Ctrl+Y"));
		tools->addWidget(undoButton);
		tools->addWidget(redoButton);
		tools->addSpacing(16);
		splitV = new QPushButton(T("DockEditor.SplitVertical"), page);
		splitH = new QPushButton(T("DockEditor.SplitHorizontal"), page);
		removeField = new QPushButton(T("DockEditor.FieldRemove"), page);
		resetSplit = new QPushButton(T("DockEditor.SplitReset"), page);
		for (QPushButton *b : {splitV, splitH, removeField, resetSplit})
			tools->addWidget(b);
		tools->addStretch(1);
		right->addLayout(tools);
		splitCanvas = new SplitCanvas(page);
		right->addWidget(splitCanvas, 1);
		emptySplits = new QLabel(T("DockEditor.SplitEmpty"), page);
		emptySplits->setAlignment(Qt::AlignCenter);
		emptySplits->setStyleSheet(HintStyle());
		right->addWidget(emptySplits, 1);
		outer->addLayout(right, 1);

		connect(splitList, &QListWidget::currentRowChanged, this, [this](int row) { ShowSplit(row); });
		connect(newSplit, &QPushButton::clicked, this, [this]() { NewSplit(); });
		connect(renameSplit, &QPushButton::clicked, this, [this]() { RenameSplit(); });
		connect(deleteSplit, &QPushButton::clicked, this, [this]() { DeleteSplit(); });
		connect(splitV, &QPushButton::clicked, this, [this]() { SplitField(true); });
		connect(splitH, &QPushButton::clicked, this, [this]() { SplitField(false); });
		connect(removeField, &QPushButton::clicked, this, [this]() { RemoveField(); });
		connect(undoButton, &QPushButton::clicked, this, [this]() { UndoSplit(); });
		connect(redoButton, &QPushButton::clicked, this, [this]() { RedoSplit(); });
		auto *undoKey = new QShortcut(QKeySequence::Undo, page);
		connect(undoKey, &QShortcut::activated, this, [this]() { UndoSplit(); });
		auto *redoKey = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Y")), page);
		connect(redoKey, &QShortcut::activated, this, [this]() { RedoSplit(); });
		connect(resetSplit, &QPushButton::clicked, this, [this]() {
			if (splitRow < 0)
				return;
			RememberSplit();
			splitCanvas->fields = {QRectF(0, 0, 1, 1)};
			splitCanvas->selected = 0;
			SplitChanged();
		});
		splitCanvas->onBeforeChange = [this]() {
			RememberSplit();
		};
		splitCanvas->onChanged = [this]() {
			SplitChanged();
		};
		splitCanvas->onSelected = [this]() {
			UpdateSplitButtons();
		};

		RefillSplitList();
		return page;
	}

	void RefillSplitList()
	{
		const QSignalBlocker block(splitList);
		splitList->clear();
		for (const CustomDockPattern &p : customs)
			splitList->addItem(p.name);
	}

	void ShowSplit(int row)
	{
		splitRow = row >= 0 && row < customs.size() ? row : -1;
		if (splitList->currentRow() != splitRow) {
			const QSignalBlocker block(splitList);
			splitList->setCurrentRow(splitRow);
		}
		splitCanvas->fields = splitRow >= 0 ? customs[splitRow].fields : QList<QRectF>();
		splitCanvas->selected = -1;
		/* Each split has its own history while the editor is open */
		undoStack.clear();
		redoStack.clear();
		splitCanvas->setVisible(splitRow >= 0);
		emptySplits->setVisible(splitRow < 0);
		splitCanvas->update();
		UpdateSplitButtons();
	}

	void UpdateSplitButtons()
	{
		const bool has = splitRow >= 0;
		const bool field = has && splitCanvas->selected >= 0;
		renameSplit->setEnabled(has);
		deleteSplit->setEnabled(has);
		resetSplit->setEnabled(has);
		splitV->setEnabled(field);
		splitH->setEnabled(field);
		removeField->setEnabled(field && splitCanvas->fields.size() > 1);
		undoButton->setEnabled(has && !undoStack.isEmpty());
		redoButton->setEnabled(has && !redoStack.isEmpty());
	}

	void RememberSplit()
	{
		undoStack.append(splitCanvas->fields);
		redoStack.clear();
	}

	void UndoSplit()
	{
		if (splitRow < 0 || undoStack.isEmpty())
			return;
		redoStack.append(splitCanvas->fields);
		splitCanvas->fields = undoStack.takeLast();
		splitCanvas->selected = -1;
		SplitChanged();
	}

	void RedoSplit()
	{
		if (splitRow < 0 || redoStack.isEmpty())
			return;
		undoStack.append(splitCanvas->fields);
		splitCanvas->fields = redoStack.takeLast();
		splitCanvas->selected = -1;
		SplitChanged();
	}

	/* Saved at once; the arrangement tab shows it as a split to choose */
	void SplitChanged()
	{
		if (splitRow < 0)
			return;
		customs[splitRow].fields = splitCanvas->fields;
		SetCustomDockPatterns(customs);
		RebuildPatternButtons();
		/* Monitors with this split: the docks follow the new fields */
		for (auto it = setups.begin(); it != setups.end(); ++it)
			if (it.value().key == customs[splitRow].id)
				Fit(it.value());
		ShowCurrent();
		RebuildChips();
		splitCanvas->update();
		UpdateSplitButtons();
	}

	void SplitField(bool vertical)
	{
		const int i = splitCanvas->selected;
		if (splitRow < 0 || i < 0 || i >= splitCanvas->fields.size())
			return;
		RememberSplit();
		const QRectF f = splitCanvas->fields[i];
		QRectF a = f, b = f;
		if (vertical) {
			a.setWidth(f.width() / 2);
			b.setLeft(f.left() + f.width() / 2);
		} else {
			a.setHeight(f.height() / 2);
			b.setTop(f.top() + f.height() / 2);
		}
		splitCanvas->fields[i] = a;
		splitCanvas->fields.insert(i + 1, b);
		SplitChanged();
	}

	void RemoveField()
	{
		const int i = splitCanvas->selected;
		if (splitRow < 0 || i < 0 || splitCanvas->fields.size() <= 1)
			return;
		RememberSplit();
		splitCanvas->fields.removeAt(i);
		splitCanvas->selected = -1;
		SplitChanged();
	}

	void NewSplit()
	{
		bool ok = false;
		const QString name = QInputDialog::getText(this, T("DockEditor.SplitNew"), T("DockEditor.SplitName"),
							   QLineEdit::Normal,
							   T("DockEditor.SplitDefault").arg(customs.size() + 1), &ok)
					     .trimmed();
		if (!ok || name.isEmpty())
			return;
		CustomDockPattern p;
		p.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
		p.name = name;
		p.fields = {QRectF(0, 0, 0.5, 1), QRectF(0.5, 0, 0.5, 1)};
		customs.append(p);
		SetCustomDockPatterns(customs);
		RefillSplitList();
		RebuildPatternButtons();
		ShowSplit(customs.size() - 1);
	}

	void RenameSplit()
	{
		if (splitRow < 0)
			return;
		bool ok = false;
		const QString name = QInputDialog::getText(this, T("DockEditor.SplitRename"), T("DockEditor.SplitName"),
							   QLineEdit::Normal, customs[splitRow].name, &ok)
					     .trimmed();
		if (!ok || name.isEmpty())
			return;
		customs[splitRow].name = name;
		SetCustomDockPatterns(customs);
		const int row = splitRow;
		RefillSplitList();
		RebuildPatternButtons();
		ShowSplit(row);
	}

	void DeleteSplit()
	{
		if (splitRow < 0)
			return;
		if (!AskYesNo(this, T("DockEditor.SplitDelete"),
			      T("DockEditor.SplitDeleteText").arg(customs[splitRow].name)))
			return;
		const QString id = customs[splitRow].id;
		customs.removeAt(splitRow);
		SetCustomDockPatterns(customs);
		/* Monitors that used it: back to two halves, docks kept where possible */
		for (auto it = setups.begin(); it != setups.end(); ++it) {
			if (it.value().key == id) {
				it.value().key = QStringLiteral("1");
				Fit(it.value());
			}
		}
		RefillSplitList();
		RebuildPatternButtons();
		ShowCurrent();
		RebuildChips();
		ShowSplit(customs.isEmpty() ? -1 : 0);
	}

	/* ---- Done ---- */

	void Save()
	{
		LayoutManager *lm = LayoutManager::Instance();
		lm->SetBinding(layoutIndex, profileCombo->currentData().toString(),
			       collectionCombo->currentData().toString());
		/* The docks as they are now, into the layout */
		lm->Overwrite(layoutIndex);
		lm->SetArrangement(layoutIndex, Arrangement());
		close();
	}

	/* Back to the layout as it was */
	void Cancel()
	{
		if (layoutIndex >= 0)
			LayoutManager::Instance()->Apply(layoutIndex);
		close();
	}

	QPointer<QMainWindow> main;
	int layoutIndex = -1;
	QList<CustomDockPattern> customs;
	QTabWidget *tabs;
	QComboBox *profileCombo;
	QComboBox *collectionCombo;
	HeadArea *head;
	ColumnBox *patternBox;
	ColumnBox *customPatternBox;
	QWidget *customFrame = nullptr;
	QList<QAbstractButton *> patternButtons;
	FieldsView *view;
	QScreen *selectedScreen = nullptr;
	QHash<QString, MonitorSetup> setups;

	QListWidget *splitList;
	QPushButton *renameSplit;
	QPushButton *deleteSplit;
	QPushButton *splitV;
	QPushButton *splitH;
	QPushButton *removeField;
	QPushButton *resetSplit;
	SplitCanvas *splitCanvas = nullptr;
	QLabel *emptySplits;
	int splitRow = -1;
	QPushButton *undoButton;
	QPushButton *redoButton;
	QList<QList<QRectF>> undoStack;
	QList<QList<QRectF>> redoStack;
};

QPointer<DockLayoutEditor> openEditor;

} // namespace

void OpenDockLayoutEditor(QMainWindow *window)
{
	if (!window)
		window = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	if (openEditor) {
		openEditor->raise();
		openEditor->activateWindow();
		return;
	}
	auto *editor = new DockLayoutEditor(window);
	openEditor = editor;
	if (QScreen *s = window ? window->screen() : nullptr)
		editor->setGeometry(s->geometry());
	editor->showFullScreen();
}
