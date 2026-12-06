#include "lt-editor.hpp"
#include "lt-canvas.hpp"
#include "browser-event.hpp"

#include <obs-module.h>
#include <util/platform.h>

#include <QBoxLayout>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QFile>
#include <QFontComboBox>
#include <QFormLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSpinBox>

namespace {

const char *const PAGE_NAME = "lower-thirds.html";

QString tr_(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

QString configFile()
{
	char *directory = obs_module_config_path("");
	if (directory) {
		os_mkdirs(directory);
	}
	bfree(directory);

	char *path = obs_module_config_path("lower-thirds.json");
	const QString result = QString::fromUtf8(path ? path : "");
	bfree(path);
	return result;
}

QJsonObject readConfig()
{
	QFile file(configFile());
	if (!file.open(QIODevice::ReadOnly)) {
		return {};
	}
	return QJsonDocument::fromJson(file.readAll()).object();
}

QJsonObject textBox(int x, int y, int w, int h, int size, bool bold, const char *color, const char *align)
{
	return {{"x", x},       {"y", y},       {"w", w},        {"h", h},        {"font", "Helvetica"},
		{"size", size}, {"bold", bold}, {"color", color}, {"align", align}};
}

QJsonObject bandBox(int opacity, int radius)
{
	return {{"x", 96},           {"y", 736},         {"w", 1728},      {"h", 280},
		{"color", "#141414"}, {"opacity", opacity}, {"radius", radius}};
}

/* The first one matches the default style of the page. */
QJsonObject defaultTemplates()
{
	const QJsonObject classic{{"band", bandBox(85, 0)},
				  {"reference", textBox(136, 756, 1648, 44, 30, true, "#d9d9d9", "left")},
				  {"text", textBox(136, 810, 1648, 190, 52, false, "#ffffff", "left")}};
	const QJsonObject centered{{"band", bandBox(0, 0)},
				   {"reference", textBox(136, 960, 1648, 44, 30, false, "#ffffff", "center")},
				   {"text", textBox(136, 780, 1648, 170, 56, true, "#ffffff", "center")}};
	return {{tr_("LT.Classic"), classic}, {tr_("LT.NoBand"), centered}};
}

bool isPageSource(obs_source_t *source, QString *path)
{
	if (strcmp(obs_source_get_unversioned_id(source), "browser_source") != 0) {
		return false;
	}
	OBSDataAutoRelease settings = obs_source_get_settings(source);
	const bool local = obs_data_get_bool(settings, "is_local_file");
	const QString address = QString::fromUtf8(obs_data_get_string(settings, local ? "local_file" : "url"));
	if (!address.endsWith(QLatin1String(PAGE_NAME), Qt::CaseInsensitive) &&
	    !address.endsWith(QLatin1String("nera-screen.html"), Qt::CaseInsensitive)) {
		return false;
	}
	if (path) {
		*path = address;
	}
	return true;
}

struct Broadcast {
	QJsonObject detail;
	int count = 0;
};

int sendToPages(const QJsonObject &style)
{
	Broadcast broadcast{{{"style", style}, {"save", true}}, 0};
	obs_enum_sources(
		[](void *param, obs_source_t *source) {
			auto *target = static_cast<Broadcast *>(param);
			if (isPageSource(source, nullptr)) {
				sendBrowserEvent(source, "lt-style", target->detail);
				target->count++;
			}
			return true;
		},
		&broadcast);
	return broadcast.count;
}

QSpinBox *numberBox(int minimum, int maximum, const QString &suffix = QString())
{
	auto *box = new QSpinBox();
	box->setRange(minimum, maximum);
	box->setSuffix(suffix);
	return box;
}

} // namespace

LowerThirdsEditor::LowerThirdsEditor(QWidget *parent) : QDialog(parent)
{
	setWindowTitle(tr_("LT.Title"));
	setWindowFlag(Qt::WindowMaximizeButtonHint);
	resize(1100, 640);

	loadTemplates();

	auto *layout = new QVBoxLayout(this);

	auto *top = new QHBoxLayout();
	top->addWidget(new QLabel(tr_("LT.Template")));
	templateBox = new QComboBox();
	templateBox->setMinimumWidth(220);
	top->addWidget(templateBox);
	auto *duplicate = new QPushButton(tr_("LT.Duplicate"));
	auto *rename = new QPushButton(tr_("LT.Rename"));
	auto *remove = new QPushButton(tr_("LT.Remove"));
	for (QPushButton *button : {duplicate, rename, remove}) {
		button->setAutoDefault(false);
		top->addWidget(button);
	}
	top->addStretch();
	top->addWidget(new QLabel(tr_("LT.Sample")));
	sampleBox = new QComboBox();
	sampleBox->addItems({tr_("LT.SampleVerse"), tr_("LT.SampleSong"), tr_("LT.SampleLong")});
	top->addWidget(sampleBox);
	layout->addLayout(top);

	auto *middle = new QHBoxLayout();
	canvas = new LowerThirdsCanvas(this);
	middle->addWidget(canvas, 1);
	middle->addWidget(createProperties());
	layout->addLayout(middle, 1);

	auto *bottom = new QHBoxLayout();
	status = new QLabel();
	status->setWordWrap(true);
	bottom->addWidget(status, 1);
	auto *applyButton = new QPushButton(tr_("LT.Apply"));
	auto *closeButton = new QPushButton(tr_("LT.Close"));
	applyButton->setAutoDefault(false);
	closeButton->setAutoDefault(false);
	bottom->addWidget(applyButton);
	bottom->addWidget(closeButton);
	layout->addLayout(bottom);

	connect(duplicate, &QPushButton::clicked, this, &LowerThirdsEditor::duplicateTemplate);
	connect(rename, &QPushButton::clicked, this, &LowerThirdsEditor::renameTemplate);
	connect(remove, &QPushButton::clicked, this, &LowerThirdsEditor::removeTemplate);
	connect(templateBox, &QComboBox::currentIndexChanged, this, &LowerThirdsEditor::changeTemplate);
	connect(sampleBox, &QComboBox::currentIndexChanged, this, [this]() { sendPreview(); });
	connect(applyButton, &QPushButton::clicked, this, &LowerThirdsEditor::apply);
	connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);
	connect(canvas, &LowerThirdsCanvas::picked, this, &LowerThirdsEditor::selectElement);
	connect(canvas, &LowerThirdsCanvas::changed, this, &LowerThirdsEditor::boxChanged);

	/* The page may still be loading, and a browser source drops events until
	 * then, so the preview is resent about once a second. */
	connect(&refresh, &QTimer::timeout, this, [this]() {
		static int ticks = 0;
		if (++ticks % 10 == 0) {
			sendPreview();
		}
		canvas->capture(preview);
	});

	refreshTemplateList();
	loadFields();
}

LowerThirdsEditor::~LowerThirdsEditor()
{
	releasePreview();
}

QWidget *LowerThirdsEditor::createProperties()
{
	auto *panel = new QWidget();
	panel->setFixedWidth(260);
	auto *layout = new QVBoxLayout(panel);
	layout->setContentsMargins(0, 0, 0, 0);

	elementBox = new QComboBox();
	elementBox->addItem(tr_("LT.Text"), QStringLiteral("text"));
	elementBox->addItem(tr_("LT.Reference"), QStringLiteral("reference"));
	elementBox->addItem(tr_("LT.Band"), QStringLiteral("band"));
	layout->addWidget(elementBox);

	auto *geometry = new QFormLayout();
	xBox = numberBox(0, 1920);
	yBox = numberBox(0, 1080);
	wBox = numberBox(20, 1920);
	hBox = numberBox(10, 1080);
	geometry->addRow(QStringLiteral("X"), xBox);
	geometry->addRow(QStringLiteral("Y"), yBox);
	geometry->addRow(tr_("LT.Width"), wBox);
	geometry->addRow(tr_("LT.Height"), hBox);
	colorButton = new QPushButton();
	colorButton->setAutoDefault(false);
	geometry->addRow(tr_("LT.Color"), colorButton);
	layout->addLayout(geometry);

	textFields = new QWidget();
	auto *text = new QFormLayout(textFields);
	text->setContentsMargins(0, 0, 0, 0);
	fontBox = new QFontComboBox();
	sizeBox = numberBox(20, 200, QStringLiteral(" px"));
	boldBox = new QCheckBox();
	alignBox = new QComboBox();
	alignBox->addItem(tr_("LT.Left"), QStringLiteral("left"));
	alignBox->addItem(tr_("LT.Center"), QStringLiteral("center"));
	alignBox->addItem(tr_("LT.Right"), QStringLiteral("right"));
	text->addRow(tr_("LT.Font"), fontBox);
	text->addRow(tr_("LT.Size"), sizeBox);
	text->addRow(tr_("LT.Bold"), boldBox);
	text->addRow(tr_("LT.Align"), alignBox);
	layout->addWidget(textFields);

	bandFields = new QWidget();
	auto *band = new QFormLayout(bandFields);
	band->setContentsMargins(0, 0, 0, 0);
	opacityBox = numberBox(0, 100, QStringLiteral(" %"));
	radiusBox = numberBox(0, 200, QStringLiteral(" px"));
	band->addRow(tr_("LT.Opacity"), opacityBox);
	band->addRow(tr_("LT.Radius"), radiusBox);
	layout->addWidget(bandFields);
	layout->addStretch();

	connect(elementBox, &QComboBox::currentIndexChanged, this,
		[this]() { selectElement(elementBox->currentData().toString()); });
	for (QSpinBox *box : {xBox, yBox, wBox, hBox, sizeBox, opacityBox, radiusBox}) {
		connect(box, &QSpinBox::valueChanged, this, &LowerThirdsEditor::fieldsChanged);
	}
	connect(fontBox, &QFontComboBox::currentFontChanged, this, &LowerThirdsEditor::fieldsChanged);
	connect(boldBox, &QCheckBox::toggled, this, &LowerThirdsEditor::fieldsChanged);
	connect(alignBox, &QComboBox::currentIndexChanged, this, &LowerThirdsEditor::fieldsChanged);
	connect(colorButton, &QPushButton::clicked, this, &LowerThirdsEditor::chooseColor);
	return panel;
}

void LowerThirdsEditor::showEvent(QShowEvent *event)
{
	QDialog::showEvent(event);
	createPreview();
	refresh.start(100);
}

void LowerThirdsEditor::hideEvent(QHideEvent *event)
{
	QDialog::hideEvent(event);
	releasePreview();
}

/* The preview is a private browser source on the same page file as the one the
 * user added, so that it renders exactly what will be broadcast. */
void LowerThirdsEditor::createPreview()
{
	if (preview) {
		return;
	}

	QString path;
	obs_enum_sources(
		[](void *param, obs_source_t *source) {
			return !isPageSource(source, static_cast<QString *>(param));
		},
		&path);

	if (path.isEmpty()) {
		status->setText(tr_("LT.NoSource"));
		return;
	}

	OBSDataAutoRelease settings = obs_data_create();
	const bool isUrl = path.contains(QStringLiteral("://"));
	obs_data_set_bool(settings, "is_local_file", !isUrl);
	obs_data_set_string(settings, isUrl ? "url" : "local_file", path.toUtf8().constData());
	obs_data_set_int(settings, "width", 1920);
	obs_data_set_int(settings, "height", 1080);

	preview = obs_source_create_private("browser_source", "lower-thirds-preview", settings);
	if (preview) {
		obs_source_inc_showing(preview);
		status->clear();
		sendPreview();
	} else {
		status->setText(tr_("LT.NoBrowser"));
	}
}

void LowerThirdsEditor::releasePreview()
{
	refresh.stop();
	if (preview) {
		obs_source_dec_showing(preview);
		preview = nullptr;
	}
}

void LowerThirdsEditor::sendPreview()
{
	if (!preview) {
		return;
	}
	static const char *const keys[][2] = {{"LT.VerseText", "LT.VerseReference"},
					      {"LT.SongText", nullptr},
					      {"LT.LongText", "LT.VerseReference"}};
	const int sample = qBound(0, sampleBox->currentIndex(), 2);

	sendBrowserEvent(preview, "lt-style", {{"style", currentStyle()}, {"save", false}});
	sendBrowserEvent(preview, "lt-demo",
		  {{"text", tr_(keys[sample][0])},
		   {"reference", keys[sample][1] ? tr_(keys[sample][1]) : QString()}});
}

QJsonObject LowerThirdsEditor::currentStyle() const
{
	return templates.value(current).toObject();
}

void LowerThirdsEditor::setCurrentStyle(const QJsonObject &next)
{
	templates.insert(current, next);
	modified = true;
}

void LowerThirdsEditor::selectElement(const QString &name)
{
	selected = name;
	loadFields();
}

void LowerThirdsEditor::loadFields()
{
	loading = true;
	const QJsonObject all = currentStyle();
	const QJsonObject box = all.value(selected).toObject();
	const bool band = selected == QLatin1String("band");

	elementBox->setCurrentIndex(elementBox->findData(selected));
	xBox->setValue(box.value("x").toInt());
	yBox->setValue(box.value("y").toInt());
	wBox->setValue(box.value("w").toInt());
	hBox->setValue(box.value("h").toInt());
	colorButton->setText(box.value("color").toString());
	textFields->setVisible(!band);
	bandFields->setVisible(band);
	if (band) {
		opacityBox->setValue(box.value("opacity").toInt());
		radiusBox->setValue(box.value("radius").toInt());
	} else {
		fontBox->setCurrentFont(QFont(box.value("font").toString()));
		sizeBox->setValue(box.value("size").toInt());
		boldBox->setChecked(box.value("bold").toBool());
		alignBox->setCurrentIndex(alignBox->findData(box.value("align").toString()));
	}
	loading = false;

	QMap<QString, QRect> boxes;
	for (const QString &name : all.keys()) {
		const QJsonObject item = all.value(name).toObject();
		boxes.insert(name, QRect(item.value("x").toInt(), item.value("y").toInt(), item.value("w").toInt(),
					 item.value("h").toInt()));
	}
	canvas->setBoxes(boxes, selected);
}

void LowerThirdsEditor::fieldsChanged()
{
	if (loading) {
		return;
	}
	QJsonObject all = currentStyle();
	QJsonObject box = all.value(selected).toObject();
	box.insert("x", xBox->value());
	box.insert("y", yBox->value());
	box.insert("w", wBox->value());
	box.insert("h", hBox->value());
	if (selected == QLatin1String("band")) {
		box.insert("opacity", opacityBox->value());
		box.insert("radius", radiusBox->value());
	} else {
		/* Keep a font missing on this computer until another one is picked. */
		if (sender() == fontBox) {
			box.insert("font", fontBox->currentFont().family());
		}
		box.insert("size", sizeBox->value());
		box.insert("bold", boldBox->isChecked());
		box.insert("align", alignBox->currentData().toString());
	}
	all.insert(selected, box);
	setCurrentStyle(all);
	loadFields();
	sendPreview();
}

void LowerThirdsEditor::boxChanged(const QString &name, const QRect &rect)
{
	QJsonObject all = currentStyle();
	QJsonObject box = all.value(name).toObject();
	box.insert("x", rect.x());
	box.insert("y", rect.y());
	box.insert("w", rect.width());
	box.insert("h", rect.height());
	all.insert(name, box);
	setCurrentStyle(all);
	selected = name;
	loadFields();
	sendPreview();
}

void LowerThirdsEditor::chooseColor()
{
	QJsonObject all = currentStyle();
	QJsonObject box = all.value(selected).toObject();
	const QColor color = QColorDialog::getColor(QColor(box.value("color").toString()), this, tr_("LT.Color"));
	if (!color.isValid()) {
		return;
	}
	box.insert("color", color.name());
	all.insert(selected, box);
	setCurrentStyle(all);
	loadFields();
	sendPreview();
}

void LowerThirdsEditor::apply()
{
	saveTemplates();
	modified = false;
	const int count = sendToPages(currentStyle());
	status->setText(count ? tr_("LT.Applied") : tr_("LT.NoSource"));
	createPreview();
	if (preview) {
		refresh.start(100);
	}
}

void LowerThirdsEditor::reject()
{
	if (modified) {
		const auto answer = QMessageBox::question(
			this, tr_("LT.Title"), tr_("LT.Unsaved"),
			QMessageBox::Apply | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Apply);
		if (answer == QMessageBox::Cancel) {
			return;
		}
		if (answer == QMessageBox::Apply) {
			apply();
		} else {
			loadTemplates();
			modified = false;
			refreshTemplateList();
			loadFields();
		}
	}
	QDialog::reject();
}

void LowerThirdsEditor::pushSavedStyle()
{
	const QJsonObject config = readConfig();
	const QJsonObject style =
		config.value("templates").toObject().value(config.value("current").toString()).toObject();
	if (!style.isEmpty()) {
		sendToPages(style);
	}
}

void LowerThirdsEditor::loadTemplates()
{
	const QJsonObject config = readConfig();
	templates = config.value("templates").toObject();
	if (templates.isEmpty()) {
		templates = defaultTemplates();
		current = tr_("LT.Classic");
	} else {
		current = config.value("current").toString();
		if (!templates.contains(current)) {
			current = templates.keys().first();
		}
	}
}

/* "current" is the template on air, chosen with the Apply button. */
void LowerThirdsEditor::saveTemplates() const
{
	QSaveFile file(configFile());
	if (file.open(QIODevice::WriteOnly)) {
		file.write(QJsonDocument(QJsonObject{{"current", current}, {"templates", templates}}).toJson());
		file.commit();
	}
}

void LowerThirdsEditor::refreshTemplateList()
{
	const QSignalBlocker block(templateBox);
	templateBox->clear();
	templateBox->addItems(templates.keys());
	templateBox->setCurrentText(current);
}

void LowerThirdsEditor::changeTemplate(int index)
{
	if (index < 0) {
		return;
	}
	current = templateBox->itemText(index);
	loadFields();
	sendPreview();
}

void LowerThirdsEditor::duplicateTemplate()
{
	const QString name = QInputDialog::getText(this, tr_("LT.Duplicate"), tr_("LT.Name"), QLineEdit::Normal,
						   tr_("LT.Copy").arg(current))
				     .trimmed();
	if (name.isEmpty() || templates.contains(name)) {
		return;
	}
	templates.insert(name, currentStyle());
	current = name;
	modified = true;
	refreshTemplateList();
}

void LowerThirdsEditor::renameTemplate()
{
	const QString name =
		QInputDialog::getText(this, tr_("LT.Rename"), tr_("LT.Name"), QLineEdit::Normal, current).trimmed();
	if (name.isEmpty() || templates.contains(name)) {
		return;
	}
	templates.insert(name, currentStyle());
	templates.remove(current);
	current = name;
	modified = true;
	refreshTemplateList();
}

void LowerThirdsEditor::removeTemplate()
{
	if (templates.size() < 2 ||
	    QMessageBox::question(this, tr_("LT.Remove"), tr_("LT.RemoveConfirm").arg(current)) != QMessageBox::Yes) {
		return;
	}
	templates.remove(current);
	current = templates.keys().first();
	modified = true;
	refreshTemplateList();
	loadFields();
	sendPreview();
}
