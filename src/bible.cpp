#include "bible.hpp"

#include <QFile>
#include <QRegularExpression>
#include <QXmlStreamReader>

namespace {

/* Usual French names and abbreviations that a file may not carry. */
struct Alias {
	const char *text;
	int book;
};
const Alias ALIASES[] = {{"psaumes", 19}, {"ps", 19},   {"esaie", 23}, {"isaie", 23}, {"es", 23},      {"is", 23},
			 {"jacques", 59}, {"jc", 59},   {"jn", 43},    {"mt", 40},    {"mc", 41},      {"lc", 42},
			 {"ac", 44},      {"ro", 45},   {"rm", 45},    {"ap", 66},    {"ec", 21},      {"cantique", 22},
			 {"ge", 1},       {"gn", 1},    {"ex", 2},     {"ph", 50},    {"phil", 50},    {"he", 58},
			 {"heb", 58},     {"jos", 6},   {"jg", 7},     {"mat", 40},   {"revelation", 66}};

/* Text of the current element, without the footnotes some files embed. */
QString verseText(QXmlStreamReader &xml)
{
	QString text;
	int depth = 1;
	while (depth > 0 && !xml.atEnd()) {
		switch (xml.readNext()) {
		case QXmlStreamReader::StartElement:
			if (xml.name().compare(QLatin1String("NOTE"), Qt::CaseInsensitive) == 0) {
				xml.skipCurrentElement();
			} else {
				depth++;
			}
			break;
		case QXmlStreamReader::EndElement:
			depth--;
			break;
		case QXmlStreamReader::Characters:
			text += xml.text();
			break;
		default:
			break;
		}
	}
	return text.simplified();
}

} // namespace

QString Bible::normalise(const QString &text)
{
	const QString decomposed = text.toLower().normalized(QString::NormalizationForm_D);
	QString result;
	result.reserve(decomposed.size());
	bool space = true;
	for (const QChar c : decomposed) {
		if (c.isMark()) {
			continue;
		}
		if (c == QChar(0x0153)) { /* oe ligature: "cœur" is typed "coeur" */
			result += QLatin1String("oe");
			space = false;
		} else if (c.isLetterOrNumber()) {
			result += c;
			space = false;
		} else if (!space) {
			result += QLatin1Char(' ');
			space = true;
		}
	}
	return result.trimmed();
}

bool Bible::load(const QString &path, QString *error)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		if (error) {
			*error = file.errorString();
		}
		return false;
	}

	QXmlStreamReader xml(&file);
	QString title;
	QList<Book> books;
	QList<Verse> verses;
	int chapter = 0;

	while (!xml.atEnd()) {
		if (xml.readNext() != QXmlStreamReader::StartElement) {
			continue;
		}
		const auto tag = xml.name();
		const auto attributes = xml.attributes();

		if (tag == QLatin1String("XMLBIBLE")) {
			title = attributes.value(QLatin1String("biblename")).toString();
		} else if (tag == QLatin1String("BIBLEBOOK")) {
			Book book;
			book.number = attributes.value(QLatin1String("bnumber")).toInt();
			book.name = attributes.value(QLatin1String("bname")).toString();
			book.abbreviation = attributes.value(QLatin1String("bsname")).toString();
			if (book.name.isEmpty()) {
				book.name = QString::number(book.number);
			}
			book.first = static_cast<int>(verses.size());
			books.append(book);
			chapter = 0;
		} else if (tag == QLatin1String("CHAPTER") && !books.isEmpty()) {
			chapter = attributes.value(QLatin1String("cnumber")).toInt();
			books.last().chapters = qMax(books.last().chapters, chapter);
		} else if (tag == QLatin1String("VERS") && chapter > 0) {
			const int number = attributes.value(QLatin1String("vnumber")).toInt();
			const QString text = verseText(xml);
			verses.append({static_cast<int>(books.size()) - 1, chapter, number, text, normalise(text)});
			books.last().count++;
		}
	}

	if (xml.hasError() || verses.isEmpty()) {
		if (error) {
			*error = xml.hasError() ? xml.errorString() : QString();
		}
		return false;
	}

	name = title;
	allBooks = books;
	allVerses = verses;
	return true;
}

QString Bible::reference(const Verse &verse) const
{
	return QStringLiteral("%1 %2:%3").arg(allBooks.at(verse.book).name).arg(verse.chapter).arg(verse.number);
}

int Bible::findBook(const QString &query) const
{
	const QString wanted = normalise(query).remove(QLatin1Char(' '));
	if (wanted.isEmpty()) {
		return -1;
	}
	const auto key = [](const QString &text) {
		return normalise(text).remove(QLatin1Char(' '));
	};
	const int count = static_cast<int>(allBooks.size());

	for (int i = 0; i < count; i++) {
		if (key(allBooks[i].name) == wanted || key(allBooks[i].abbreviation) == wanted) {
			return i;
		}
	}
	for (const Alias &alias : ALIASES) {
		if (wanted == QLatin1String(alias.text)) {
			for (int i = 0; i < count; i++) {
				if (allBooks[i].number == alias.book) {
					return i;
				}
			}
		}
	}
	for (int i = 0; i < count; i++) {
		if (key(allBooks[i].name).startsWith(wanted)) {
			return i;
		}
	}
	return -1;
}

int Bible::findReference(const QString &query) const
{
	static const QRegularExpression pattern(
		QStringLiteral("^\\s*((?:[1-3]\\s*)?[^\\d:,]+?)\\.?\\s*(\\d+)(?:\\s*[:.,v ]\\s*(\\d+))?(?:\\s*-\\s*\\d+)?\\s*$"));
	const auto match = pattern.match(query);
	if (!match.hasMatch()) {
		return -1;
	}
	const int index = findBook(match.captured(1));
	if (index < 0) {
		return -1;
	}
	const Book &book = allBooks.at(index);
	int chapter = match.captured(2).toInt();
	int number = match.captured(3).isEmpty() ? 0 : match.captured(3).toInt();
	/* In a book of one chapter, "Phm 6" means verse 6. */
	if (book.chapters == 1 && match.captured(3).isEmpty()) {
		number = chapter;
		chapter = 1;
	}

	for (int i = book.first; i < book.first + book.count; i++) {
		if (allVerses[i].chapter == chapter && (number == 0 || allVerses[i].number == number)) {
			return i;
		}
	}
	return -1;
}

QList<int> Bible::search(const QString &query, int limit) const
{
	QList<int> found;
	const QString phrase = normalise(query);
	if (phrase.size() < 3) {
		return found;
	}
	/* The leading space makes words match from their beginning only. */
	const QString start = QLatin1Char(' ') + phrase;
	const int count = static_cast<int>(allVerses.size());

	for (int i = 0; i < count && found.size() < limit; i++) {
		if (QString(QLatin1Char(' ') + allVerses[i].plain).contains(start)) {
			found.append(i);
		}
	}
	if (!found.isEmpty()) {
		return found;
	}

	const QStringList words = phrase.split(QLatin1Char(' '), Qt::SkipEmptyParts);
	for (int i = 0; i < count && found.size() < limit; i++) {
		const QString text = QLatin1Char(' ') + allVerses[i].plain;
		bool all = true;
		for (const QString &word : words) {
			if (!text.contains(QLatin1Char(' ') + word)) {
				all = false;
				break;
			}
		}
		if (all) {
			found.append(i);
		}
	}
	return found;
}
