#include "nera-songs.hpp"
#include "nera-common.hpp"
#include "bible.hpp"

#include <QBoxLayout>
#include <QDialog>
#include <QDialogButtonBox>
#include <QInputDialog>
#include <QSet>
#include <QPair>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QTimer>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QSplitter>
#include <QUuid>

#include <algorithm>
#include <functional>
#include <memory>

namespace {
QPushButton *button(const char *key)
{
	auto *result = new QPushButton(neraText(key));
	result->setAutoDefault(false);
	return result;
}
} // namespace

QStringList SongsTab::paginate(const QString &lyrics, int lines)
{
	static const QRegularExpression section(QStringLiteral("^\\[.*\\]$"));
	QStringList pages;
	QStringList page;
	const auto flush = [&pages, &page]() {
		if (!page.isEmpty()) {
			pages.append(page.join(QLatin1Char('\n')));
			page.clear();
		}
	};
	for (const QString &raw : lyrics.split(QLatin1Char('\n'))) {
		const QString line = raw.trimmed();
		if (line.isEmpty() || section.match(line).hasMatch()) {
			flush();
			continue;
		}
		page.append(line);
		if (page.size() >= lines) {
			flush();
		}
	}
	flush();
	return pages;
}

SongsTab::SongsTab(QWidget *parent) : QWidget(parent)
{
	const QJsonObject library = neraReadJson("songs.json").object();
	songs = library.value("songs").toArray();

	auto *layout = new QVBoxLayout(this);
	filter = new QLineEdit();
	filter->setPlaceholderText(neraText("Nera.SongSearch"));
	filter->setClearButtonEnabled(true);
	layout->addWidget(filter);

	auto *splitter = new QSplitter(Qt::Vertical);
	songList = new QListWidget();
	splitter->addWidget(songList);
	pageList = new QListWidget();
	pageList->setSpacing(2);
	splitter->addWidget(pageList);
	splitter->setStretchFactor(1, 2);
	layout->addWidget(splitter, 1);

	auto *options = new QHBoxLayout();
	options->addWidget(new QLabel(neraText("Nera.Lines")));
	linesBox = new QSpinBox();
	linesBox->setRange(1, 8);
	linesBox->setValue(library.value("lines").toInt(2));
	options->addWidget(linesBox);
	options->addStretch();
	auto *toList = button("Nera.ToList");
	options->addWidget(toList);
	layout->addLayout(options);

	auto *actions = new QHBoxLayout();
	auto *create = button("Nera.New");
	auto *change = button("Nera.Edit");
	auto *erase = button("LT.Remove");
	auto *online = button("Nera.Online");
	for (QPushButton *action : {create, change, erase, online}) {
		actions->addWidget(action);
	}
	layout->addLayout(actions);

	connect(filter, &QLineEdit::textChanged, this, [this]() { refreshSongs(); });
	connect(songList, &QListWidget::currentRowChanged, this, [this]() { showPages(); });
	connect(linesBox, &QSpinBox::valueChanged, this, [this]() {
		save();
		showPages();
	});
	const auto project = [this](QListWidgetItem *item) {
		emit projected(item->text());
	};
	connect(pageList, &QListWidget::itemClicked, this, project);
	connect(pageList, &QListWidget::itemActivated, this, project);
	connect(create, &QPushButton::clicked, this, [this]() { edit(false); });
	connect(change, &QPushButton::clicked, this, [this]() { edit(true); });
	connect(erase, &QPushButton::clicked, this, &SongsTab::remove);
	connect(online, &QPushButton::clicked, this, &SongsTab::searchOnline);
	connect(toList, &QPushButton::clicked, this, [this]() {
		const int index = currentSong();
		if (index >= 0) {
			const QJsonObject song = songs.at(index).toObject();
			emit addRequested(song.value("id").toString(), song.value("title").toString());
		}
	});

	refreshSongs();
}

void SongsTab::save() const
{
	neraWriteJson("songs.json", QJsonDocument(QJsonObject{{"lines", linesBox->value()}, {"songs", songs}}));
}

/* Lists the songs whose title or words contain the filter, by title. */
void SongsTab::refreshSongs(const QString &select)
{
	const QString keep = !select.isEmpty()		? select
			     : songList->currentItem() ? songList->currentItem()->data(Qt::UserRole).toString()
							: QString();
	const QString wanted = Bible::normalise(filter->text());

	QList<QJsonObject> found;
	for (const QJsonValue value : std::as_const(songs)) {
		const QJsonObject song = value.toObject();
		if (wanted.isEmpty() ||
		    Bible::normalise(song.value("title").toString() + QLatin1Char(' ') + song.value("lyrics").toString())
			    .contains(wanted)) {
			found.append(song);
		}
	}
	std::sort(found.begin(), found.end(), [](const QJsonObject &a, const QJsonObject &b) {
		return a.value("title").toString().localeAwareCompare(b.value("title").toString()) < 0;
	});

	songList->clear();
	for (const QJsonObject &song : std::as_const(found)) {
		auto *item = new QListWidgetItem(song.value("title").toString(), songList);
		item->setData(Qt::UserRole, song.value("id").toString());
		if (song.value("id").toString() == keep) {
			songList->setCurrentItem(item);
		}
	}
	showPages();
}

int SongsTab::currentSong() const
{
	const QListWidgetItem *item = songList->currentItem();
	if (!item) {
		return -1;
	}
	for (int i = 0; i < songs.size(); i++) {
		if (songs.at(i).toObject().value("id").toString() == item->data(Qt::UserRole).toString()) {
			return i;
		}
	}
	return -1;
}

void SongsTab::showPages()
{
	pageList->clear();
	const int index = currentSong();
	if (index >= 0) {
		pageList->addItems(
			paginate(songs.at(index).toObject().value("lyrics").toString(), linesBox->value()));
	}
}

bool SongsTab::open(const QString &id)
{
	filter->clear();
	refreshSongs(id);
	return songList->currentItem() && songList->currentItem()->data(Qt::UserRole).toString() == id;
}

void SongsTab::addSong(const QString &title, const QString &lyrics)
{
	const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	songs.append(QJsonObject{{"id", id}, {"title", title}, {"lyrics", lyrics}});
	save();
	filter->clear();
	refreshSongs(id);
}

void SongsTab::edit(bool existing)
{
	const int index = existing ? currentSong() : -1;
	if (existing && index < 0) {
		return;
	}
	const QJsonObject song = existing ? songs.at(index).toObject() : QJsonObject();

	QDialog dialog(this);
	dialog.setWindowTitle(neraText(existing ? "Nera.Edit" : "Nera.New"));
	dialog.resize(480, 560);
	auto *layout = new QVBoxLayout(&dialog);
	auto *title = new QLineEdit(song.value("title").toString());
	title->setPlaceholderText(neraText("Nera.SongTitle"));
	auto *lyrics = new QPlainTextEdit(song.value("lyrics").toString());
	lyrics->setPlaceholderText(neraText("Nera.Lyrics"));
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
	layout->addWidget(title);
	layout->addWidget(lyrics, 1);
	layout->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

	if (dialog.exec() != QDialog::Accepted || title->text().trimmed().isEmpty()) {
		return;
	}
	if (existing) {
		QJsonObject changed = song;
		changed.insert("title", title->text().trimmed());
		changed.insert("lyrics", lyrics->toPlainText());
		songs.replace(index, changed);
		save();
		refreshSongs(changed.value("id").toString());
	} else {
		addSong(title->text().trimmed(), lyrics->toPlainText());
	}
}

void SongsTab::remove()
{
	const int index = currentSong();
	if (index < 0 || QMessageBox::question(this, neraText("LT.Remove"),
					       neraText("Nera.RemoveSong")
						       .arg(songs.at(index).toObject().value("title").toString())) !=
				 QMessageBox::Yes) {
		return;
	}
	songs.removeAt(index);
	save();
	refreshSongs();
}

namespace {

/* The system's curl does the secure request: the Qt shipped with OBS has no TLS on every system. */
void curlGet(QObject *owner, const QString &url, const QList<QPair<QString, QString>> &parameters,
	     const QString &bearer, std::function<void(bool, const QByteArray &, const QString &)> done,
	     const QString &userAgent = QStringLiteral("NERA OBS plugin"))
{
	auto *process = new QProcess(owner);
	QObject::connect(process, &QProcess::finished, owner,
			 [process, done](int code, QProcess::ExitStatus) {
				 const QByteArray body = process->readAllStandardOutput();
				 const QString error = QString::fromUtf8(process->readAllStandardError()).trimmed();
				 process->deleteLater();
				 done(code == 0, body, error);
			 });
	QObject::connect(process, &QProcess::errorOccurred, owner, [process, done](QProcess::ProcessError error) {
		/* Only when curl could not be started; other failures end in finished(). */
		if (error == QProcess::FailedToStart) {
			process->deleteLater();
			done(false, QByteArray(), neraText("Nera.NoCurl"));
		}
	});
	QStringList arguments = {QStringLiteral("-sS"), QStringLiteral("-f"), QStringLiteral("-L"),
				 QStringLiteral("--max-time"), QStringLiteral("15"), QStringLiteral("-A"),
				 userAgent};
	if (!bearer.isEmpty()) {
		arguments << QStringLiteral("-H") << QStringLiteral("Authorization: Bearer ") + bearer;
	}
	arguments << QStringLiteral("-G");
	for (const auto &parameter : parameters) {
		arguments << QStringLiteral("--data-urlencode") << parameter.first + QLatin1Char('=') + parameter.second;
	}
	arguments << url;
	process->start(QStringLiteral("curl"), arguments);
}

/* Titles of the results of a web search for some words of a song, cleaned up so that they can be looked up in lrclib. */
QStringList songGuesses(const QString &html)
{
	/* DuckDuckGo's page, then Bing's. */
	static const QRegularExpression link(QStringLiteral("class=\"result__a\"[^>]*>(.*?)</a>|<h2[^>]*><a [^>]*>(.*?)</a>"),
					     QRegularExpression::DotMatchesEverythingOption);
	static const QRegularExpression tags(QStringLiteral("<[^>]*>"));
	static const QRegularExpression noise(
		QStringLiteral("\\b(lyrics|paroles|parole|traduction|translation|lyric video|video|official|officiel|clip|"
			       "genius|musixmatch|azlyrics|paroles\\.net|chords|accords|karaoke)\\b"),
		QRegularExpression::CaseInsensitiveOption);
	static const QRegularExpression sites(QStringLiteral("\\b[\\w-]+\\.(net|com|fr|org)\\b"), QRegularExpression::CaseInsensitiveOption);
	static const QRegularExpression separators(QStringLiteral("\\s[-\\x{2013}\\x{2014}:]\\s|[()\\[\\]\"]"));

	QStringList guesses;
	auto matches = link.globalMatch(html);
	while (matches.hasNext() && guesses.size() < 6) {
		const QRegularExpressionMatch found = matches.next();
		QString title = found.captured(1).isEmpty() ? found.captured(2) : found.captured(1);
		title.remove(tags);
		title.replace(QStringLiteral("&amp;"), QStringLiteral("&"))
			.replace(QStringLiteral("&#x27;"), QStringLiteral("'"))
			.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
		/* "Artist - Song Lyrics | Genius Lyrics": keep what is before the site name. */
		title = title.section(QLatin1Char('|'), 0, 0);
		title.remove(sites);
		title.remove(noise);
		title.replace(separators, QStringLiteral(" "));
		title = title.simplified();
		if (title.size() >= 3 && !guesses.contains(title, Qt::CaseInsensitive)) {
			guesses.append(title);
		}
	}
	return guesses;
}

} // namespace

/* Searches lrclib.net (titles and artists, the service Bible Song Pro uses) and,
 * for words of the song, a web search whose results are looked up in lrclib. No key needed. */
void SongsTab::searchOnline()
{
	QDialog dialog(this);
	dialog.setWindowTitle(neraText("Nera.Online"));
	dialog.resize(520, 640);
	auto *layout = new QVBoxLayout(&dialog);
	auto *row = new QHBoxLayout();
	auto *query = new QLineEdit(filter->text());
	query->setPlaceholderText(neraText("Nera.OnlineQuery"));
	auto *go = button("Nera.Find");
	row->addWidget(query, 1);
	row->addWidget(go);
	auto *results = new QListWidget();
	auto *lyrics = new QPlainTextEdit();
	lyrics->setReadOnly(true);
	auto *state = new QLabel();
	state->setWordWrap(true);
	auto *import = button("Nera.AddSong");
	layout->addLayout(row);
	layout->addWidget(results, 1);
	layout->addWidget(lyrics, 1);
	layout->addWidget(state);
	layout->addWidget(import);

	const QPointer<QListWidget> list(results);
	const QPointer<QLabel> label(state);
	const QPointer<QPlainTextEdit> view(lyrics);

	/* Titles already listed, whatever their source. */
	const auto seen = std::make_shared<QSet<QString>>();
	const auto addItem = [list, seen](const QString &title, const QString &artist, const QString &words) {
		const QString id = Bible::normalise(title + QLatin1Char(' ') + artist);
		if (!list || seen->contains(id)) {
			return;
		}
		seen->insert(id);
		auto *item = new QListWidgetItem(QStringLiteral("%1 : %2").arg(title, artist), list);
		item->setData(Qt::UserRole, title);
		item->setData(Qt::UserRole + 1, words);
		item->setData(Qt::UserRole + 2, artist);
	};

	const auto generation = std::make_shared<int>(0);
	const auto search = [this, query, results, lyrics, state, list, label, seen, addItem, generation]() {
		const QString words = query->text().trimmed();
		if (words.size() < 3) {
			return;
		}
		const int mine = ++*generation; /* answers of an older search are ignored */
		results->clear();
		lyrics->clear();
		seen->clear();
		state->setText(neraText("Nera.Searching"));
		const auto pending = std::make_shared<int>(2); /* lrclib, web search */
		const auto failure = std::make_shared<QString>();
		const auto finish = [list, label, pending, failure, generation, mine]() {
			if (*generation != mine || --*pending > 0 || !list || !label) {
				return;
			}
			if (!failure->isEmpty() && list->count() == 0) {
				label->setText(neraText("Nera.NetworkError") + QLatin1Char('\n') + *failure);
			} else {
				label->setText(neraText("Nera.Results").arg(list->count()));
			}
		};
		/* Songs of lrclib that match words of the title or artist; shows them as they come. */
		const auto lookUp = [this, addItem, generation, mine](const QString &text, int most,
								      const std::function<void()> &done) {
			curlGet(this, QStringLiteral("https://lrclib.net/api/search"), {{QStringLiteral("q"), text}}, QString(),
				[addItem, most, done, generation, mine](bool ok, const QByteArray &body, const QString &) {
					if (*generation != mine) {
						return;
					}
					if (ok) {
						int added = 0;
						for (const QJsonValue value : QJsonDocument::fromJson(body).array()) {
							const QJsonObject song = value.toObject();
							const QString lyricsText = song.value("plainLyrics").toString();
							if (!lyricsText.isEmpty() && added < most) {
								addItem(song.value("trackName").toString(),
									song.value("artistName").toString(), lyricsText);
								added++;
							}
						}
					}
					done();
				});
		};

		lookUp(words, 30, [finish, failure]() { finish(); });
		/* The words of a song are not searchable in lrclib: ask the web which songs they belong to.
		 * DuckDuckGo first, Bing when it gives nothing. */
		const QString browser = QStringLiteral("Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 "
						       "(KHTML, like Gecko) Version/17.0 Safari/605.1.15");
		const QString question = QStringLiteral("paroles ") + words + QStringLiteral(" chant");
		const auto useGuesses = [lookUp, finish, pending](const QStringList &guesses) {
			*pending += static_cast<int>(guesses.size());
			for (const QString &guess : guesses) {
				lookUp(guess, 2, [finish]() { finish(); });
			}
			finish();
		};
		curlGet(
			this, QStringLiteral("https://html.duckduckgo.com/html/"), {{QStringLiteral("q"), question}}, QString(),
			[this, useGuesses, failure, finish, generation, mine, question, browser](bool ok, const QByteArray &body,
												  const QString &error) {
				if (*generation != mine) {
					return;
				}
				const QStringList guesses = ok ? songGuesses(QString::fromUtf8(body)) : QStringList();
				if (!guesses.isEmpty()) {
					useGuesses(guesses);
					return;
				}
				curlGet(
					this, QStringLiteral("https://www.bing.com/search"),
					{{QStringLiteral("q"), question}, {QStringLiteral("setlang"), QStringLiteral("fr")}}, QString(),
					[useGuesses, failure, finish, generation, mine, ok, error](bool bingOk, const QByteArray &page,
												   const QString &bingError) {
						if (*generation != mine) {
							return;
						}
						if (!bingOk && !ok) {
							*failure = error.isEmpty() ? bingError : error;
						}
						useGuesses(bingOk ? songGuesses(QString::fromUtf8(page)) : QStringList());
					},
					browser);
			},
			browser);
	};

	/* Suggestions appear while typing, a short pause after the last key. */
	auto *typing = new QTimer(&dialog);
	typing->setSingleShot(true);
	typing->setInterval(700);

	/* A suggestion has no words yet: they are fetched when it is selected. */
	const auto select = [this, lyrics, view, label](QListWidgetItem *item) {
		lyrics->setPlainText(item ? item->data(Qt::UserRole + 1).toString() : QString());
		if (!item || !item->data(Qt::UserRole + 1).toString().isEmpty()) {
			return;
		}
		const QString title = item->data(Qt::UserRole).toString();
		const QString artist = item->data(Qt::UserRole + 2).toString();
		lyrics->setPlainText(neraText("Nera.Searching"));
		const QPointer<QListWidget> owner(item->listWidget());
		curlGet(this, QStringLiteral("https://lrclib.net/api/search"),
			{{QStringLiteral("track_name"), title}, {QStringLiteral("artist_name"), artist}}, QString(),
			[owner, view, label, title, artist](bool ok, const QByteArray &body, const QString &error) {
				if (!owner || !view) {
					return;
				}
				QString found;
				if (ok) {
					for (const QJsonValue value : QJsonDocument::fromJson(body).array()) {
						found = value.toObject().value("plainLyrics").toString();
						if (!found.isEmpty()) {
							break;
						}
					}
				}
				/* Find the item again: the list may have changed meanwhile. */
				for (int i = 0; i < owner->count(); i++) {
					QListWidgetItem *entry = owner->item(i);
					if (entry->data(Qt::UserRole).toString() == title &&
					    entry->data(Qt::UserRole + 2).toString() == artist) {
						entry->setData(Qt::UserRole + 1, found);
						if (owner->currentItem() == entry) {
							view->setPlainText(found.isEmpty() ? (ok ? neraText("Nera.NoLyrics") : error)
											  : found);
						}
					}
				}
			});
	};

	const auto add = [this, results, state]() {
		const QListWidgetItem *item = results->currentItem();
		if (!item) {
			return;
		}
		const QString words = item->data(Qt::UserRole + 1).toString();
		if (words.isEmpty()) {
			state->setText(neraText("Nera.NoLyrics"));
			return;
		}
		addSong(item->data(Qt::UserRole).toString(), words);
		state->setText(neraText("Nera.SongAdded"));
	};
	connect(typing, &QTimer::timeout, &dialog, search);
	connect(query, &QLineEdit::textChanged, &dialog, [typing]() { typing->start(); });
	connect(go, &QPushButton::clicked, &dialog, search);
	connect(query, &QLineEdit::returnPressed, &dialog, search);
	connect(results, &QListWidget::currentItemChanged, &dialog, select);
	connect(import, &QPushButton::clicked, &dialog, add);
	query->setFocus();
	dialog.exec();
}
