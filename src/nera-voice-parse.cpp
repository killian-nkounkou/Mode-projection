#include "nera-voice-parse.hpp"

#include <QRegularExpression>
#include <QStringList>
#include <QList>
#include <QHash>

namespace {

struct BookName {
	const char *name;
	QStringList aliases; /* lower case, no accents */
};

const QList<BookName> &books()
{
	static const QList<BookName> list = {
		{"Genèse", {"genese"}}, {"Exode", {"exode"}}, {"Lévitique", {"levitique"}}, {"Nombres", {"nombres"}},
		{"Deutéronome", {"deuteronome"}}, {"Josué", {"josue"}}, {"Juges", {"juges"}}, {"Ruth", {"ruth"}},
		{"1 Samuel", {"1 samuel", "premier samuel"}}, {"2 Samuel", {"2 samuel", "deuxieme samuel", "second samuel"}},
		{"1 Rois", {"1 rois", "premier rois", "premiere rois"}}, {"2 Rois", {"2 rois", "deuxieme rois", "second rois"}},
		{"1 Chroniques", {"1 chroniques", "premier chroniques", "premiere chroniques"}},
		{"2 Chroniques", {"2 chroniques", "deuxieme chroniques"}},
		{"Esdras", {"esdras"}}, {"Néhémie", {"nehemie"}}, {"Esther", {"esther"}}, {"Job", {"job"}},
		{"Psaumes", {"psaumes", "psaume"}}, {"Proverbes", {"proverbes"}}, {"Ecclésiaste", {"ecclesiaste"}},
		{"Cantique des cantiques", {"cantique des cantiques", "cantique"}}, {"Ésaïe", {"esaie", "isaie"}},
		{"Jérémie", {"jeremie"}}, {"Lamentations", {"lamentations"}}, {"Ézéchiel", {"ezechiel"}},
		{"Daniel", {"daniel"}}, {"Osée", {"osee"}}, {"Joël", {"joel"}}, {"Amos", {"amos"}},
		{"Abdias", {"abdias"}}, {"Jonas", {"jonas"}}, {"Michée", {"michee"}}, {"Nahum", {"nahum"}},
		{"Habacuc", {"habacuc"}}, {"Sophonie", {"sophonie"}}, {"Aggée", {"aggee"}}, {"Zacharie", {"zacharie"}},
		{"Malachie", {"malachie"}}, {"Matthieu", {"matthieu"}}, {"Marc", {"marc"}}, {"Luc", {"luc"}},
		{"Jean", {"jean"}}, {"Actes", {"actes"}}, {"Romains", {"romains"}},
		{"1 Corinthiens", {"1 corinthiens", "premiere corinthiens", "premier corinthiens"}},
		{"2 Corinthiens", {"2 corinthiens", "deuxieme corinthiens", "seconde corinthiens"}},
		{"Galates", {"galates"}}, {"Éphésiens", {"ephesiens"}}, {"Philippiens", {"philippiens"}},
		{"Colossiens", {"colossiens"}},
		{"1 Thessaloniciens", {"1 thessaloniciens", "premiere thessaloniciens"}},
		{"2 Thessaloniciens", {"2 thessaloniciens", "deuxieme thessaloniciens"}},
		{"1 Timothée", {"1 timothee", "premiere timothee"}}, {"2 Timothée", {"2 timothee", "deuxieme timothee"}},
		{"Tite", {"tite"}}, {"Philémon", {"philemon"}}, {"Hébreux", {"hebreux"}}, {"Jacques", {"jacques"}},
		{"1 Pierre", {"1 pierre", "premiere pierre"}}, {"2 Pierre", {"2 pierre", "deuxieme pierre"}},
		{"1 Jean", {"1 jean", "premiere jean", "premier jean"}}, {"2 Jean", {"2 jean", "deuxieme jean"}},
		{"3 Jean", {"3 jean", "troisieme jean"}}, {"Jude", {"jude"}}, {"Apocalypse", {"apocalypse"}}};
	return list;
}

QString plain(const QString &text)
{
	QString out;
	for (const QChar c : text.toLower().normalized(QString::NormalizationForm_D)) {
		if (c.category() != QChar::Mark_NonSpacing) {
			out += (c.isLetterOrNumber() ? c : QLatin1Char(' '));
		}
	}
	return out;
}

const QHash<QString, int> &units()
{
	static const QHash<QString, int> table = {
		{"zero", 0}, {"un", 1}, {"une", 1}, {"deux", 2}, {"trois", 3}, {"quatre", 4}, {"cinq", 5}, {"six", 6},
		{"sept", 7}, {"huit", 8}, {"neuf", 9}, {"dix", 10}, {"onze", 11}, {"douze", 12}, {"treize", 13},
		{"quatorze", 14}, {"quinze", 15}, {"seize", 16}, {"vingt", 20}, {"vingts", 20}, {"trente", 30},
		{"quarante", 40}, {"cinquante", 50}, {"soixante", 60}};
	return table;
}

/* Reads a number below 100 written in letters, from words[i]; returns false if there is none. */
bool below100(const QStringList &w, int i, int &value, int &used)
{
	if (i >= w.size()) {
		return false;
	}
	int j = i;
	int total = 0;
	if (j + 1 < w.size() && w[j] == QLatin1String("quatre") && (w[j + 1] == QLatin1String("vingt") || w[j + 1] == QLatin1String("vingts"))) {
		total = 80;
		j += 2;
		if (j < w.size() && units().contains(w[j]) && units().value(w[j]) >= 1 && units().value(w[j]) <= 19) {
			total += units().value(w[j]);
			j++;
		}
	} else if (units().contains(w[j])) {
		total = units().value(w[j]);
		j++;
		if (total == 60 && j < w.size() && units().contains(w[j]) && units().value(w[j]) >= 10 && units().value(w[j]) <= 19) {
			total += units().value(w[j]);
			j++;
		} else if (total == 20 || total == 30 || total == 40 || total == 50 || total == 60) {
			if (j + 1 < w.size() && w[j] == QLatin1String("et") && (w[j + 1] == QLatin1String("un") || w[j + 1] == QLatin1String("onze"))) {
				total += units().value(w[j + 1]);
				j += 2;
			} else if (j < w.size() && units().contains(w[j]) && units().value(w[j]) >= 1 && units().value(w[j]) <= 9) {
				total += units().value(w[j]);
				j++;
			}
		} else if (total == 10 && j < w.size() && (w[j] == QLatin1String("sept") || w[j] == QLatin1String("huit") || w[j] == QLatin1String("neuf"))) {
			total += units().value(w[j]);
			j++;
		}
	} else {
		return false;
	}
	value = total;
	used = j - i;
	return true;
}

/* Numbers written in letters become digits: "dix sept" -> 17, "cent dix neuf" -> 119. */
QStringList withDigits(const QStringList &words)
{
	QStringList out;
	int i = 0;
	while (i < words.size()) {
		int value = 0;
		int used = 0;
		if (words[i] == QLatin1String("cent")) {
			value = 100;
			used = 1;
			int rest = 0;
			int more = 0;
			if (below100(words, i + 1, rest, more) && rest > 0) {
				value += rest;
				used += more;
			}
			out << QString::number(value);
			i += used;
		} else if (below100(words, i, value, used)) {
			out << QString::number(value);
			i += used;
		} else {
			out << words[i++];
		}
	}
	return out;
}

/* "nahoum" for "nahum": the closest book name, when it is close enough. */
double similarity(const QString &a, const QString &b)
{
	const int n = static_cast<int>(a.size());
	const int m = static_cast<int>(b.size());
	QList<int> previous(m + 1);
	QList<int> current(m + 1);
	for (int j = 0; j <= m; ++j) {
		previous[j] = j;
	}
	for (int i = 1; i <= n; ++i) {
		current[0] = i;
		for (int j = 1; j <= m; ++j) {
			const int cost = a[i - 1] == b[j - 1] ? 0 : 1;
			current[j] = qMin(qMin(previous[j] + 1, current[j - 1] + 1), previous[j - 1] + cost);
		}
		previous = current;
	}
	return 1.0 - double(previous[m]) / double(qMax(n, m));
}

} // namespace

bool neraParseSpokenReference(const QString &text, SpokenReference &out)
{
	const QStringList words = withDigits(plain(text).split(QLatin1Char(' '), Qt::SkipEmptyParts));
	const QString joined = words.join(QLatin1Char(' '));

	int bookNumber = 0;
	qsizetype bestLength = 0;
	qsizetype end = 0;
	const auto &list = books();
	for (int b = 0; b < list.size(); ++b) {
		for (const QString &alias : list[b].aliases) {
			const QRegularExpression pattern(QStringLiteral("(?<![a-z0-9])") + QRegularExpression::escape(alias) +
							 QStringLiteral("(?![a-z0-9])"));
			const auto match = pattern.match(joined);
			if (match.hasMatch() && alias.size() > bestLength) {
				bestLength = alias.size();
				bookNumber = b + 1;
				end = match.capturedEnd();
			}
		}
	}
	if (bookNumber == 0) {
		double best = 0.8;
		qsizetype offset = 0;
		for (const QString &word : words) {
			offset = joined.indexOf(word, offset);
			const qsizetype after = offset + word.size();
			offset = after;
			if (word.size() < 4 || word.at(0).isDigit()) {
				continue;
			}
			for (int b = 0; b < list.size(); ++b) {
				for (const QString &alias : list[b].aliases) {
					if (alias.contains(QLatin1Char(' ')) || alias.at(0).isDigit()) {
						continue;
					}
					const double score = similarity(word, alias);
					if (score >= best) {
						best = score;
						bookNumber = b + 1;
						end = after;
					}
				}
			}
		}
	}
	if (bookNumber == 0) {
		return false;
	}
	QList<int> numbers;
	for (const QString &word : joined.mid(end).split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
		bool ok = false;
		const int value = word.toInt(&ok);
		if (ok) {
			numbers << value;
		}
	}
	if (numbers.isEmpty() || numbers[0] < 1 || numbers[0] > 150) {
		return false;
	}
	out.book = bookNumber;
	out.chapter = numbers[0];
	out.verse = numbers.size() > 1 && numbers[1] >= 1 && numbers[1] <= 176 ? numbers[1] : 0;
	return true;
}

QString neraBookNamesHint()
{
	QStringList names;
	for (const BookName &book : books()) {
		names << QString::fromUtf8(book.name);
	}
	return QStringLiteral("Références bibliques : ") + names.join(QStringLiteral(", ")) + QLatin1Char('.');
}
