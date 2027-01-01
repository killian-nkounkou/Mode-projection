#pragma once

#include <QDate>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

class QWidget;

/* The book of services: each one has a date, the planned list and what was really shown, with the time. */
class ServiceBook {
public:
	ServiceBook();

	/* A short label such as "Sun 14 Dec 2026 - Morning service". */
	static QString label(const QJsonObject &service);

	/* The last day a song or a reading was shown, or an invalid date. */
	static QDate lastPlayed(const QString &title);

	/* Notes of a service (the sermon, things to remember...), kept with its date. */
	QString notes(const QString &id) const;
	void setNotes(const QString &id, const QString &text);
	/* Every service, newest first: id, label, date, notes. The one of today is created when asked. */
	QJsonArray summaries() const;
	QString currentId_() const { return currentId; }
	QString ensureToday(const QJsonArray &plan);

	QJsonObject current() const;
	bool hasCurrent() const { return !currentId.isEmpty(); }
	QString currentLabel() const;

	/* A new service, which becomes the current one. */
	void start(const QDate &date, const QString &name, const QJsonArray &plan);
	void setPlan(const QJsonArray &plan);

	/* Something has just been shown. A service of today is created when none is running. */
	void logPlayed(const QString &title, const QJsonArray &plan);

	/* The dialog with all the services. Returns the plan to take up again (and sets the date and name), or nothing. */
	bool browse(QWidget *parent, QJsonArray &plan, QDate &date, QString &name);

	/* Asks for a date and a name; false if cancelled. */
	static bool askDate(QWidget *parent, const QString &title, QDate &date, QString &name);

private:
	void save() const;
	int indexOf(const QString &id) const;

	QJsonArray services;
	QString currentId;
};
