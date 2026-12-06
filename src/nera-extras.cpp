#include "nera-extras.hpp"
#include "nera-common.hpp"

#include <QBoxLayout>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QFontComboBox>
#include <QFormLayout>
#include <QJsonArray>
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

StylePanel::StylePanel(QWidget *parent) : QWidget(parent)
{
	current = {{"font", "Helvetica"},    {"size", 100},         {"color", "#ffffff"}, {"bold", false},
		   {"align", "center"},      {"background", false}, {"backColor", "#000000"},
		   {"animation", "fade"},    {"italic", false},     {"upper", false},     {"spacing", 130},
		   {"valign", "middle"},     {"margin", 6},         {"shadow", "soft"},   {"outline", 0},
		   {"showRef", true},        {"refSize", 100},      {"refColor", "#d9d9d9"}};
	const QJsonObject saved = neraReadJson("screen-style.json").object();
	for (auto it = saved.begin(); it != saved.end(); ++it) {
		current.insert(it.key(), it.value());
	}

	auto *outer = new QVBoxLayout(this);
	outer->setContentsMargins(0, 0, 0, 0);
	auto *scroll = new QScrollArea();
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	auto *inner = new QWidget();
	scroll->setWidget(inner);
	outer->addWidget(scroll);
	auto *form = new QFormLayout(inner);
	auto *font = new QFontComboBox();
	font->setCurrentFont(QFont(current.value("font").toString()));
	font->setMinimumContentsLength(10);
	auto *size = new QSpinBox();
	size->setRange(40, 200);
	size->setSuffix(QStringLiteral(" %"));
	size->setValue(current.value("size").toInt());
	auto *bold = new QCheckBox();
	bold->setChecked(current.value("bold").toBool());
	auto *align = new QComboBox();
	align->addItem(neraText("LT.Left"), "left");
	align->addItem(neraText("LT.Center"), "center");
	align->addItem(neraText("LT.Right"), "right");
	align->setCurrentIndex(align->findData(current.value("align").toString()));
	auto *color = new QPushButton(current.value("color").toString());
	auto *background = new QCheckBox();
	background->setChecked(current.value("background").toBool());
	auto *backColor = new QPushButton(current.value("backColor").toString());
	auto *animation = new QComboBox();
	animation->addItem(neraText("Nera.AnimNone"), "none");
	animation->addItem(neraText("Nera.AnimFade"), "fade");
	animation->addItem(neraText("Nera.AnimRise"), "rise");
	animation->setCurrentIndex(animation->findData(current.value("animation").toString()));

	auto *italic = new QCheckBox();
	italic->setChecked(current.value("italic").toBool());
	auto *upper = new QCheckBox();
	upper->setChecked(current.value("upper").toBool());
	auto *spacing = new QSpinBox();
	spacing->setRange(90, 220);
	spacing->setSuffix(QStringLiteral(" %"));
	spacing->setValue(current.value("spacing").toInt());
	auto *valign = new QComboBox();
	valign->addItem(neraText("Nera.Top"), "top");
	valign->addItem(neraText("Nera.Middle"), "middle");
	valign->addItem(neraText("Nera.Bottom"), "bottom");
	valign->setCurrentIndex(valign->findData(current.value("valign").toString()));
	auto *margin = new QSpinBox();
	margin->setRange(0, 25);
	margin->setSuffix(QStringLiteral(" %"));
	margin->setValue(current.value("margin").toInt());
	auto *shadow = new QComboBox();
	shadow->addItem(neraText("Nera.AnimNone"), "none");
	shadow->addItem(neraText("Nera.Soft"), "soft");
	shadow->addItem(neraText("Nera.Strong"), "strong");
	shadow->setCurrentIndex(shadow->findData(current.value("shadow").toString()));
	auto *outline = new QSpinBox();
	outline->setRange(0, 12);
	outline->setSuffix(QStringLiteral(" px"));
	outline->setValue(current.value("outline").toInt());
	auto *showRef = new QCheckBox();
	showRef->setChecked(current.value("showRef").toBool());
	auto *refSize = new QSpinBox();
	refSize->setRange(40, 200);
	refSize->setSuffix(QStringLiteral(" %"));
	refSize->setValue(current.value("refSize").toInt());
	auto *refColor = new QPushButton(current.value("refColor").toString());

	form->addRow(neraText("LT.Font"), font);
	form->addRow(neraText("LT.Size"), size);
	form->addRow(neraText("LT.Bold"), bold);
	form->addRow(neraText("LT.Align"), align);
	form->addRow(neraText("LT.Color"), color);
	form->addRow(neraText("Nera.Background"), background);
	form->addRow(neraText("Nera.BackColor"), backColor);
	form->addRow(neraText("Nera.Italic"), italic);
	form->addRow(neraText("Nera.Upper"), upper);
	form->addRow(neraText("Nera.Spacing"), spacing);
	form->addRow(neraText("Nera.VAlign"), valign);
	form->addRow(neraText("Nera.Margin"), margin);
	form->addRow(neraText("Nera.Shadow"), shadow);
	form->addRow(neraText("Nera.Outline"), outline);
	form->addRow(neraText("Nera.ShowRef"), showRef);
	form->addRow(neraText("Nera.RefSize"), refSize);
	form->addRow(neraText("Nera.RefColor"), refColor);
	form->addRow(neraText("Nera.Animation"), animation);

	connect(font, &QFontComboBox::currentFontChanged, this,
		[this](const QFont &value) { set("font", value.family()); });
	connect(size, &QSpinBox::valueChanged, this, [this](int value) { set("size", value); });
	connect(bold, &QCheckBox::toggled, this, [this](bool value) { set("bold", value); });
	connect(background, &QCheckBox::toggled, this, [this](bool value) { set("background", value); });
	connect(align, &QComboBox::currentIndexChanged, this,
		[this, align]() { set("align", align->currentData().toString()); });
	connect(animation, &QComboBox::currentIndexChanged, this,
		[this, animation]() { set("animation", animation->currentData().toString()); });
	connect(italic, &QCheckBox::toggled, this, [this](bool value) { set("italic", value); });
	connect(upper, &QCheckBox::toggled, this, [this](bool value) { set("upper", value); });
	connect(showRef, &QCheckBox::toggled, this, [this](bool value) { set("showRef", value); });
	connect(spacing, &QSpinBox::valueChanged, this, [this](int value) { set("spacing", value); });
	connect(margin, &QSpinBox::valueChanged, this, [this](int value) { set("margin", value); });
	connect(outline, &QSpinBox::valueChanged, this, [this](int value) { set("outline", value); });
	connect(refSize, &QSpinBox::valueChanged, this, [this](int value) { set("refSize", value); });
	connect(valign, &QComboBox::currentIndexChanged, this,
		[this, valign]() { set("valign", valign->currentData().toString()); });
	connect(shadow, &QComboBox::currentIndexChanged, this,
		[this, shadow]() { set("shadow", shadow->currentData().toString()); });
	const auto pick = [this](QPushButton *target, const char *key) {
		connect(target, &QPushButton::clicked, this, [this, target, key]() {
			const QColor chosen = QColorDialog::getColor(QColor(current.value(key).toString()), this);
			if (chosen.isValid()) {
				target->setText(chosen.name());
				set(key, chosen.name());
			}
		});
	};
	pick(color, "color");
	pick(backColor, "backColor");
	pick(refColor, "refColor");
}

void StylePanel::set(const char *key, const QJsonValue &value)
{
	current.insert(key, value);
	neraWriteJson("screen-style.json", QJsonDocument(current));
	emit changed();
}
