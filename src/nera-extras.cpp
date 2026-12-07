#include "nera-extras.hpp"
#include "nera-common.hpp"

#include <QBoxLayout>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QFontComboBox>
#include <QSignalBlocker>
#include <QPair>
#include <QGroupBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QJsonArray>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QSpinBox>

SetList::SetList(QWidget *parent) : QWidget(parent)
{
	auto *layout = new QVBoxLayout(this);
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
	QJsonArray entries;
	for (int i = 0; i < list->count(); i++) {
		entries.append(list->item(i)->data(Qt::UserRole).toJsonObject());
	}
	neraWriteJson("setlist.json", QJsonDocument(entries));
}

namespace {

QJsonObject defaultStyle(bool live)
{
	QJsonObject style = {{"font", "Helvetica"},      {"size", 100},           {"color", "#ffffff"},   {"bold", true},
		{"italic", false},          {"upper", false},        {"align", "center"},    {"spacing", 130},
		{"valign", "middle"},       {"margin", 6},           {"shadow", "soft"},     {"outline", 0},
		{"animation", "fade"},      {"textBack", false},     {"textBackColor", "#000000"},
		{"textBackOpacity", 55},    {"textRadius", 12},      {"showRef", true},      {"refSize", 100},
		{"refColor", "#d9d9d9"},    {"refBold", true},       {"refPos", "below"},    {"refBack", false},
		{"refBackColor", "#c8a24a"}, {"refBackOpacity", 100}, {"refRadius", 50},      {"backType", "color"},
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
		style.insert("textBackOpacity", 70);
		style.insert("refBack", true);
		style.insert("refColor", "#1a1a1a");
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
		 {{"backType", "gradient"}, {"backColor", "#0b1d3a"}, {"backColor2", "#24508f"}, {"font", "Georgia"},
		  {"bold", false}, {"refBack", true}, {"refBackColor", "#d4af37"}, {"refColor", "#1a1a1a"},
		  {"shadow", "soft"}}},
		{"Nera.ThemeWarm",
		 {{"backType", "gradient"}, {"backColor", "#3b1f1a"}, {"backColor2", "#8a4a30"}, {"font", "Georgia"},
		  {"color", "#fff6e8"}, {"bold", false}, {"refBack", true}, {"refBackColor", "#f2c46d"},
		  {"refColor", "#3b1f1a"}}},
		{"Nera.ThemeLight",
		 {{"backType", "color"}, {"backColor", "#f7f4ee"}, {"color", "#222222"}, {"shadow", "none"},
		  {"refBack", true}, {"refBackColor", "#2f4f7f"}, {"refColor", "#ffffff"}}},
		{"Nera.ThemeForest",
		 {{"backType", "gradient"}, {"backColor", "#0f2a1d"}, {"backColor2", "#2f6b4a"}, {"font", "Georgia"},
		  {"bold", false}, {"refBack", true}, {"refBackColor", "#e8d9a8"}, {"refColor", "#143323"}}},
		{"Nera.ThemeRed",
		 {{"backType", "gradient"}, {"backColor", "#2a0a0f"}, {"backColor2", "#8c1d2c"}, {"refBack", true},
		  {"refBackColor", "#ffffff"}, {"refColor", "#8c1d2c"}}},
		{"Nera.ThemeSun",
		 {{"backType", "gradient"}, {"backColor", "#f6d365"}, {"backColor2", "#fda085"}, {"color", "#3a2310"},
		  {"shadow", "none"}, {"refBack", true}, {"refBackColor", "#3a2310"}, {"refColor", "#ffffff"}}},
		{"Nera.ThemeSea",
		 {{"backType", "gradient"}, {"backColor", "#0b3d4f"}, {"backColor2", "#1f8a9e"}, {"refBack", true},
		  {"refBackColor", "#ffffff"}, {"refColor", "#0b3d4f"}, {"refPos", "above"}}},
		{"Nera.ThemeMinimal",
		 {{"backType", "color"}, {"backColor", "#ffffff"}, {"color", "#111111"}, {"shadow", "none"},
		  {"bold", false}, {"refColor", "#777777"}}},
		{"Nera.ThemeVideo",
		 {{"backType", "none"}, {"textBack", true}, {"textBackColor", "#000000"}, {"textBackOpacity", 60},
		  {"shadow", "strong"}, {"refBack", true}, {"refBackColor", "#000000"}, {"refBackOpacity", 60},
		  {"refColor", "#ffffff"}}},
	};
}

} // namespace

/* Reads the style of the current mode, the defaults filling what was never set. */
void StylePanel::load()
{
	current = defaultStyle(live);
	const QJsonObject saved = neraReadJson(fileName().toUtf8().constData()).object();
	for (auto it = saved.begin(); it != saved.end(); ++it) {
		current.insert(it.key(), it.value());
	}
	/* Before the themes: "background" was a simple tick box. */
	if (saved.contains("background") && !saved.contains("backType")) {
		current.insert("backType", saved.value("background").toBool() ? "color" : "none");
	}
}

void StylePanel::setMode(bool projection)
{
	if (live == !projection) {
		return;
	}
	live = !projection;
	load();
	modeLabel->setText(neraText(live ? "Nera.StyleLive" : "Nera.StyleScreen"));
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
	modeLabel = new QLabel(neraText(live ? "Nera.StyleLive" : "Nera.StyleScreen"));
	modeLabel->setWordWrap(true);
	column->addWidget(modeLabel);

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
	       {{"Nera.AnimNone", "none"}, {"Nera.AnimFade", "fade"}, {"Nera.AnimRise", "rise"}});
	column->addStretch();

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
	neraWriteJson(fileName().toUtf8().constData(), QJsonDocument(current));
	emit changed();
}
