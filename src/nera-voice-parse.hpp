#pragma once

#include <QString>

/* Finds a Bible reference in what somebody said: "Jean trois seize", "Jn 3:16", "premiere Corinthiens 13 4".
 * Only depends on Qt Core. Books are numbered 1 (Genesis) to 66 (Revelation); verse is 0 when none was said. */
struct SpokenReference {
	int book = 0;
	int chapter = 0;
	int verse = 0;
	bool operator==(const SpokenReference &other) const
	{
		return book == other.book && chapter == other.chapter && verse == other.verse;
	}
};

bool neraParseSpokenReference(const QString &text, SpokenReference &out);

/* The names of the books, as a hint for the speech recognition. */
QString neraBookNamesHint();
