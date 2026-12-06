#include "lt-canvas.hpp"

#include <graphics/vec4.h>

#include <QMouseEvent>
#include <QPainter>

#include <cstring>

namespace {
const int PAGE_W = 1920;
const int PAGE_H = 1080;
/* The preview is read back at half size, which is enough on screen. */
const int SHOT_W = PAGE_W / 2;
const int SHOT_H = PAGE_H / 2;
const int HANDLE = 10;
} // namespace

LowerThirdsCanvas::LowerThirdsCanvas(QWidget *parent) : QWidget(parent)
{
	setMinimumSize(640, 360);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

LowerThirdsCanvas::~LowerThirdsCanvas()
{
	obs_enter_graphics();
	gs_texrender_destroy(texrender);
	gs_stagesurface_destroy(stage);
	obs_leave_graphics();
}

/* Renders the source off screen and copies it to an image. This avoids a
 * native display widget, which differs on every platform. */
void LowerThirdsCanvas::capture(obs_source_t *source)
{
	if (!source) {
		return;
	}

	obs_enter_graphics();
	if (!texrender) {
		texrender = gs_texrender_create(GS_BGRA, GS_ZS_NONE);
		stage = gs_stagesurface_create(SHOT_W, SHOT_H, GS_BGRA);
	}

	gs_texrender_reset(texrender);
	if (gs_texrender_begin(texrender, SHOT_W, SHOT_H)) {
		vec4 clear;
		vec4_zero(&clear);
		gs_clear(GS_CLEAR_COLOR, &clear, 0.0f, 0);
		gs_ortho(0.0f, static_cast<float>(PAGE_W), 0.0f, static_cast<float>(PAGE_H), -100.0f, 100.0f);
		gs_blend_state_push();
		gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
		obs_source_video_render(source);
		gs_blend_state_pop();
		gs_texrender_end(texrender);

		gs_stage_texture(stage, gs_texrender_get_texture(texrender));
		uint8_t *data = nullptr;
		uint32_t linesize = 0;
		if (gs_stagesurface_map(stage, &data, &linesize)) {
			QImage shot(SHOT_W, SHOT_H, QImage::Format_ARGB32_Premultiplied);
			for (int y = 0; y < SHOT_H; y++) {
				std::memcpy(shot.scanLine(y), data + static_cast<size_t>(y) * linesize, SHOT_W * 4);
			}
			gs_stagesurface_unmap(stage);
			image = shot;
		}
	}
	obs_leave_graphics();
	update();
}

void LowerThirdsCanvas::setBoxes(const QMap<QString, QRect> &next, const QString &name)
{
	boxes = next;
	selected = name;
	update();
}

QRect LowerThirdsCanvas::area() const
{
	const QSize fitted = QSize(PAGE_W, PAGE_H).scaled(size(), Qt::KeepAspectRatio);
	return QRect(QPoint((width() - fitted.width()) / 2, (height() - fitted.height()) / 2), fitted);
}

QRectF LowerThirdsCanvas::toWidget(const QRect &box) const
{
	const QRect page = area();
	const qreal scale = page.width() / qreal(PAGE_W);
	return QRectF(page.x() + box.x() * scale, page.y() + box.y() * scale, box.width() * scale,
		      box.height() * scale);
}

QPoint LowerThirdsCanvas::toPage(const QPointF &point) const
{
	const QRect page = area();
	const qreal scale = PAGE_W / qreal(qMax(1, page.width()));
	return ((point - page.topLeft()) * scale).toPoint();
}

QRectF LowerThirdsCanvas::handle(const QRect &box) const
{
	const QPointF corner = toWidget(box).bottomRight();
	return QRectF(corner.x() - HANDLE / 2.0, corner.y() - HANDLE / 2.0, HANDLE, HANDLE);
}

void LowerThirdsCanvas::paintEvent(QPaintEvent *)
{
	QPainter painter(this);
	const QRect page = area();

	painter.save();
	painter.setClipRect(page);
	const int tile = 12;
	for (int y = page.top(); y <= page.bottom(); y += tile) {
		for (int x = page.left(); x <= page.right(); x += tile) {
			const bool odd = ((x - page.left()) / tile + (y - page.top()) / tile) % 2;
			painter.fillRect(x, y, tile, tile, odd ? QColor(70, 70, 70) : QColor(50, 50, 50));
		}
	}
	painter.restore();

	if (!image.isNull()) {
		painter.setRenderHint(QPainter::SmoothPixmapTransform);
		painter.drawImage(page, image);
	}

	/* Title safe area. */
	painter.setPen(QPen(QColor(255, 255, 255, 50), 1, Qt::DashLine));
	painter.drawRect(toWidget(QRect(96, 54, PAGE_W - 192, PAGE_H - 108)));

	for (auto it = boxes.cbegin(); it != boxes.cend(); ++it) {
		const bool active = it.key() == selected;
		painter.setPen(QPen(active ? palette().color(QPalette::Highlight) : QColor(255, 255, 255, 70),
				    active ? 2 : 1));
		painter.setBrush(Qt::NoBrush);
		painter.drawRect(toWidget(it.value()));
	}
	if (boxes.contains(selected)) {
		painter.fillRect(handle(boxes.value(selected)), palette().color(QPalette::Highlight));
	}
}

void LowerThirdsCanvas::mousePressEvent(QMouseEvent *event)
{
	if (event->button() != Qt::LeftButton) {
		return;
	}
	const QPointF at = event->position();
	resizing = boxes.contains(selected) && handle(boxes.value(selected)).contains(at);

	if (!resizing) {
		/* The selected box first, then the text boxes, which lie on the band. */
		const QStringList order = {selected, QStringLiteral("reference"), QStringLiteral("text"),
					   QStringLiteral("band")};
		QString hit;
		for (const QString &name : order) {
			if (boxes.contains(name) && toWidget(boxes.value(name)).contains(at)) {
				hit = name;
				break;
			}
		}
		if (hit.isEmpty()) {
			return;
		}
		if (hit != selected) {
			selected = hit;
			emit picked(hit);
		}
	}

	dragging = true;
	dragStart = toPage(at);
	boxStart = boxes.value(selected);
}

void LowerThirdsCanvas::mouseMoveEvent(QMouseEvent *event)
{
	if (!dragging) {
		return;
	}
	const QPoint delta = toPage(event->position()) - dragStart;
	QRect box = boxStart;
	if (resizing) {
		box.setSize(QSize(qBound(20, boxStart.width() + delta.x(), PAGE_W),
				  qBound(10, boxStart.height() + delta.y(), PAGE_H)));
	} else {
		box.moveTo(qBound(0, boxStart.x() + delta.x(), qMax(0, PAGE_W - boxStart.width())),
			   qBound(0, boxStart.y() + delta.y(), qMax(0, PAGE_H - boxStart.height())));
	}
	boxes[selected] = box;
	update();
	emit changed(selected, box);
}

void LowerThirdsCanvas::mouseReleaseEvent(QMouseEvent *)
{
	dragging = false;
	resizing = false;
}
