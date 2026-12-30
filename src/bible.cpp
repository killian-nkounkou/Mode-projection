#include "bible.hpp"

#include <QFile>
#include <QFileInfo>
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


/* Names for files that only number their books (66 books, usual order). */
const char *const FRENCH_NAMES[66] = {"Genèse", "Exode", "Lévitique", "Nombres", "Deutéronome", "Josué", "Juges", "Ruth", "1 Samuel", "2 Samuel", "1 Rois", "2 Rois", "1 Chroniques", "2 Chroniques", "Esdras", "Néhémie", "Esther", "Job", "Psaumes", "Proverbes", "Ecclésiaste", "Cantique des cantiques", "Ésaïe", "Jérémie", "Lamentations", "Ézéchiel", "Daniel", "Osée", "Joël", "Amos", "Abdias", "Jonas", "Michée", "Nahum", "Habacuc", "Sophonie", "Aggée", "Zacharie", "Malachie", "Matthieu", "Marc", "Luc", "Jean", "Actes", "Romains", "1 Corinthiens", "2 Corinthiens", "Galates", "Éphésiens", "Philippiens", "Colossiens", "1 Thessaloniciens", "2 Thessaloniciens", "1 Timothée", "2 Timothée", "Tite", "Philémon", "Hébreux", "Jacques", "1 Pierre", "2 Pierre", "1 Jean", "2 Jean", "3 Jean", "Jude", "Apocalypse"};
const char *const FRENCH_ABBREVIATIONS[66] = {"Gn", "Ex", "Lv", "Nb", "Dt", "Jos", "Jg", "Rt", "1 S", "2 S", "1 R", "2 R", "1 Ch", "2 Ch", "Esd", "Né", "Est", "Job", "Ps", "Pr", "Ec", "Ct", "Es", "Jr", "Lm", "Ez", "Dn", "Os", "Jl", "Am", "Ab", "Jon", "Mi", "Na", "Ha", "So", "Ag", "Za", "Ml", "Mt", "Mc", "Lc", "Jn", "Ac", "Rm", "1 Co", "2 Co", "Ga", "Ep", "Ph", "Col", "1 Th", "2 Th", "1 Tm", "2 Tm", "Tt", "Phm", "He", "Jc", "1 P", "2 P", "1 Jn", "2 Jn", "3 Jn", "Jud", "Ap"};
const char *const OSIS_IDS[66] = {"Gen", "Exod", "Lev", "Num", "Deut", "Josh", "Judg", "Ruth", "1Sam", "2Sam", "1Kgs", "2Kgs", "1Chr", "2Chr", "Ezra", "Neh", "Esth", "Job", "Ps", "Prov", "Eccl", "Song", "Isa", "Jer", "Lam", "Ezek", "Dan", "Hos", "Joel", "Amos", "Obad", "Jonah", "Mic", "Nah", "Hab", "Zeph", "Hag", "Zech", "Mal", "Matt", "Mark", "Luke", "John", "Acts", "Rom", "1Cor", "2Cor", "Gal", "Eph", "Phil", "Col", "1Thess", "2Thess", "1Tim", "2Tim", "Titus", "Phlm", "Heb", "Jas", "1Pet", "2Pet", "1John", "2John", "3John", "Jude", "Rev"};

int osisBook(const QString &id)
{
	for (int i = 0; i < 66; i++) {
		if (id.compare(QLatin1String(OSIS_IDS[i]), Qt::CaseInsensitive) == 0) {
			return i + 1;
		}
	}
	return 0;
}

/* "Gen.1.2" gives 2. */
int lastNumber(const QString &id)
{
	return id.mid(id.lastIndexOf(QLatin1Char('.')) + 1).toInt();
}

QString firstOf(const QXmlStreamAttributes &attributes, std::initializer_list<const char *> names)
{
	for (const char *name : names) {
		if (attributes.hasAttribute(QLatin1String(name))) {
			return attributes.value(QLatin1String(name)).toString();
		}
	}
	return QString();
}

/* Text of the current element, without the footnotes some files embed. */
QString verseText(QXmlStreamReader &xml)
{
	QString text;
	int depth = 1;
	while (depth > 0 && !xml.atEnd()) {
		switch (xml.readNext()) {
		case QXmlStreamReader::StartElement:
			if (xml.name().compare(QLatin1String("NOTE"), Qt::CaseInsensitive) == 0 ||
			    xml.name().compare(QLatin1String("note"), Qt::CaseInsensitive) == 0) {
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

	/* Reads Zefania, OSIS, OpenSong and the plain <book><chapter><verse> layout, whatever the case of the tags. */
	QXmlStreamReader xml(&file);
	QString title;
	QList<Book> books;
	QList<Verse> verses;
	int chapter = 0;

	while (!xml.atEnd()) {
		if (xml.readNext() != QXmlStreamReader::StartElement) {
			continue;
		}
		const QString tag = xml.name().toString().toLower();
		const auto attributes = xml.attributes();

		if (tag == QLatin1String("xmlbible") || tag == QLatin1String("bible")) {
			title = firstOf(attributes, {"biblename", "translation", "name"});
		} else if (tag == QLatin1String("title") && title.isEmpty()) {
			title = xml.readElementText().simplified();
		} else if (tag == QLatin1String("biblebook") || tag == QLatin1String("book") || tag == QLatin1String("b") ||
			   (tag == QLatin1String("div") && attributes.value(QLatin1String("type")) == QLatin1String("book"))) {
			Book book;
			const QString id = attributes.value(QLatin1String("osisID")).toString();
			book.number = firstOf(attributes, {"bnumber", "number"}).toInt();
			if (book.number == 0 && !id.isEmpty()) {
				book.number = osisBook(id);
			}
			QString label = firstOf(attributes, {"bname", "name", "n"});
			bool numeric = false;
			if (const int asNumber = label.toInt(&numeric); numeric) {
				if (book.number == 0) {
					book.number = asNumber;
				}
				label.clear();
			}
			if (book.number == 0) {
				book.number = static_cast<int>(books.size()) + 1;
			}
			const bool known = book.number >= 1 && book.number <= 66;
			book.name = label;
			if (book.name.isEmpty()) {
				book.name = known ? QString::fromUtf8(FRENCH_NAMES[book.number - 1]) : QString::number(book.number);
			}
			book.abbreviation = firstOf(attributes, {"bsname"});
			if (book.abbreviation.isEmpty() && known) {
				book.abbreviation = QString::fromUtf8(FRENCH_ABBREVIATIONS[book.number - 1]);
			}
			book.first = static_cast<int>(verses.size());
			books.append(book);
			chapter = 0;
		} else if ((tag == QLatin1String("chapter") || tag == QLatin1String("c")) && !books.isEmpty()) {
			chapter = firstOf(attributes, {"cnumber", "number", "n"}).toInt();
			if (chapter == 0) {
				chapter = lastNumber(attributes.value(QLatin1String("osisID")).toString());
			}
			books.last().chapters = qMax(books.last().chapters, chapter);
		} else if ((tag == QLatin1String("vers") || tag == QLatin1String("verse") || tag == QLatin1String("v")) &&
			   chapter > 0) {
			int number = firstOf(attributes, {"vnumber", "number", "n"}).toInt();
			if (number == 0) {
				number = lastNumber(attributes.value(QLatin1String("osisID")).toString());
			}
			const QString text = verseText(xml);
			if (!text.isEmpty()) {
				verses.append({static_cast<int>(books.size()) - 1, chapter, number, text, normalise(text)});
				books.last().count++;
			}
		}
	}

	if (xml.hasError() || verses.isEmpty()) {
		if (error) {
			*error = xml.hasError() ? xml.errorString() : QString();
		}
		return false;
	}

	name = title.isEmpty() ? QFileInfo(path).completeBaseName() : title;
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

int Bible::findVerse(int bookNumber, int chapter, int verse) const
{
	int index = -1;
	for (int i = 0; i < allBooks.size(); ++i) {
		if (allBooks.at(i).number == bookNumber) {
			index = i;
		}
	}
	if (index < 0 && allBooks.size() == 66) {
		index = bookNumber - 1;
	}
	if (index < 0 || index >= allBooks.size()) {
		return -1;
	}
	const Book &book = allBooks.at(index);
	/* In a book of one chapter, "Jude 24" means verse 24. */
	if (book.chapters == 1 && verse == 0 && chapter > 1) {
		verse = chapter;
		chapter = 1;
	}
	for (int i = book.first; i < book.first + book.count; i++) {
		if (allVerses[i].chapter == chapter && (verse == 0 || allVerses[i].number == verse)) {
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
