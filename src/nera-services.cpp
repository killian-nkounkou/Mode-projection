#include "nera-services.hpp"
#include "nera-common.hpp"

#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTextEdit>
#include <QTime>
#include <QUuid>
#include <QVBoxLayout>

ServiceBook::ServiceBook()
{
	const QJsonObject root = neraReadJson("services.json").object();
	services = root.value("services").toArray();
	currentId = root.value("current").toString();
	if (indexOf(currentId) < 0) {
		currentId.clear();
	}
}

void ServiceBook::save() const
{
	neraWriteJson("services.json", QJsonDocument(QJsonObject{{"current", currentId}, {"services", services}}));
}

int ServiceBook::indexOf(const QString &id) const
{
	for (int i = 0; i < services.size(); ++i) {
		if (services.at(i).toObject().value("id").toString() == id) {
			return i;
		}
	}
	return -1;
}

QString ServiceBook::label(const QJsonObject &service)
{
	const QDate date = QDate::fromString(service.value("date").toString(), Qt::ISODate);
	QString text = QLocale().toString(date, QLocale::ShortFormat);
	const QString name = service.value("name").toString();
	if (!name.isEmpty()) {
		text += QStringLiteral(" - ") + name;
	}
	return text;
}

QDate ServiceBook::lastPlayed(const QString &title)
{
	QDate last;
	for (const QJsonValue value : neraReadJson("services.json").object().value("services").toArray()) {
		const QJsonObject service = value.toObject();
		const QDate date = QDate::fromString(service.value("date").toString(), Qt::ISODate);
		if (last.isValid() && date <= last) {
			continue;
		}
		for (const QJsonValue played : service.value("played").toArray()) {
			if (played.toObject().value("title").toString() == title) {
				last = date;
				break;
			}
		}
	}
	return last;
}

QString ServiceBook::notes(const QString &id) const
{
	const int i = indexOf(id);
	return i < 0 ? QString() : services.at(i).toObject().value("notes").toString();
}

void ServiceBook::setNotes(const QString &id, const QString &text)
{
	const int i = indexOf(id);
	if (i < 0) {
		return;
	}
	QJsonObject service = services.at(i).toObject();
	service["notes"] = text.left(20000);
	services[i] = service;
	save();
}

QJsonArray ServiceBook::summaries() const
{
	QList<QJsonObject> all;
	for (const QJsonValue value : services) {
		all.append(value.toObject());
	}
	std::sort(all.begin(), all.end(), [](const QJsonObject &a, const QJsonObject &b) {
		return a.value("date").toString() > b.value("date").toString();
	});
	QJsonArray out;
	for (const QJsonObject &service : all) {
		out.append(QJsonObject{{"id", service.value("id")},
				       {"label", label(service)},
				       {"date", service.value("date")},
				       {"notes", service.value("notes")}});
	}
	return out;
}

/* The service of today: the running one if it is today's, otherwise a new one. */
QString ServiceBook::ensureToday(const QJsonArray &plan)
{
	if (hasCurrent() && QDate::fromString(current().value("date").toString(), Qt::ISODate) == QDate::currentDate()) {
		return currentId;
	}
	for (const QJsonValue value : services) {
		const QJsonObject service = value.toObject();
		if (QDate::fromString(service.value("date").toString(), Qt::ISODate) == QDate::currentDate()) {
			return service.value("id").toString();
		}
	}
	start(QDate::currentDate(), QString(), plan);
	return currentId;
}

QJsonObject ServiceBook::current() const
{
	const int i = indexOf(currentId);
	return i < 0 ? QJsonObject() : services.at(i).toObject();
}

QString ServiceBook::currentLabel() const
{
	return hasCurrent() ? label(current()) : QString();
}

void ServiceBook::start(const QDate &date, const QString &name, const QJsonArray &plan)
{
	const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	services.append(QJsonObject{{"id", id},
				    {"date", date.toString(Qt::ISODate)},
				    {"name", name},
				    {"plan", plan},
				    {"played", QJsonArray()}});
	currentId = id;
	save();
}

void ServiceBook::setPlan(const QJsonArray &plan)
{
	const int i = indexOf(currentId);
	if (i < 0) {
		return;
	}
	QJsonObject service = services.at(i).toObject();
	service["plan"] = plan;
	services[i] = service;
	save();
}

void ServiceBook::logPlayed(const QString &title, const QJsonArray &plan)
{
	if (title.isEmpty()) {
		return;
	}
	const QDate today = QDate::currentDate();
	if (hasCurrent()) {
		const QDate date = QDate::fromString(current().value("date").toString(), Qt::ISODate);
		if (date > today) {
			return; /* prepared for later: a rehearsal does not count */
		}
		if (date < today) {
			currentId.clear();
		}
	}
	if (!hasCurrent()) {
		start(today, QString(), plan);
	}
	const int i = indexOf(currentId);
	QJsonObject service = services.at(i).toObject();
	QJsonArray played = service.value("played").toArray();
	if (!played.isEmpty() && played.last().toObject().value("title").toString() == title) {
		return; /* the next page of the same song */
	}
	played.append(QJsonObject{{"time", QTime::currentTime().toString(QStringLiteral("HH:mm"))}, {"title", title}});
	service["played"] = played;
	service["plan"] = plan;
	services[i] = service;
	save();
}

bool ServiceBook::askDate(QWidget *parent, const QString &title, QDate &date, QString &name)
{
	QDialog dialog(parent);
	dialog.setWindowTitle(title);
	auto *form = new QFormLayout(&dialog);
	auto *dateEdit = new QDateEdit(date.isValid() ? date : QDate::currentDate());
	dateEdit->setCalendarPopup(true);
	auto *nameEdit = new QLineEdit(name);
	nameEdit->setPlaceholderText(neraText("Nera.ServiceNameHint"));
	form->addRow(neraText("Nera.ServiceDate"), dateEdit);
	form->addRow(neraText("Nera.ServiceName"), nameEdit);
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	form->addRow(buttons);
	QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	if (dialog.exec() != QDialog::Accepted) {
		return false;
	}
	date = dateEdit->date();
	name = nameEdit->text().trimmed();
	return true;
}

bool ServiceBook::browse(QWidget *parent, QJsonArray &plan, QDate &date, QString &name)
{
	QDialog dialog(parent);
	dialog.setWindowTitle(neraText("Nera.ServiceHistory"));
	dialog.resize(560, 420);
	auto *outer = new QVBoxLayout(&dialog);
	auto *row = new QHBoxLayout();
	auto *list = new QListWidget();
	auto *details = new QTextEdit();
	details->setReadOnly(true);
	row->addWidget(list, 2);
	row->addWidget(details, 3);
	outer->addLayout(row, 1);
	outer->addWidget(new QLabel(neraText("Nera.ServiceNotes")));
	auto *notesEdit = new QPlainTextEdit();
	notesEdit->setMaximumHeight(110);
	outer->addWidget(notesEdit);

	auto *buttons = new QHBoxLayout();
	auto *reuse = new QPushButton(neraText("Nera.ServiceReuse"));
	auto *remove = new QPushButton(neraText("LT.Remove"));
	auto *close = new QPushButton(neraText("Nera.Close"));
	buttons->addWidget(reuse);
	buttons->addWidget(remove);
	buttons->addStretch();
	buttons->addWidget(close);
	outer->addLayout(buttons);

	const auto fill = [this, list]() {
		list->clear();
		QList<QJsonObject> all;
		for (const QJsonValue value : services) {
			all.append(value.toObject());
		}
		std::sort(all.begin(), all.end(), [](const QJsonObject &a, const QJsonObject &b) {
			return a.value("date").toString() > b.value("date").toString();
		});
		for (const QJsonObject &service : all) {
			auto *item = new QListWidgetItem(label(service), list);
			item->setData(Qt::UserRole, service.value("id").toString());
		}
		if (list->count() > 0) {
			list->setCurrentRow(0);
		}
	};
	fill();

	const auto selected = [this, list]() {
		const QListWidgetItem *item = list->currentItem();
		const int i = item ? indexOf(item->data(Qt::UserRole).toString()) : -1;
		return i < 0 ? QJsonObject() : services.at(i).toObject();
	};
	const auto show = [this, selected, details, reuse, remove, notesEdit]() {
		const QJsonObject service = selected();
		const QSignalBlocker block(notesEdit);
		notesEdit->setPlainText(notes(service.value("id").toString()));
		notesEdit->setEnabled(!service.isEmpty());
		reuse->setEnabled(!service.isEmpty());
		remove->setEnabled(!service.isEmpty());
		QString html;
		if (!service.isEmpty()) {
			html += QStringLiteral("<b>%1</b><br>").arg(neraText("Nera.ServicePlan").toHtmlEscaped());
			for (const QJsonValue value : service.value("plan").toArray()) {
				html += value.toObject().value("title").toString().toHtmlEscaped() + QStringLiteral("<br>");
			}
			html += QStringLiteral("<br><b>%1</b><br>").arg(neraText("Nera.ServicePlayed").toHtmlEscaped());
			for (const QJsonValue value : service.value("played").toArray()) {
				const QJsonObject entry = value.toObject();
				html += QStringLiteral("%1 &nbsp; %2<br>")
						.arg(entry.value("time").toString().toHtmlEscaped(),
						     entry.value("title").toString().toHtmlEscaped());
			}
		}
		details->setHtml(html);
	};
	QObject::connect(list, &QListWidget::currentRowChanged, &dialog, [show]() { show(); });
	show();

	QObject::connect(notesEdit, &QPlainTextEdit::textChanged, &dialog, [this, selected, notesEdit]() {
		setNotes(selected().value("id").toString(), notesEdit->toPlainText());
	});

	bool taken = false;
	QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
	QObject::connect(reuse, &QPushButton::clicked, &dialog, [&]() {
		const QJsonObject service = selected();
		if (service.isEmpty()) {
			return;
		}
		QDate newDate = QDate::currentDate();
		QString newName = service.value("name").toString();
		if (!askDate(&dialog, neraText("Nera.ServiceReuse"), newDate, newName)) {
			return;
		}
		plan = service.value("plan").toArray();
		date = newDate;
		name = newName;
		taken = true;
		dialog.accept();
	});
	QObject::connect(remove, &QPushButton::clicked, &dialog, [&]() {
		const QJsonObject service = selected();
		if (service.isEmpty() ||
		    QMessageBox::question(&dialog, neraText("Nera.ServiceHistory"), neraText("Nera.ServiceDelete")) !=
			    QMessageBox::Yes) {
			return;
		}
		const int i = indexOf(service.value("id").toString());
		if (i >= 0) {
			services.removeAt(i);
			if (indexOf(currentId) < 0) {
				currentId.clear();
			}
			save();
		}
		fill();
		show();
	});
	dialog.exec();
	return taken;
}
