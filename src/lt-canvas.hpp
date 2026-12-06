#pragma once

#include <obs.hpp>

#include <QImage>
#include <QMap>
#include <QRect>
#include <QWidget>

/* Shows the real rendering of a 1920x1080 source over a checkerboard (the
 * transparent parts) and lets the boxes be moved and resized with the mouse. */
class LowerThirdsCanvas : public QWidget {
	Q_OBJECT

public:
	explicit LowerThirdsCanvas(QWidget *parent);
	~LowerThirdsCanvas() override;

	void capture(obs_source_t *source);
	void setBoxes(const QMap<QString, QRect> &boxes, const QString &selected);

signals:
	void picked(const QString &name);
	void changed(const QString &name, const QRect &box);

protected:
	void paintEvent(QPaintEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;
	void mouseMoveEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;

private:
	QRect area() const;
	QRectF toWidget(const QRect &box) const;
	QPoint toPage(const QPointF &point) const;
	QRectF handle(const QRect &box) const;

	QMap<QString, QRect> boxes;
	QString selected;
	QImage image;

	bool dragging = false;
	bool resizing = false;
	QPoint dragStart;
	QRect boxStart;

	gs_texrender_t *texrender = nullptr;
	gs_stagesurf_t *stage = nullptr;
};
