#include "wide-scene.hpp"
#include "nera-common.hpp"

#include <obs-module.h>
#include <obs.hpp>

#include <QComboBox>
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QUrl>
#include <QVBoxLayout>

namespace {

enum Kind { Nothing = 0, Media = 1, FreeText = 2, SameText = 3 };

struct Zone {
	int percent = 0;
	int kind = Nothing;
	QString file;
	QString text;
};

QJsonObject toJson(const Zone &zone)
{
	return {{"percent", zone.percent}, {"kind", zone.kind}, {"file", zone.file}, {"text", zone.text}};
}

Zone fromJson(const QJsonObject &object, int defaultPercent)
{
	Zone zone;
	zone.percent = object.value("percent").toInt(defaultPercent);
	zone.kind = object.value("kind").toInt(SameText);
	zone.file = object.value("file").toString();
	zone.text = object.value("text").toString();
	return zone;
}

QByteArray sourceName(const char *key)
{
	return QByteArray(obs_module_text(key));
}

void removeSource(const QByteArray &name)
{
	OBSSourceAutoRelease source = obs_get_source_by_name(name.constData());
	if (source) {
		obs_source_remove(source);
	}
}

bool isVideo(const QString &file)
{
	static const QStringList extensions = {"mp4", "mov", "mkv", "webm", "avi", "m4v"};
	return extensions.contains(QFileInfo(file).suffix().toLower());
}

/* Free text on the sides: a small page given to a browser source. */
QByteArray textPage(const QString &text)
{
	QString html = QStringLiteral(
		"<html><body style=\"margin:0;height:100vh;display:flex;align-items:center;justify-content:center;"
		"background:transparent;color:#fff;font-family:'Segoe UI','Helvetica Neue',Arial,sans-serif;"
		"font-weight:600;text-align:center;font-size:6vh;text-shadow:0 2px 8px #000;padding:4vh;"
		"box-sizing:border-box\"><div>");
	html += text.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>"));
	html += QStringLiteral("</div></body></html>");
	return QByteArray("data:text/html;charset=utf-8,") + QUrl::toPercentEncoding(html);
}

/* Puts a source of the wanted kind in its zone of the scene. */
void place(obs_scene_t *scene, const QByteArray &name, const Zone &zone, int x, int width, int height)
{
	removeSource(name);
	if (zone.kind == Nothing || width <= 0) {
		return;
	}
	OBSDataAutoRelease settings = obs_data_create();
	const char *id = nullptr;
	bool cover = false;

	if (zone.kind == Media) {
		if (zone.file.isEmpty()) {
			return;
		}
		cover = true;
		if (isVideo(zone.file)) {
			id = "ffmpeg_source";
			obs_data_set_bool(settings, "is_local_file", true);
			obs_data_set_string(settings, "local_file", zone.file.toUtf8().constData());
			obs_data_set_bool(settings, "looping", true);
			obs_data_set_bool(settings, "close_when_inactive", false);
		} else {
			id = "image_source";
			obs_data_set_string(settings, "file", zone.file.toUtf8().constData());
		}
	} else {
		id = "browser_source";
		obs_data_set_int(settings, "width", width);
		obs_data_set_int(settings, "height", height);
		if (zone.kind == FreeText) {
			obs_data_set_bool(settings, "is_local_file", false);
			obs_data_set_string(settings, "url", textPage(zone.text).constData());
		} else {
			char *page = obs_module_file("web/nera-screen.html");
			if (!page) {
				return;
			}
			obs_data_set_bool(settings, "is_local_file", true);
			obs_data_set_string(settings, "local_file", page);
			bfree(page);
		}
	}

	OBSSourceAutoRelease source = obs_source_create(id, name.constData(), settings, nullptr);
	if (!source) {
		return;
	}
	obs_sceneitem_t *item = obs_scene_add(scene, source);
	if (!item) {
		return;
	}
	vec2 position, bounds;
	vec2_set(&position, static_cast<float>(x), 0.0f);
	vec2_set(&bounds, static_cast<float>(width), static_cast<float>(height));
	obs_sceneitem_set_pos(item, &position);
	if (cover) {
		obs_sceneitem_set_bounds_type(item, OBS_BOUNDS_SCALE_OUTER);
		obs_sceneitem_set_bounds_crop(item, true);
	} else {
		obs_sceneitem_set_bounds_type(item, OBS_BOUNDS_STRETCH);
	}
	obs_sceneitem_set_bounds(item, &bounds);
}

bool apply(const Zone &left, const Zone &right)
{
	obs_video_info ovi = {};
	if (!obs_get_video_info(&ovi)) {
		return false;
	}
	const int total = static_cast<int>(ovi.base_width);
	const int height = static_cast<int>(ovi.base_height);
	const int leftWidth = total * left.percent / 100;
	const int rightWidth = total * right.percent / 100;
	const int centerWidth = total - leftWidth - rightWidth;

	const QByteArray sceneTitle = sourceName("Wide.Scene");
	OBSSourceAutoRelease existing = obs_get_source_by_name(sceneTitle.constData());
	OBSSceneAutoRelease created;
	obs_scene_t *scene = nullptr;
	if (existing) {
		scene = obs_scene_from_source(existing);
	} else {
		created = obs_scene_create(sceneTitle.constData());
		scene = created;
	}
	if (!scene) {
		return false;
	}

	/* A black background, so that an empty zone is black. */
	const QByteArray backName = sourceName("Wide.Background");
	removeSource(backName);
	{
		OBSDataAutoRelease settings = obs_data_create();
		obs_data_set_int(settings, "color", 0xFF000000);
		obs_data_set_int(settings, "width", total);
		obs_data_set_int(settings, "height", height);
		OBSSourceAutoRelease back = obs_source_create("color_source", backName.constData(), settings, nullptr);
		if (back) {
			if (obs_sceneitem_t *item = obs_scene_add(scene, back)) {
				obs_sceneitem_set_order(item, OBS_ORDER_MOVE_BOTTOM);
			}
		}
	}

	Zone center;
	center.kind = SameText;
	place(scene, sourceName("Wide.Left"), left, 0, leftWidth, height);
	place(scene, sourceName("Wide.Center"), center, leftWidth, centerWidth, height);
	place(scene, sourceName("Wide.Right"), right, leftWidth + centerWidth, rightWidth, height);
	return true;
}

/* One side of the scene in the dialog. */
class SideEditor : public QGroupBox {
public:
	SideEditor(const QString &title, const Zone &zone, QWidget *parent) : QGroupBox(title, parent)
	{
		auto *form = new QFormLayout(this);
		percent = new QSpinBox();
		percent->setRange(0, 45);
		percent->setSuffix(QStringLiteral(" %"));
		percent->setValue(zone.percent);
		form->addRow(neraText("Wide.Width"), percent);

		kind = new QComboBox();
		kind->addItem(neraText("Wide.Nothing"), Nothing);
		kind->addItem(neraText("Wide.Media"), Media);
		kind->addItem(neraText("Wide.Text"), FreeText);
		kind->addItem(neraText("Wide.Same"), SameText);
		kind->setCurrentIndex(qBound(0, zone.kind, 3));
		form->addRow(neraText("Wide.Content"), kind);

		auto *fileRow = new QHBoxLayout();
		fileEdit = new QLineEdit(zone.file);
		fileEdit->setReadOnly(true);
		auto *choose = new QPushButton(neraText("Wide.Choose"));
		fileRow->addWidget(fileEdit, 1);
		fileRow->addWidget(choose);
		fileBox = new QWidget();
		fileBox->setLayout(fileRow);
		fileRow->setContentsMargins(0, 0, 0, 0);
		form->addRow(neraText("Wide.File"), fileBox);

		textEdit = new QPlainTextEdit(zone.text);
		textEdit->setFixedHeight(70);
		form->addRow(neraText("Wide.TextLabel"), textEdit);

		QObject::connect(choose, &QPushButton::clicked, this, [this]() {
			const QString file = QFileDialog::getOpenFileName(this, neraText("Wide.Media"), QString(),
									  neraText("Wide.MediaFilter"));
			if (!file.isEmpty()) {
				fileEdit->setText(file);
			}
		});
		QObject::connect(kind, &QComboBox::currentIndexChanged, this, [this]() { refresh(); });
		refresh();
	}

	Zone value() const
	{
		Zone zone;
		zone.percent = percent->value();
		zone.kind = kind->currentData().toInt();
		zone.file = fileEdit->text();
		zone.text = textEdit->toPlainText();
		return zone;
	}

	QSpinBox *widthBox() const { return percent; }

private:
	void refresh()
	{
		const int current = kind->currentData().toInt();
		fileBox->setEnabled(current == Media);
		textEdit->setEnabled(current == FreeText);
	}

	QSpinBox *percent = nullptr;
	QComboBox *kind = nullptr;
	QLineEdit *fileEdit = nullptr;
	QWidget *fileBox = nullptr;
	QPlainTextEdit *textEdit = nullptr;
};

} // namespace

void neraWideSceneDialog(QWidget *parent)
{
	const QJsonObject saved = neraReadJson("widescene.json").object();

	QDialog dialog(parent);
	dialog.setWindowTitle(neraText("Wide.Title"));
	dialog.resize(480, 0);
	auto *layout = new QVBoxLayout(&dialog);
	auto *intro = new QLabel(neraText("Wide.Intro"));
	intro->setWordWrap(true);
	layout->addWidget(intro);

	auto *left = new SideEditor(neraText("Wide.LeftTitle"), fromJson(saved.value("left").toObject(), 25), &dialog);
	auto *right =
		new SideEditor(neraText("Wide.RightTitle"), fromJson(saved.value("right").toObject(), 25), &dialog);
	layout->addWidget(left);
	auto *middle = new QLabel();
	middle->setAlignment(Qt::AlignCenter);
	layout->addWidget(middle);
	layout->addWidget(right);

	const auto refreshMiddle = [=]() {
		middle->setText(neraText("Wide.CenterInfo").arg(100 - left->widthBox()->value() - right->widthBox()->value()));
	};
	QObject::connect(left->widthBox(), &QSpinBox::valueChanged, &dialog, refreshMiddle);
	QObject::connect(right->widthBox(), &QSpinBox::valueChanged, &dialog, refreshMiddle);
	refreshMiddle();

	auto *buttons = new QHBoxLayout();
	auto *create = new QPushButton(neraText("Wide.Apply"));
	auto *close = new QPushButton(neraText("Wide.Close"));
	buttons->addStretch();
	buttons->addWidget(create);
	buttons->addWidget(close);
	layout->addLayout(buttons);

	QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
	QObject::connect(create, &QPushButton::clicked, &dialog, [&]() {
		const Zone leftZone = left->value();
		const Zone rightZone = right->value();
		neraWriteJson("widescene.json",
			      QJsonDocument(QJsonObject{{"left", toJson(leftZone)}, {"right", toJson(rightZone)}}));
		const bool done = apply(leftZone, rightZone);
		QMessageBox::information(&dialog, neraText("Wide.Title"),
					 neraText(done ? "Wide.Done" : "Wide.Failed"));
	});
	dialog.exec();
}
