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
		   {"animation", "fade"}};
	const QJsonObject saved = neraReadJson("screen-style.json").object();
	for (auto it = saved.begin(); it != saved.end(); ++it) {
		current.insert(it.key(), it.value());
	}

	auto *form = new QFormLayout(this);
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

	form->addRow(neraText("LT.Font"), font);
	form->addRow(neraText("LT.Size"), size);
	form->addRow(neraText("LT.Bold"), bold);
	form->addRow(neraText("LT.Align"), align);
	form->addRow(neraText("LT.Color"), color);
	form->addRow(neraText("Nera.Background"), background);
	form->addRow(neraText("Nera.BackColor"), backColor);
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
}

void StylePanel::set(const char *key, const QJsonValue &value)
{
	current.insert(key, value);
	neraWriteJson("screen-style.json", QJsonDocument(current));
	emit changed();
}
