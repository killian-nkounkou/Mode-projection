#pragma once

#include <QJsonArray>
#include <QStringList>
#include <QWidget>

class QLineEdit;
class QListWidget;
class QNetworkAccessManager;
class QSpinBox;

/* Song library: search, edit, import online, and project page by page. */
class SongsTab : public QWidget {
	Q_OBJECT

public:
	explicit SongsTab(QWidget *parent = nullptr);

	/* Pages of at most "lines" lines. Blank lines always start a new page,
	 * and section marks such as "[Chorus]" are left out. */
	static QStringList paginate(const QString &lyrics, int lines);

	/* Selects a song of the library; false if it has been removed. */
	bool open(const QString &id);

signals:
	void projected(const QString &text);
	void addRequested(const QString &id, const QString &title);

private:
	void refreshSongs(const QString &select = QString());
	void showPages();
	int currentSong() const;
	void edit(bool existing);
	void remove();
	void searchOnline();
	void addSong(const QString &title, const QString &lyrics);
	void save() const;

	QJsonArray songs; /* {"id", "title", "lyrics"} */
	QNetworkAccessManager *network = nullptr;
	QLineEdit *filter = nullptr;
	QListWidget *songList = nullptr;
	QSpinBox *linesBox = nullptr;
	QListWidget *pageList = nullptr;
};
