#pragma once

#include <QJsonObject>
#include <QList>
#include <functional>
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

	/* Each mode keeps its own look: full screen text in projection mode, a lower third in live mode. */
	void setMode(bool projection);

signals:
	void changed();

private:
	void set(const char *key, const QJsonValue &value);
	void applyTheme(const QJsonObject &theme);

	void load();
	QString fileName() const { return live ? QStringLiteral("live-style.json") : QStringLiteral("screen-style.json"); }

	bool live = false;
	class QLabel *modeLabel = nullptr;
	QList<std::function<void()>> refreshers; /* put the controls back in line with the style */

	QJsonObject current;
};
