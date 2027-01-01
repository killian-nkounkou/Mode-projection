#pragma once

#include <QJsonObject>
#include <QList>
#include <functional>
#include <QWidget>

class QListWidget;
class QListWidgetItem;
class QLabel;
class ServiceBook;

/* The order of the service: verses and songs, reordered by dragging. */
class SetList : public QWidget {
	Q_OBJECT

public:
	explicit SetList(QWidget *parent = nullptr);
	void add(const QJsonObject &entry);
	QListWidget *entries() const { return list; }

	/* Something has been shown on screen: it goes into the book of services. */
	void logPlayed(const QString &title);
	/* For the phone: the notes of the services, and saving them. */
	QJsonObject notesState();
	void saveNotes(const QString &id, const QString &text);

signals:
	void chosen(const QJsonObject &entry);

private:
	void append(const QJsonObject &entry);
	void save() const;
	QJsonArray plan() const;
	void loadPlan(const QJsonArray &plan);
	void showService();
	void pushStage() const;

	QListWidget *list = nullptr;
	QLabel *serviceLabel = nullptr;
	ServiceBook *book = nullptr;
};

/* Font, colours, background and animation of the full screen text, applied
 * while they are being changed. */
class StylePanel : public QWidget {
	Q_OBJECT

public:
	explicit StylePanel(QWidget *parent = nullptr);
	/* The look of the lower third (band) or of the full screen, for the Bible or for the songs. */
	QJsonObject styleFor(bool band, bool song);

	/* Each mode keeps its own look: full screen text in projection mode, a lower third in live mode. */
	void setMode(bool projection);

signals:
	void changed();

private:
	void set(const char *key, const QJsonValue &value);
	void applyTheme(const QJsonObject &theme);

	void load();
	QJsonObject read(bool band, bool song);
	static QString fileName(bool band, bool song);

	bool live = false;       /* the band is being edited */
	bool songEdit = false;   /* the songs are being edited */
	class QPushButton *btnBible = nullptr;
	class QPushButton *btnSongs = nullptr;
	class QPushButton *btnScreen = nullptr;
	class QPushButton *btnBand = nullptr;
	class QCheckBox *ownBox = nullptr;
	class QLabel *hint = nullptr;
	QWidget *bodyWidget = nullptr;
	QJsonObject cache[2][2];
	bool cached[2][2] = {{false, false}, {false, false}};
	QList<std::function<void()>> refreshers; /* put the controls back in line with the style */

	QJsonObject current;
};
