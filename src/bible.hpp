#pragma once

#include <QList>
#include <QString>
#include <QStringList>

/* A Bible read from a Zefania XML file, and the two ways to search it. Only
 * depends on Qt Core. */
class Bible {
public:
	struct Verse {
		int book; /* index in books() */
		int chapter;
		int number;
		QString text;
		QString plain; /* normalised, for the text search */
	};
	struct Book {
		int number; /* 1 = Genesis, 66 = Revelation */
		QString name;
		QString abbreviation;
		int chapters = 0;
		int first = 0; /* range in verses() */
		int count = 0;
	};

	bool load(const QString &path, QString *error);
	bool isEmpty() const { return allVerses.isEmpty(); }
	const QString &title() const { return name; }
	const QList<Book> &books() const { return allBooks; }
	const QList<Verse> &verses() const { return allVerses; }

	QString reference(const Verse &verse) const;
	/* Index of the verse for "Jn 3 16", "1 co 13", "Jean 3:16", or -1. */
	int findReference(const QString &query) const;
	/* Index of a verse from the number of its book (1-66); the first verse of the chapter when verse is 0; -1 if none. */
	int findVerse(int bookNumber, int chapter, int verse) const;
	/* Verses containing the phrase; failing that, all of its words. */
	QList<int> search(const QString &query, int limit) const;

	/* Lower case, no accents, punctuation turned into single spaces. */
	static QString normalise(const QString &text);

	int findBook(const QString &query) const;

private:

	QString name;
	QList<Book> allBooks;
	QList<Verse> allVerses;
};
