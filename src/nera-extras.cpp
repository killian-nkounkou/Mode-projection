#include "nera-extras.hpp"
#include "nera-common.hpp"
#include "nera-services.hpp"
#include "stage-scene.hpp"

#include <QBoxLayout>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QButtonGroup>
#include <QFileInfo>
#include <QFile>
#include <QFontComboBox>
#include <QSignalBlocker>
#include <QPair>
#include <QGroupBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QJsonArray>
#include <QLabel>
#include <QDate>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QSpinBox>

SetList::SetList(QWidget *parent) : QWidget(parent)
{
	book = new ServiceBook();
	auto *layout = new QVBoxLayout(this);
	serviceLabel = new QLabel();
	serviceLabel->setWordWrap(true);
	auto *serviceRow = new QHBoxLayout();
	auto *newService = new QPushButton(neraText("Nera.ServiceNew"));
	auto *history = new QPushButton(neraText("Nera.ServiceHistory"));
	serviceRow->addWidget(newService);
	serviceRow->addWidget(history);
	layout->addWidget(serviceLabel);
	layout->addLayout(serviceRow);
	list = new QListWidget();
	list->setDragDropMode(QAbstractItemView::InternalMove);
	layout->addWidget(list, 1);

	auto *actions = new QHBoxLayout();
	auto *remove = new QPushButton(neraText("LT.Remove"));
	auto *clear = new QPushButton(neraText("Nera.EmptyList"));
	actions->addWidget(remove);
	actions->addStretch();
	actions->addWidget(clear);
	layout->addLayout(actions);

	for (const QJsonValue value : neraReadJson("setlist.json").array()) {
		append(value.toObject());
	}

	connect(list, &QListWidget::itemClicked, this,
		[this](QListWidgetItem *item) { emit chosen(item->data(Qt::UserRole).toJsonObject()); });
	connect(list->model(), &QAbstractItemModel::rowsMoved, this, [this]() { save(); });
	connect(remove, &QPushButton::clicked, this, [this]() {
		delete list->takeItem(list->currentRow());
		save();
	});
	connect(clear, &QPushButton::clicked, this, [this]() {
		list->clear();
		save();
	});
	connect(list, &QListWidget::currentRowChanged, this, [this]() { pushStage(); });
	connect(newService, &QPushButton::clicked, this, [this]() {
		QDate date = QDate::currentDate();
		QString name;
		if (!ServiceBook::askDate(this, neraText("Nera.ServiceNew"), date, name)) {
			return;
		}
		book->setPlan(plan());
		book->start(date, name, QJsonArray());
		loadPlan(QJsonArray());
	});
	connect(history, &QPushButton::clicked, this, [this]() {
		QJsonArray taken;
		QDate date;
		QString name;
		if (book->browse(this, taken, date, name)) {
			book->start(date, name, taken);
			loadPlan(taken);
		}
		showService();
	});
	showService();
}

QJsonArray SetList::plan() const
{
	QJsonArray entries;
	for (int i = 0; i < list->count(); i++) {
		entries.append(list->item(i)->data(Qt::UserRole).toJsonObject());
	}
	return entries;
}

void SetList::loadPlan(const QJsonArray &entries)
{
	list->clear();
	for (const QJsonValue value : entries) {
		append(value.toObject());
	}
	save();
}

/* The stage display shows the service, its notes and the list. */
void SetList::pushStage() const
{
	QJsonArray labels;
	for (int i = 0; i < list->count(); i++) {
		labels.append(list->item(i)->text().section(QLatin1Char('\n'), 0, 0).left(80));
	}
	StageScene::setPlan(labels, list->currentRow());
}

void SetList::showService()
{
	const QString text = book->currentLabel();
	StageScene::setService(book->hasCurrent() ? text : QString());
	StageScene::setNotes(book->notes(book->currentId_()));
	pushStage();
	serviceLabel->setText(text.isEmpty() ? neraText("Nera.ServiceNone") : neraText("Nera.ServiceCurrent") + QLatin1Char(' ') + text);
}

QJsonObject SetList::notesState()
{
	const QString today = book->ensureToday(plan());
	showService();
	return {{"current", today}, {"services", book->summaries()}};
}

void SetList::saveNotes(const QString &id, const QString &text)
{
	QString target = id;
	if (target.isEmpty()) {
		target = book->ensureToday(plan());
	}
	book->setNotes(target, text);
	showService();
}

void SetList::logPlayed(const QString &title)
{
	book->logPlayed(title, plan());
	showService();
}

void SetList::append(const QJsonObject &entry)
{
	auto *item = new QListWidgetItem(entry.value("title").toString(), list);
	item->setData(Qt::UserRole, entry);
}

void SetList::add(const QJsonObject &entry)
{
	append(entry);
	save();
}

void SetList::save() const
{
	pushStage();
	neraWriteJson("setlist.json", QJsonDocument(plan()));
	/* The plan of a service that is over is a record: it does not change any more. */
	if (book->hasCurrent() &&
	    QDate::fromString(book->current().value("date").toString(), Qt::ISODate) >= QDate::currentDate()) {
		book->setPlan(plan());
	}
}

namespace {

QJsonObject defaultStyle(bool live)
{
	QJsonObject style = {{"font", "Helvetica"},      {"size", 100},           {"color", "#f4f2ee"},   {"bold", true},
		{"italic", false},          {"upper", false},        {"align", "center"},    {"spacing", 130},
		{"valign", "middle"},       {"margin", 6},           {"shadow", "soft"},     {"outline", 0},
		{"animation", "fade"},      {"animSpeed", "normal"},      {"textBack", false},     {"textBackColor", "#000000"},
		{"textBackOpacity", 55},    {"textRadius", 12},      {"showRef", true},      {"refSize", 100},
		{"refColor", "#d9d9d9"},    {"refBold", true},       {"refPos", "below"},    {"refBack", false},
		{"refBackColor", "#e9e4d8"}, {"refBackOpacity", 92}, {"refRadius", 50},      {"backType", "color"},
		{"backColor", "#000000"},   {"backColor2", "#1c2a4a"}, {"backImage", ""},    {"backVideo", ""},
		{"backDim", 40}};
	if (live) {
		/* A lower third: small text at the bottom left, on a band, a label for the reference. */
		style.insert("size", 70);
		style.insert("align", "left");
		style.insert("valign", "bottom");
		style.insert("margin", 4);
		style.insert("backType", "none");
		style.insert("textBack", true);
		style.insert("textBackOpacity", 62);
		style.insert("refBack", true);
		style.insert("refColor", "#2a2a2a");
		style.insert("refPos", "above");
	}
	return style;
}

/* Ready-made looks: one click, nothing to understand. */
struct Theme {
	const char *key;
	QJsonObject values;
};

QList<Theme> themes()
{
	return {
		{"Nera.ThemeClassic", {}},
		{"Nera.ThemeNight",
		 {{"backType", "color"}, {"backColor", "#0e1a2b"}, {"color", "#f2efe6"}, {"font", "Georgia"},
		  {"bold", false}, {"shadow", "none"}, {"refColor", "#b8a981"}}},
		{"Nera.ThemeWarm",
		 {{"backType", "color"}, {"backColor", "#f4efe3"}, {"color", "#2b2118"}, {"font", "Georgia"},
		  {"bold", false}, {"shadow", "none"}, {"refColor", "#8a6d3b"}}},
		{"Nera.ThemeLight",
		 {{"backType", "color"}, {"backColor", "#ffffff"}, {"color", "#1b1b1b"}, {"bold", false},
		  {"shadow", "none"}, {"refColor", "#777777"}}},
		{"Nera.ThemeMinimal",
		 {{"backType", "color"}, {"backColor", "#20242b"}, {"color", "#e9e9e6"}, {"bold", false},
		  {"shadow", "none"}, {"refColor", "#9aa3b2"}}},
		{"Nera.ThemeVideo",
		 {{"backType", "none"}, {"textBack", true}, {"textBackColor", "#000000"}, {"textBackOpacity", 60},
		  {"shadow", "strong"}, {"refBack", true}, {"refBackColor", "#000000"}, {"refBackOpacity", 60},
		  {"refColor", "#ffffff"}}},
	};
}

} // namespace

QString StylePanel::fileName(bool band, bool song)
{
	return QStringLiteral("%1%2.json").arg(band ? "live-style" : "screen-style", song ? "-song" : "");
}

/* The style kept for one look; songs start from the Bible's until they get their own. */
QJsonObject StylePanel::read(bool band, bool song)
{
	bool &done = cached[band][song];
	QJsonObject &style = cache[band][song];
	if (done) {
		return style;
	}
	const QString name = fileName(band, song);
	const bool own = QFileInfo::exists(neraConfigPath(name.toUtf8().constData()));
	if (song && !own) {
		return read(band, false); /* not cached: follows the Bible */
	}
	style = defaultStyle(band);
	const QJsonObject saved = neraReadJson(name.toUtf8().constData()).object();
	for (auto it = saved.begin(); it != saved.end(); ++it) {
		style.insert(it.key(), it.value());
	}
	/* Before the themes: "background" was a simple tick box. */
	if (saved.contains("background") && !saved.contains("backType")) {
		style.insert("backType", saved.value("background").toBool() ? "color" : "none");
	}
	done = true;
	return style;
}

QJsonObject StylePanel::styleFor(bool band, bool song)
{
	return read(band, song);
}

void StylePanel::load()
{
	current = read(live, songEdit);
	if (ownBox) {
		const bool own = QFileInfo::exists(neraConfigPath(fileName(live, true).toUtf8().constData()));
		ownBox->setVisible(songEdit);
		{
			const QSignalBlocker block(ownBox);
			ownBox->setChecked(own);
		}
		/* Songs without a style of their own follow the Bible: nothing to set here. */
		bodyWidget->setEnabled(!songEdit || own);
		hint->setText(neraText(!songEdit ? (live ? "Nera.EditBibleBand" : "Nera.EditBibleScreen")
				       : !own     ? "Nera.EditSongsFollow"
				       : live     ? "Nera.EditSongsBand"
						  : "Nera.EditSongsScreen"));
	}
}

/* The panel follows the mode of OBS, by default. */
void StylePanel::setMode(bool projection)
{
	if (live == !projection) {
		return;
	}
	live = !projection;
	{
		const QSignalBlocker blockScreen(btnScreen);
		const QSignalBlocker blockBand(btnBand);
		btnScreen->setChecked(!live);
		btnBand->setChecked(live);
	}
	load();
	for (const auto &refresh : refreshers) {
		refresh();
	}
	emit changed();
}

StylePanel::StylePanel(QWidget *parent) : QWidget(parent)
{
	load();

	auto *outer = new QVBoxLayout(this);
	outer->setContentsMargins(0, 0, 0, 0);
	auto *scroll = new QScrollArea();
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	auto *inner = new QWidget();
	scroll->setWidget(inner);
	outer->addWidget(scroll);
	auto *column = new QVBoxLayout(inner);
	{
		/* Two clear choices: what is being set (Bible or songs) and where (full screen or lower third). */
		auto *box = new QGroupBox(neraText("Nera.StyleFor"));
		auto *choose = new QVBoxLayout(box);
		const auto pair = [&](const char *first, const char *second, QPushButton *&left, QPushButton *&right) {
			auto *row = new QHBoxLayout();
			left = new QPushButton(neraText(first));
			right = new QPushButton(neraText(second));
			auto *group = new QButtonGroup(box);
			for (QPushButton *button : {left, right}) {
				button->setCheckable(true);
				group->addButton(button);
				row->addWidget(button, 1);
			}
			left->setChecked(true);
			choose->addLayout(row);
		};
		choose->addWidget(new QLabel(neraText("Nera.StyleKind")));
		pair("Nera.KindBible", "Nera.KindSongs", btnBible, btnSongs);
		choose->addWidget(new QLabel(neraText("Nera.StyleTarget")));
		pair("Nera.TargetScreen", "Nera.TargetBand", btnScreen, btnBand);
		ownBox = new QCheckBox(neraText("Nera.OwnSongStyle"));
		ownBox->hide();
		choose->addWidget(ownBox);
		hint = new QLabel();
		hint->setWordWrap(true);
		choose->addWidget(hint);
		column->addWidget(box);
		auto *body = new QWidget();
		column->addWidget(body);
		column = new QVBoxLayout(body);
		column->setContentsMargins(0, 0, 0, 0);
		bodyWidget = body;

		const auto reload = [this]() {
			live = btnBand->isChecked();
			songEdit = btnSongs->isChecked();
			load();
			for (const auto &refresh : refreshers) {
				refresh();
			}
		};
		connect(btnScreen, &QPushButton::clicked, this, reload);
		connect(btnBand, &QPushButton::clicked, this, reload);
		connect(btnBible, &QPushButton::clicked, this, reload);
		connect(btnSongs, &QPushButton::clicked, this, reload);
		connect(ownBox, &QCheckBox::clicked, this, [this, reload](bool own) {
			const QByteArray name = fileName(live, true).toUtf8();
			if (own) {
				/* Starts as a copy of the Bible's style. */
				const QJsonObject copy = read(live, false);
				neraWriteJson(name.constData(), QJsonDocument(copy));
			} else {
				QFile::remove(neraConfigPath(name.constData()));
			}
			cached[live][true] = false;
			reload();
			emit changed();
		});
	}

	/* One small helper per kind of control; each one registers how to refresh itself. */
	QFormLayout *form = nullptr;
	const auto section = [&](const char *key) {
		auto *box = new QGroupBox(neraText(key));
		form = new QFormLayout(box);
		column->addWidget(box);
	};
	const auto check = [&](const char *label, const char *key) {
		auto *box = new QCheckBox();
		form->addRow(neraText(label), box);
		connect(box, &QCheckBox::toggled, this, [this, key](bool value) { set(key, value); });
		refreshers.append([this, box, key]() {
			const QSignalBlocker block(box);
			box->setChecked(current.value(key).toBool());
		});
	};
	const auto spin = [&](const char *label, const char *key, int low, int high, const char *suffix) {
		auto *box = new QSpinBox();
		box->setRange(low, high);
		box->setSuffix(QString::fromUtf8(suffix));
		form->addRow(neraText(label), box);
		connect(box, &QSpinBox::valueChanged, this, [this, key](int value) { set(key, value); });
		refreshers.append([this, box, key]() {
			const QSignalBlocker block(box);
			box->setValue(current.value(key).toInt());
		});
	};
	const auto choice = [&](const char *label, const char *key, QList<QPair<const char *, const char *>> items) {
		auto *box = new QComboBox();
		for (const auto &item : items) {
			box->addItem(neraText(item.first), item.second);
		}
		form->addRow(neraText(label), box);
		connect(box, &QComboBox::currentIndexChanged, this,
			[this, box, key]() { set(key, box->currentData().toString()); });
		refreshers.append([this, box, key]() {
			const QSignalBlocker block(box);
			box->setCurrentIndex(qMax(0, box->findData(current.value(key).toString())));
		});
	};
	const auto color = [&](const char *label, const char *key) {
		auto *button = new QPushButton();
		form->addRow(neraText(label), button);
		connect(button, &QPushButton::clicked, this, [this, button, key]() {
			const QColor chosen = QColorDialog::getColor(QColor(current.value(key).toString()), this);
			if (chosen.isValid()) {
				set(key, chosen.name());
			}
			Q_UNUSED(button);
		});
		/* The button shows the colour itself. */
		refreshers.append([this, button, key]() {
			const QString value = current.value(key).toString();
			button->setText(value);
			const QColor c(value);
			button->setStyleSheet(QStringLiteral("background:%1;color:%2;")
						      .arg(value, c.lightness() > 140 ? "#000" : "#fff"));
		});
	};

	/* Themes */
	{
		auto *box = new QGroupBox(neraText("Nera.Themes"));
		auto *themeLayout = new QHBoxLayout(box);
		auto *themeBox = new QComboBox();
		themeBox->addItem(neraText("Nera.ThemeChoose"));
		for (const Theme &theme : themes()) {
			themeBox->addItem(neraText(theme.key));
		}
		themeLayout->addWidget(themeBox, 1);
		column->addWidget(box);
		connect(themeBox, &QComboBox::activated, this, [this, themeBox](int index) {
			if (index > 0) {
				applyTheme(themes().at(index - 1).values);
				themeBox->setCurrentIndex(0);
			}
		});
	}

	section("Nera.SecText");
	{
		auto *font = new QFontComboBox();
		font->setMinimumContentsLength(10);
		form->addRow(neraText("LT.Font"), font);
		connect(font, &QFontComboBox::currentFontChanged, this,
			[this](const QFont &value) { set("font", value.family()); });
		refreshers.append([this, font]() {
			const QSignalBlocker block(font);
			font->setCurrentFont(QFont(current.value("font").toString()));
		});
	}
	spin("LT.Size", "size", 40, 200, " %");
	color("LT.Color", "color");
	check("LT.Bold", "bold");
	check("Nera.Italic", "italic");
	check("Nera.Upper", "upper");
	choice("LT.Align", "align", {{"LT.Left", "left"}, {"LT.Center", "center"}, {"LT.Right", "right"}});
	spin("Nera.Spacing", "spacing", 90, 220, " %");
	choice("Nera.VAlign", "valign", {{"Nera.Top", "top"}, {"Nera.Middle", "middle"}, {"Nera.Bottom", "bottom"}});
	spin("Nera.Margin", "margin", 0, 25, " %");
	choice("Nera.Shadow", "shadow", {{"Nera.AnimNone", "none"}, {"Nera.Soft", "soft"}, {"Nera.Strong", "strong"}});
	spin("Nera.Outline", "outline", 0, 12, " px");
	check("Nera.TextBack", "textBack");
	color("Nera.TextBackColor", "textBackColor");
	spin("Nera.Opacity", "textBackOpacity", 0, 100, " %");
	spin("Nera.Rounded", "textRadius", 0, 50, "");

	section("Nera.SecRef");
	check("Nera.ShowRef", "showRef");
	spin("Nera.RefSize", "refSize", 40, 220, " %");
	color("Nera.RefColor", "refColor");
	check("LT.Bold", "refBold");
	choice("Nera.RefPos", "refPos", {{"Nera.Below", "below"}, {"Nera.Above", "above"}});
	check("Nera.RefBack", "refBack");
	color("Nera.RefBackColor", "refBackColor");
	spin("Nera.Opacity", "refBackOpacity", 0, 100, " %");
	spin("Nera.Rounded", "refRadius", 0, 50, "");

	section("Nera.SecBack");
	choice("Nera.BackType", "backType",
	       {{"Nera.BackNone", "none"}, {"Nera.BackColorOnly", "color"}, {"Nera.BackGradient", "gradient"},
		{"Nera.BackImage", "image"}, {"Nera.BackVideo", "video"}});
	color("Nera.BackColor", "backColor");
	color("Nera.BackColor2", "backColor2");
	{
		auto *pick = new QPushButton(neraText("Nera.ChooseImage"));
		form->addRow(neraText("Nera.BackImage"), pick);
		connect(pick, &QPushButton::clicked, this, [this]() {
			const QString file = QFileDialog::getOpenFileName(this, neraText("Nera.ChooseImage"), QString(),
									  QStringLiteral("Images (*.png *.jpg *.jpeg *.webp *.gif)"));
			if (!file.isEmpty()) {
				current.insert("backImage", file);
				set("backType", "image");
			}
		});
	}
	{
		auto *pick = new QPushButton(neraText("Nera.ChooseVideo"));
		form->addRow(neraText("Nera.BackVideo"), pick);
		connect(pick, &QPushButton::clicked, this, [this]() {
			const QString file = QFileDialog::getOpenFileName(this, neraText("Nera.ChooseVideo"), QString(),
									  QStringLiteral("Videos (*.mp4 *.webm *.mov *.m4v)"));
			if (!file.isEmpty()) {
				current.insert("backVideo", file);
				set("backType", "video");
			}
		});
	}
	spin("Nera.Dim", "backDim", 0, 90, " %");
	choice("Nera.Animation", "animation",
	       {{"Nera.AnimNone", "none"},
		{"Nera.AnimFade", "fade"},
		{"Nera.AnimSlide", "slide"},
		{"Nera.AnimZoom", "zoom"},
		{"Nera.AnimWipe", "wipe"}});
	choice("Nera.AnimSpeed", "animSpeed",
	       {{"Nera.SpeedFast", "fast"}, {"Nera.SpeedNormal", "normal"}, {"Nera.SpeedSlow", "slow"}});
	column->addStretch();

	load();
	for (const auto &refresh : refreshers) {
		refresh();
	}
}

/* A theme only changes what it names; the rest goes back to the defaults. */
void StylePanel::applyTheme(const QJsonObject &theme)
{
	const QJsonObject keep = {{"font", current.value("font")},   {"size", current.value("size")}, {"backVideo", current.value("backVideo")},
				  {"align", current.value("align")}, {"valign", current.value("valign")},
				  {"margin", current.value("margin")}, {"backImage", current.value("backImage")}};
	current = defaultStyle(live);
	for (auto it = keep.begin(); it != keep.end(); ++it) {
		current.insert(it.key(), it.value());
	}
	for (auto it = theme.begin(); it != theme.end(); ++it) {
		current.insert(it.key(), it.value());
	}
	/* A lower third has no screen background: the colours go behind the text instead. */
	if (live && theme.value("backType").toString() != QStringLiteral("none") && theme.contains("backType")) {
		current.insert("textBack", true);
		current.insert("textBackColor", theme.value("backColor"));
		current.insert("textBackOpacity", 88);
	}
	set("theme", true);
}

void StylePanel::set(const char *key, const QJsonValue &value)
{
	current.insert(key, value);
	for (const auto &refresh : refreshers) {
		refresh();
	}
	neraWriteJson(fileName(live, songEdit).toUtf8().constData(), QJsonDocument(current));
	cache[live][songEdit] = current;
	cached[live][songEdit] = true;
	emit changed();
}
