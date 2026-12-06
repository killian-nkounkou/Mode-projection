#pragma once

#include <QJsonObject>
#include <QWidget>

class QListWidget;
class QListWidgetItem;

/* The order of the service: verses and songs, reordered by dragging. */
class SetList : public QWidget {
	Q_OBJECT

public:
	explicit SetList(QWidget *parent = nullptr);
	void add(const QJsonObject &entry);

signals:
	void chosen(const QJsonObject &entry);

private:
	void append(const QJsonObject &entry);
	void save() const;

	QListWidget *list = nullptr;
};

/* Font, colours, background and animation of the full screen text, applied
 * while they are being changed. */
class StylePanel : public QWidget {
	Q_OBJECT

public:
	explicit StylePanel(QWidget *parent = nullptr);
	const QJsonObject &style() const { return current; }

signals:
	void changed();

private:
	void set(const char *key, const QJsonValue &value);

	QJsonObject current;
};
