#pragma once

#include "bible.hpp"

#include <obs.h>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QTimer>
#include <QWidget>

class QComboBox;
class QTabWidget;
class SongsTab;
class SetList;
class StylePanel;
class QPushButton;
class QLabel;
class QCheckBox;
class QTextEdit;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QSpinBox;

class VoiceEngine;
class QTimer;

/* The NERA panel: Bible import, search and projection. What is projected goes
 * to the NERA browser sources, which the panel can add to the current scene. */
class NeraDock : public QWidget {
	Q_OBJECT

public:
	explicit NeraDock(QWidget *parent = nullptr);

	/* Stop talking to the sources while OBS unloads them. */
	void pause();
	void resume();

	/* The full screen source shows in projection mode, the lower third in live mode. */
	void setProjection(bool enabled);

	/* Next (+1) or previous (-1) verse, song page or list entry, as the keyboard shortcuts ask. */
	void step(int delta);
	/* For the phone: what is on screen, the list being browsed, and a choice in that list. */
	QJsonObject remoteState() const;
	void select(int row);
	QJsonArray songTitles() const;
	void addSongFromRemote(const QString &title, const QString &lyrics);
	/* Search from the phone: a reference ("Jean 3:16") or words; then show one of the verses found. */
	QJsonObject remoteSearch(const QString &query) const;
	void remoteOpenVerse(int index);
	QJsonObject remoteNotes();
	void remoteSaveNotes(const QString &id, const QString &text);
	void clearOutput();

private:
	void importBible();
	void refreshBibleList(const QString &select);
	void loadBible(const QString &fileName);
	void showChapter(int selectVerse = -1);
	void showResults(const QList<int> &found);
	void showContext(int verseIndex);
	void queryChanged();
	void querySubmitted();
	void project(QListWidgetItem *item);
	void put(const QString &text, const QString &reference, bool song = false);
	void addVerseToList();
	void openEntry(const QJsonObject &entry);
	void send();
	void showOnAir();
	void go();
	void enableNdi();
	void toggleHighlight();
	void addToScene(bool lowerThird);
	bool addNeraTo(obs_source_t *sceneSource, bool lowerThird);

	/* " (Version)" when the option is ticked, so that the screen says which Bible is read. */
	QString versionSuffix(const QString &version) const;
	QString currentVersion() const;
	QCheckBox *versionBox = nullptr;
	Bible bible;
	QJsonObject onAir;   /* what the text box shows */
	QJsonObject live;    /* what the screen shows */
	bool projection = false;
	bool songOnAir = false;      /* a song is shown, not a verse: it may have its own style */
	/* The NDI source is drawn by a view of its own, so that DistroAV sends it whatever scene is on program. */
	obs_view_t *ndiView = nullptr;
	void holdNdi();
	void releaseNdi();
	bool pending = false; /* shown in the box, not yet on screen */
	QCheckBox *previewBox = nullptr;
	QPushButton *goButton = nullptr;
	QList<QPair<int, int>> marks; /* highlighted ranges of the plain text */
	QTextEdit *view = nullptr;
	QLabel *nextLabel = nullptr;
	QString nextText() const; /* what comes after the verse, page or entry on air */
	bool cleared = false;
	QList<int> lastFound; /* results of the last search, to come back to them */
	QPushButton *backButton = nullptr;
	bool searching = false; /* the list shows search results */

	QTimer resend;
	QTimer typing;

	QComboBox *bibleBox = nullptr;
	/* Bible references said aloud are suggested here; the operator decides. */
	void toggleListening(bool on);
	void showSuggestion(int book, int chapter, int verse, const QString &heard);
	void acceptSuggestion();
	VoiceEngine *voice = nullptr;
	QPushButton *listenButton = nullptr;
	QLabel *voiceStatus = nullptr;
	QWidget *suggestionBar = nullptr;
	QLabel *suggestionLabel = nullptr;
	QTimer *suggestionTimer = nullptr;
	int suggestedVerse = -1;
	bool suggestedWhole = false; /* a chapter, no verse: only opened */
	QLineEdit *queryEdit = nullptr;
	QComboBox *bookBox = nullptr;
	QSpinBox *chapterBox = nullptr;
	QLabel *info = nullptr;
	QListWidget *list = nullptr;
	QTabWidget *tabs = nullptr;
	SongsTab *songs = nullptr;
	SetList *setList = nullptr;
	StylePanel *stylePanel = nullptr;
};
