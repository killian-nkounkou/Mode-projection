#pragma once

#include <QJsonArray>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QWidget>

class QLineEdit;
class QLabel;
class QListWidget;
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
	QListWidget *pages() const { return pageList; }
	QString currentTitle() const;

	/* From a phone or another computer: titles of the library, and a new song that does not disturb what is on screen. */
	QJsonArray titles() const;
	void addFromRemote(const QString &title, const QString &lyrics);

	/* A shared folder (Google Drive, Dropbox...) where songs are dropped from another computer. */
	int syncNow();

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
	void syncDialog();
	bool sendSelected();
	bool hasSong(const QString &title, const QString &lyrics) const;
	void addSong(const QString &title, const QString &lyrics);
	void save() const;

	QJsonArray songs; /* {"id", "title", "lyrics"} */
	QString syncFolder;
	int keepDays = 30; /* 0 = never delete */
	QPointer<QTimer> syncTimer;
	QLineEdit *filter = nullptr;
	QListWidget *songList = nullptr;
	QSpinBox *linesBox = nullptr;
	QListWidget *pageList = nullptr;
	QLabel *lastSung = nullptr;
	void showLastSung();
};
