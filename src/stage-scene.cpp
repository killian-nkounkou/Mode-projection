#include "stage-scene.hpp"
#include "browser-event.hpp"
#include "nera-common.hpp"

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <mutex>
#include <obs.hpp>

#include <algorithm>
#include <utility>

#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QDialog>
#include <QDialogButtonBox>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QMap>
#include <QVBoxLayout>

namespace {

/* What the page shows; sent again at every tick, so a page that loads late catches up. */
QString clockText;
QString timerText;
QString messageText;

/* ---- A source that shows the program, for the "Programme" panel. ---- */

const char *mirrorName(void *)
{
	return "NERA - Programme";
}

void *mirrorCreate(obs_data_t *, obs_source_t *)
{
	return bzalloc(1);
}

void mirrorDestroy(void *data)
{
	bfree(data);
}

uint32_t mirrorWidth(void *)
{
	obs_video_info ovi = {};
	return obs_get_video_info(&ovi) ? ovi.base_width : 1920;
}

uint32_t mirrorHeight(void *)
{
	obs_video_info ovi = {};
	return obs_get_video_info(&ovi) ? ovi.base_height : 1080;
}

/* The scene on air, known from the interface thread (the drawing thread must not ask the interface). */
std::mutex programLock;
obs_weak_source_t *programScene = nullptr;

void mirrorRender(void *, gs_effect_t *)
{
	/* The scene on air is drawn itself, like a nested scene; the stage scene never draws itself. */
	OBSSourceAutoRelease program;
	{
		std::lock_guard<std::mutex> guard(programLock);
		program = obs_weak_source_get_source(programScene);
	}
	if (program) {
		const QByteArray own = QString::fromUtf8(obs_module_text("Stage.Scene")).toUtf8();
		const char *programName = obs_source_get_name(program);
		if (programName && own != programName) {
			obs_source_video_render(program);
		}
		return;
	}
	gs_texture_t *texture = obs_get_main_texture();
	if (!texture) {
		return;
	}
	gs_effect_t *effect = obs_get_base_effect(OBS_EFFECT_OPAQUE);
	gs_eparam_t *image = gs_effect_get_param_by_name(effect, "image");
	gs_effect_set_texture(image, texture);
	while (gs_effect_loop(effect, "Draw")) {
		gs_draw_sprite(texture, 0, gs_texture_get_width(texture), gs_texture_get_height(texture));
	}
}

obs_source_info mirrorInfo()
{
	obs_source_info info = {};
	info.id = "nera_program_mirror";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_DO_NOT_DUPLICATE;
	info.get_name = mirrorName;
	info.create = mirrorCreate;
	info.destroy = mirrorDestroy;
	info.get_width = mirrorWidth;
	info.get_height = mirrorHeight;
	info.video_render = mirrorRender;
	return info;
}

QByteArray name(const char *key)
{
	return QByteArray(obs_module_text(key));
}

obs_sceneitem_t *itemNamed(obs_scene_t *scene, const QByteArray &sourceName)
{
	return obs_scene_find_source(scene, sourceName.constData());
}

/* The sources of the first versions (text sources and the old NERA source) are not used any more. */
void removeOld(obs_scene_t *scene)
{
	for (const char *key : {"Stage.Clock", "Stage.Timer", "Stage.Title", "Stage.Message"}) {
		if (obs_sceneitem_t *item = itemNamed(scene, name(key))) {
			obs_sceneitem_remove(item);
		}
	}
	const QByteArray old = QByteArray(obs_module_text("Nera.ScreenSource")) + " - " + obs_module_text("Nera.StageSuffix");
	if (obs_sceneitem_t *item = itemNamed(scene, old)) {
		obs_sceneitem_remove(item);
	}
}

struct Rect {
	bool show = false;
	double x = 0, y = 0, w = 0, h = 0;
};

using Layout = QMap<QString, Rect>;

/* Extra things the pages show. */
QString notesText;
QString serviceText;
QJsonArray planItems;
int planRow = -1;
int timerTotal = 0; /* seconds, for the progress bar */
QString logoData;   /* a picture as a data URL, or empty */

const char *const kElements[] = {"main", "next", "program", "clock", "timer", "message", "notes", "plan", "service"};

QJsonObject currentElements()
{
	QJsonObject saved = neraReadJson("options.json").object().value("stage").toObject();
	for (const char *key : kElements) {
		if (!saved.contains(QLatin1String(key))) {
			const QString name = QLatin1String(key);
			saved[name] = !(name == QLatin1String("notes") || name == QLatin1String("plan") || name == QLatin1String("service"));
		}
	}
	if (!saved.contains("blink")) {
		saved["blink"] = true;
	}
	for (const auto &pair : {std::pair<const char *, const char *>{"design", "classic"}, {"theme", "dark"}, {"size", "medium"}, {"side", "left"}}) {
		if (!saved.contains(QLatin1String(pair.first))) {
			saved[QLatin1String(pair.first)] = QLatin1String(pair.second);
		}
	}
	return saved;
}

/* A design is a list of columns; each column stacks panels from top to bottom.
 * "row" is the clock and the timer side by side. A panel that is turned off gives its room to the others. */
struct Piece {
	const char *key;
	char kind; /* 'f' fixed height, 'a' the program (keeps 16:9), 'x' shares what is left */
	double value;
};
struct Column {
	double width;
	QList<Piece> pieces;
};

QList<Column> designColumns(const QString &design)
{
	if (design == QLatin1String("preacher")) {
		return {{0.55, {{"service", 'f', 100}, {"notes", 'x', 1.0}, {"plan", 'x', 0.6}}},
			{0.45, {{"row", 'f', 172}, {"main", 'x', 1.0}, {"message", 'x', 0.5}, {"program", 'a', 0}}}};
	}
	if (design == QLatin1String("giant")) {
		return {{0.7, {{"main", 'x', 1.0}, {"row", 'f', 140}}},
			{0.3, {{"service", 'f', 100}, {"program", 'a', 0}, {"plan", 'x', 0.8}, {"notes", 'x', 0.8}, {"message", 'x', 0.6}}}};
	}
	if (design == QLatin1String("control")) {
		return {{0.6, {{"program", 'a', 0}, {"plan", 'x', 1.0}}},
			{0.4, {{"service", 'f', 100}, {"row", 'f', 172}, {"main", 'x', 1.0}, {"notes", 'x', 0.8}, {"message", 'x', 0.5}}}};
	}
	return {{0.5, {{"main", 'x', 1.0}}},
		{0.5, {{"service", 'f', 100}, {"row", 'f', 172}, {"program", 'a', 0}, {"plan", 'x', 0.8}, {"notes", 'x', 0.8}, {"message", 'x', 0.7}}}};
}

/* The places of the panels on a 1920x1080 picture, from the chosen elements. */
Layout computeLayout(const QJsonObject &wanted, bool withProgram)
{
	const double margin = 24.0;
	const double gap = 24.0;
	const auto on = [&](const char *key) { return wanted.value(QLatin1String(key)).toBool(false); };
	const bool clock = on("clock");
	const bool timer = on("timer");
	QMap<QString, bool> enabled = {{"main", on("main")},     {"program", withProgram && on("program")},
				       {"message", on("message")}, {"notes", on("notes")},
				       {"plan", on("plan")},       {"service", on("service")},
				       {"row", clock || timer}};
	bool any = false;
	for (const bool value : enabled) {
		any = any || value;
	}
	if (!any) {
		enabled["main"] = true;
	}

	/* keep the columns that have something to show */
	QList<Column> columns;
	for (const Column &column : designColumns(wanted.value("design").toString())) {
		Column kept{column.width, {}};
		for (const Piece &piece : column.pieces) {
			if (enabled.value(QLatin1String(piece.key))) {
				kept.pieces.append(piece);
			}
		}
		if (!kept.pieces.isEmpty()) {
			columns.append(kept);
		}
	}
	if (wanted.value("side").toString() == QLatin1String("right")) {
		std::reverse(columns.begin(), columns.end());
	}
	Layout layout;
	double totalWidth = 0.0;
	for (const Column &column : columns) {
		totalWidth += column.width;
	}
	const double usable = 1920.0 - 2 * margin - gap * double(columns.size() - 1);
	const double height = 1080.0 - 2 * margin;
	double x = margin;
	for (const Column &column : columns) {
		const double width = usable * column.width / totalWidth;
		double fixedSum = 0.0, weights = 0.0;
		int flexCount = 0;
		bool hasProgram = false;
		for (const Piece &piece : column.pieces) {
			if (piece.kind == 'f') {
				fixedSum += piece.value;
			} else if (piece.kind == 'x') {
				weights += piece.value;
				++flexCount;
			} else {
				hasProgram = true;
			}
		}
		const double available = height - gap * double(column.pieces.size() - 1) - fixedSum;
		double programHeight = 0.0;
		if (hasProgram) {
			const double desired = (width - 48.0) * 9.0 / 16.0 + 48.0;
			programHeight = std::max(160.0, std::min(desired, available - 150.0 * flexCount));
			programHeight = std::min(programHeight, available);
		}
		const double flexRoom = available - programHeight;
		double y = margin;
		for (const Piece &piece : column.pieces) {
			const QString key = QLatin1String(piece.key);
			if (piece.kind == 'f') {
				if (key == QLatin1String("row")) {
					const double each = (clock && timer) ? (width - gap) / 2.0 : width;
					double px = x;
					if (clock) {
						layout["clock"] = {true, px, y, each, piece.value};
						px += each + gap;
					}
					if (timer) {
						layout["timer"] = {true, px, y, each, piece.value};
					}
				} else {
					layout[key] = {true, x, y, width, piece.value};
				}
				y += piece.value + gap;
			} else if (piece.kind == 'a') {
				const double holeH = programHeight - 48.0;
				const double holeW = std::min(width - 48.0, holeH * 16.0 / 9.0);
				const double cardW = holeW + 48.0;
				const double cardH = holeW * 9.0 / 16.0 + 48.0;
				layout[key] = {true, x + (width - cardW) / 2.0, y, cardW, cardH};
				y += programHeight + gap;
			} else {
				const double share = weights > 0 ? std::max(120.0, flexRoom * piece.value / weights) : 120.0;
				layout[key] = {true, x, y, width, share};
				y += share + gap;
			}
		}
		x += width + gap;
	}
	return layout;
}

QJsonObject rectJson(const Rect &rect)
{
	return {{"show", rect.show}, {"x", rect.x}, {"y", rect.y}, {"w", rect.w}, {"h", rect.h}};
}

QJsonObject layoutJson(const Layout &layout)
{
	QJsonObject out;
	for (const char *key : {"main", "clock", "timer", "program", "message", "notes", "plan", "service"}) {
		out[QLatin1String(key)] = rectJson(layout.value(QLatin1String(key)));
	}
	return out;
}

QJsonObject layoutState()
{
	const QJsonObject wanted = currentElements();
	return {{"layout", layoutJson(computeLayout(wanted, true))},
		{"layoutRemote", layoutJson(computeLayout(wanted, false))},
		{"showNext", wanted.value("next").toBool(true)},
		{"theme", wanted.value("theme")},
		{"size", wanted.value("size")},
		{"blink", wanted.value("blink")},
		{"notes", notesText},
		{"service", serviceText},
		{"plan", planItems},
		{"planRow", planRow},
		{"timerTotal", timerTotal},
		{"logo", logoData}};
}

void pushState()
{
	OBSSourceAutoRelease display = obs_get_source_by_name(name("Stage.Display").constData());
	if (!display) {
		return;
	}
	QJsonObject detail = {{"clock", clockText}, {"timer", timerText}, {"message", messageText},
			      {"lang", QString::fromUtf8(obs_module_text("Stage.Lang"))}};
	const QJsonObject extra = layoutState();
	for (auto it = extra.begin(); it != extra.end(); ++it) {
		detail.insert(it.key(), it.value());
	}
	sendBrowserEvent(display, "stage-state", detail);
}

} // namespace

namespace StageScene {

void registerSources()
{
	static obs_source_info info = mirrorInfo();
	obs_register_source(&info);
}

void programChanged()
{
	OBSSourceAutoRelease current = obs_frontend_get_current_scene();
	std::lock_guard<std::mutex> guard(programLock);
	obs_weak_source_release(programScene);
	programScene = current ? obs_source_get_weak_source(current) : nullptr;
}

void releaseProgram()
{
	std::lock_guard<std::mutex> guard(programLock);
	obs_weak_source_release(programScene);
	programScene = nullptr;
}

QString sceneName()
{
	return QString::fromUtf8(obs_module_text("Stage.Scene"));
}

void loadLogo();

bool ensure()
{
	if (logoData.isEmpty()) {
		loadLogo();
	}
	const QByteArray sceneTitle = name("Stage.Scene");
	OBSSourceAutoRelease existing = obs_get_source_by_name(sceneTitle.constData());
	OBSSceneAutoRelease created;
	obs_scene_t *target = nullptr;

	if (existing) {
		target = obs_scene_from_source(existing);
	} else {
		created = obs_scene_create(sceneTitle.constData());
		target = created;
	}
	obs_video_info ovi = {};
	if (!target || !obs_get_video_info(&ovi)) {
		return false;
	}
	const float scaleX = static_cast<float>(ovi.base_width) / 1920.0f;
	const float scaleY = static_cast<float>(ovi.base_height) / 1080.0f;

	removeOld(target);

	/* Background, at the very bottom. */
	const QByteArray backName = name("Stage.Background");
	if (!itemNamed(target, backName)) {
		OBSSourceAutoRelease source = obs_get_source_by_name(backName.constData());
		if (!source) {
			OBSDataAutoRelease settings = obs_data_create();
			obs_data_set_int(settings, "color", 0xFF100C0B); /* ABGR: #0b0c10 */
			obs_data_set_int(settings, "width", ovi.base_width);
			obs_data_set_int(settings, "height", ovi.base_height);
			source = obs_source_create("color_source", backName.constData(), settings, nullptr);
		}
		if (source) {
			if (obs_sceneitem_t *item = obs_scene_add(target, source)) {
				obs_sceneitem_set_order(item, OBS_ORDER_MOVE_BOTTOM);
			}
		}
	}

	/* The background follows the theme. */
	{
		OBSSourceAutoRelease background = obs_get_source_by_name(backName.constData());
		if (background) {
			OBSDataAutoRelease settings = obs_source_get_settings(background);
			const bool light = currentElements().value("theme").toString() == QLatin1String("light");
			obs_data_set_int(settings, "color", light ? 0xFFF4F0EE : 0xFF100C0B);
			obs_source_update(background, settings);
		}
	}

	/* The program, in the hole of the "Programme" panel: placed again at each call, as the layout can change. */
	const QByteArray mirrorSource = name("Stage.Program");
	obs_sceneitem_t *mirrorItem = itemNamed(target, mirrorSource);
	if (!mirrorItem) {
		OBSSourceAutoRelease source = obs_get_source_by_name(mirrorSource.constData());
		if (!source) {
			source = obs_source_create("nera_program_mirror", mirrorSource.constData(), nullptr, nullptr);
		}
		if (source) {
			mirrorItem = obs_scene_add(target, source);
		}
	}
	if (mirrorItem) {
		const Rect card = computeLayout(currentElements(), true).value(QStringLiteral("program"));
		vec2 position, bounds;
		vec2_set(&position, static_cast<float>(card.x + 24.0) * scaleX, static_cast<float>(card.y + 24.0) * scaleY);
		vec2_set(&bounds, static_cast<float>(card.w - 48.0) * scaleX, static_cast<float>(card.h - 48.0) * scaleY);
		obs_sceneitem_set_pos(mirrorItem, &position);
		obs_sceneitem_set_bounds_type(mirrorItem, OBS_BOUNDS_SCALE_INNER);
		obs_sceneitem_set_bounds(mirrorItem, &bounds);
		obs_sceneitem_set_visible(mirrorItem, card.show);
	}

	/* The panels, on top. */
	const QByteArray displayName = name("Stage.Display");
	if (!itemNamed(target, displayName)) {
		OBSSourceAutoRelease source = obs_get_source_by_name(displayName.constData());
		if (!source) {
			char *page = obs_module_file("web/nera-stage.html");
			if (page) {
				OBSDataAutoRelease settings = obs_data_create();
				obs_data_set_bool(settings, "is_local_file", true);
				obs_data_set_string(settings, "local_file", page);
				obs_data_set_int(settings, "width", ovi.base_width);
				obs_data_set_int(settings, "height", ovi.base_height);
				bfree(page);
				source = obs_source_create("browser_source", displayName.constData(), settings, nullptr);
			}
		}
		if (source) {
			if (obs_sceneitem_t *item = obs_scene_add(target, source)) {
				obs_sceneitem_set_order(item, OBS_ORDER_MOVE_TOP);
			}
		}
	}
	return true;
}

void setClock(const QString &text)
{
	if (text == clockText) {
		return;
	}
	clockText = text;
	pushState();
}

void setTimer(const QString &text)
{
	if (text == timerText) {
		return;
	}
	timerText = text;
	pushState();
}

void setMessage(const QString &text)
{
	if (text == messageText) {
		return;
	}
	messageText = text;
	pushState();
}

void setNotes(const QString &text)
{
	if (text == notesText) {
		return;
	}
	notesText = text;
	pushState();
}

void setService(const QString &text)
{
	if (text == serviceText) {
		return;
	}
	serviceText = text;
	pushState();
}

void setPlan(const QJsonArray &items, int row)
{
	if (items == planItems && row == planRow) {
		return;
	}
	planItems = items;
	planRow = row;
	pushState();
}

void setTimerTotal(int seconds)
{
	if (seconds == timerTotal) {
		return;
	}
	timerTotal = seconds;
	pushState();
}

QJsonObject state()
{
	QJsonObject out = {{"clock", clockText}, {"timer", timerText}, {"message", messageText}};
	const QJsonObject extra = layoutState();
	for (auto it = extra.begin(); it != extra.end(); ++it) {
		out.insert(it.key(), it.value());
	}
	return out;
}

QJsonObject elements()
{
	return currentElements();
}

void setElements(const QJsonObject &chosen)
{
	QJsonObject options = neraReadJson("options.json").object();
	options["stage"] = chosen;
	neraWriteJson("options.json", QJsonDocument(options));
	ensure();
	pushState();
}

/* The logo of the church, kept small so that it can travel inside the state of the page. */
void loadLogo()
{
	logoData.clear();
	const QString name = neraReadJson("options.json").object().value("stageLogo").toString();
	if (name.isEmpty()) {
		return;
	}
	QFile file(neraConfigPath(name.toUtf8().constData()));
	if (!file.open(QIODevice::ReadOnly) || file.size() > 400 * 1024) {
		return;
	}
	const QString type = name.endsWith(QLatin1String(".png")) ? QStringLiteral("png") : QStringLiteral("jpeg");
	logoData = QStringLiteral("data:image/%1;base64,").arg(type) + QString::fromLatin1(file.readAll().toBase64());
}

void showOptions(QWidget *parent)
{
	QDialog dialog(parent);
	dialog.setWindowTitle(neraText("Stage.Options"));
	auto *layout = new QVBoxLayout(&dialog);
	auto *intro = new QLabel(neraText("Stage.OptionsIntro"));
	intro->setWordWrap(true);
	intro->setMinimumWidth(420);
	layout->addWidget(intro);
	const QJsonObject now = currentElements();

	auto *form = new QFormLayout();
	const auto makeBox = [&](const char *key, std::initializer_list<std::pair<const char *, const char *>> values) {
		auto *box = new QComboBox();
		for (const auto &value : values) {
			box->addItem(neraText(value.second), QLatin1String(value.first));
		}
		box->setCurrentIndex(std::max(0, box->findData(now.value(QLatin1String(key)).toString())));
		return box;
	};
	auto *design = makeBox("design", {{"classic", "Stage.DesignClassic"}, {"preacher", "Stage.DesignPreacher"},
					  {"giant", "Stage.DesignGiant"},     {"control", "Stage.DesignControl"}});
	auto *theme = makeBox("theme", {{"dark", "Stage.ThemeDark"}, {"light", "Stage.ThemeLight"}});
	auto *size = makeBox("size", {{"small", "Stage.SizeSmall"}, {"medium", "Stage.SizeMedium"}, {"large", "Stage.SizeLarge"}});
	auto *side = makeBox("side", {{"left", "Stage.SideLeft"}, {"right", "Stage.SideRight"}});
	form->addRow(neraText("Stage.Design"), design);
	form->addRow(neraText("Stage.Theme"), theme);
	form->addRow(neraText("Stage.Size"), size);
	form->addRow(neraText("Stage.Side"), side);
	layout->addLayout(form);

	layout->addWidget(new QLabel(QStringLiteral("<b>") + neraText("Stage.Shown").toHtmlEscaped() + QStringLiteral("</b>")));
	struct Choice {
		const char *key;
		const char *text;
		QCheckBox *box;
	};
	QList<Choice> choices = {{"main", "Stage.ElMain", nullptr},       {"next", "Stage.ElNext", nullptr},
				 {"program", "Stage.ElProgram", nullptr}, {"clock", "Stage.ElClock", nullptr},
				 {"timer", "Stage.ElTimer", nullptr},     {"message", "Stage.ElMessage", nullptr},
				 {"notes", "Stage.ElNotes", nullptr},     {"plan", "Stage.ElPlan", nullptr},
				 {"service", "Stage.ElService", nullptr}, {"blink", "Stage.ElBlink", nullptr}};
	for (Choice &choice : choices) {
		choice.box = new QCheckBox(neraText(choice.text));
		choice.box->setChecked(now.value(QLatin1String(choice.key)).toBool(false));
		layout->addWidget(choice.box);
	}
	/* Choosing a design proposes the panels that suit it; each can still be changed. */
	QObject::connect(design, &QComboBox::currentIndexChanged, &dialog, [&choices, design](int) {
		const QString id = design->currentData().toString();
		const QStringList on = id == QLatin1String("preacher")
					       ? QStringList{"main", "next", "clock", "timer", "message", "notes", "service", "blink"}
				       : id == QLatin1String("giant") ? QStringList{"main", "clock", "timer", "blink"}
				       : id == QLatin1String("control")
					       ? QStringList{"main", "next", "program", "clock", "timer", "message", "plan", "blink"}
					       : QStringList{"main", "next", "program", "clock", "timer", "message", "blink"};
		for (const Choice &choice : choices) {
			choice.box->setChecked(on.contains(QLatin1String(choice.key)));
		}
	});

	auto *logoRow = new QHBoxLayout();
	auto *logoButton = new QPushButton(neraText("Stage.Logo"));
	auto *logoRemove = new QPushButton(neraText("Stage.LogoRemove"));
	logoRow->addWidget(logoButton);
	logoRow->addWidget(logoRemove);
	layout->addLayout(logoRow);
	QString logoName = neraReadJson("options.json").object().value("stageLogo").toString();
	QObject::connect(logoButton, &QPushButton::clicked, &dialog, [&]() {
		const QString path = QFileDialog::getOpenFileName(&dialog, neraText("Stage.Logo"), QString(),
								  QStringLiteral("Images (*.png *.jpg *.jpeg)"));
		if (path.isEmpty()) {
			return;
		}
		if (QFileInfo(path).size() > 400 * 1024) {
			QMessageBox::warning(&dialog, neraText("Stage.Logo"), neraText("Stage.LogoTooBig"));
			return;
		}
		logoName = path.endsWith(QLatin1String(".png"), Qt::CaseInsensitive) ? QStringLiteral("stage-logo.png")
										       : QStringLiteral("stage-logo.jpg");
		QFile::remove(neraConfigPath(logoName.toUtf8().constData()));
		QFile::copy(path, neraConfigPath(logoName.toUtf8().constData()));
	});
	QObject::connect(logoRemove, &QPushButton::clicked, &dialog, [&]() { logoName.clear(); });

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	layout->addWidget(buttons);
	QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	if (dialog.exec() != QDialog::Accepted) {
		return;
	}
	QJsonObject chosen;
	for (const Choice &choice : choices) {
		chosen[QLatin1String(choice.key)] = choice.box->isChecked();
	}
	chosen["design"] = design->currentData().toString();
	chosen["theme"] = theme->currentData().toString();
	chosen["size"] = size->currentData().toString();
	chosen["side"] = side->currentData().toString();
	QJsonObject options = neraReadJson("options.json").object();
	options["stageLogo"] = logoName;
	options["stage"] = chosen;
	neraWriteJson("options.json", QJsonDocument(options));
	loadLogo();
	ensure();
	pushState();
}

} // namespace StageScene
