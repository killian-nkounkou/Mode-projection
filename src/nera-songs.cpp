#include "nera-songs.hpp"
#include "nera-services.hpp"
#include <QDate>
#include <QLocale>
#include "nera-common.hpp"
#include "bible.hpp"

#include <QBoxLayout>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDateTime>
#include <QDir>
#include <QSaveFile>
#include <QHBoxLayout>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QStringList>
#include <QXmlStreamReader>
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

namespace {

/* Reads a song file: plain text (the name is the title), OpenLyrics or OpenSong. */
bool readSongFile(const QString &path, QString &title, QString &lyrics)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return false;
	}
	const QByteArray data = file.readAll();
	title = QFileInfo(path).completeBaseName();
	if (!path.endsWith(QLatin1String(".xml"), Qt::CaseInsensitive) &&
	    !path.endsWith(QLatin1String(".xmlx"), Qt::CaseInsensitive)) {
		lyrics = QString::fromUtf8(data).replace(QStringLiteral("\r\n"), QStringLiteral("\n")).trimmed();
		return !lyrics.isEmpty();
	}
	QXmlStreamReader xml(data);
	QStringList verses; /* OpenLyrics */
	QString block;      /* the verse being read */
	bool inVerse = false;
	QString openSong;
	while (!xml.atEnd()) {
		xml.readNext();
		const QString name = xml.name().toString();
		if (xml.isStartElement()) {
			if (name == QLatin1String("verse")) {
				inVerse = true;
				block.clear();
			} else if (name == QLatin1String("br") && inVerse) {
				block += QLatin1Char('\n');
			} else if (name == QLatin1String("title") && xml.readNext() == QXmlStreamReader::Characters &&
				   verses.isEmpty()) {
				title = xml.text().toString().trimmed();
			} else if (name == QLatin1String("lyrics") && !data.contains("<verse")) {
				openSong = xml.readElementText(); /* OpenSong: the text itself */
			}
		} else if (xml.isCharacters() && inVerse) {
			block += xml.text().toString().trimmed();
		} else if (xml.isEndElement() && name == QLatin1String("verse")) {
			verses.append(block.trimmed());
			inVerse = false;
		}
	}
	if (!verses.isEmpty()) {
		lyrics = verses.join(QStringLiteral("\n\n"));
	} else {
		QStringList lines;
		for (QString line : openSong.split(QLatin1Char('\n'))) {
			if (line.startsWith(QLatin1Char('.'))) {
				continue; /* chords */
			}
			lines.append(line.trimmed());
		}
		lyrics = lines.join(QStringLiteral("\n")).trimmed();
	}
	return !lyrics.isEmpty();
}

} // namespace

namespace {

const char *const INBOX = "NERA chants";
const char *const DONE = "Déjà importés";
constexpr qint64 MAX_SONG_FILE = 200 * 1024;
constexpr int DEFAULT_KEEP_DAYS = 30;

/* A file name made of letters and digits only. */
QString safeName(const QString &title)
{
	QString name;
	for (const QChar c : title) {
		name += (c.isLetterOrNumber() || c == QLatin1Char(' ') || c == QLatin1Char('-')) ? c : QLatin1Char('_');
	}
	name = name.trimmed().left(80);
	return name.isEmpty() ? QStringLiteral("chant") : name;
}

} // namespace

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
	lastSung = new QLabel();
	lastSung->setStyleSheet(QStringLiteral("color: #9aa0ab;"));
	layout->addWidget(lastSung);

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
	auto *import = button("Nera.ImportSongs");
	for (QPushButton *action : {create, change, erase, online, import}) {
		actions->addWidget(action);
	}
	layout->addLayout(actions);
	auto *shared = button("Nera.Shared");
	layout->addWidget(shared);
	connect(shared, &QPushButton::clicked, this, &SongsTab::syncDialog);

	/* The shared folder is looked at once a minute, and once at the start. */
	{
		const QJsonObject saved = neraReadJson("sync.json").object();
		syncFolder = saved.value("folder").toString();
		keepDays = saved.value("keepDays").toInt(DEFAULT_KEEP_DAYS);
	}
	syncTimer = new QTimer(this);
	connect(syncTimer, &QTimer::timeout, this, [this]() { syncNow(); });
	syncTimer->start(60 * 1000);
	QTimer::singleShot(4000, this, [this]() { syncNow(); });

	connect(filter, &QLineEdit::textChanged, this, [this]() { refreshSongs(); });
	connect(songList, &QListWidget::currentRowChanged, this, [this]() { showPages(); });
	connect(linesBox, &QSpinBox::valueChanged, this, [this]() {
		save();
		showPages();
	});
	const auto project = [this](QListWidgetItem *item) {
		emit projected(item->text());
		showLastSung();
	};
	connect(pageList, &QListWidget::itemClicked, this, project);
	connect(pageList, &QListWidget::itemActivated, this, project);
	connect(create, &QPushButton::clicked, this, [this]() { edit(false); });
	connect(change, &QPushButton::clicked, this, [this]() { edit(true); });
	connect(erase, &QPushButton::clicked, this, &SongsTab::remove);
	connect(online, &QPushButton::clicked, this, &SongsTab::searchOnline);
	connect(import, &QPushButton::clicked, this, [this]() {
		const QStringList files = QFileDialog::getOpenFileNames(this, neraText("Nera.ImportSongs"), QString(),
									neraText("Nera.SongFilter"));
		int count = 0;
		for (const QString &path : files) {
			QString title;
			QString lyrics;
			if (readSongFile(path, title, lyrics)) {
				addSong(title, lyrics);
				++count;
			}
		}
		if (!files.isEmpty()) {
			QMessageBox::information(this, neraText("Nera.ImportSongs"),
						 neraText("Nera.SongsImported").arg(count).arg(files.size()));
		}
	});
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
	showLastSung();
}

/* When the song was last used, so that the same ones do not come back every week. */
void SongsTab::showLastSung()
{
	const QString title = currentTitle();
	if (title.isEmpty()) {
		lastSung->clear();
		return;
	}
	const QDate date = ServiceBook::lastPlayed(title);
	if (!date.isValid()) {
		lastSung->setText(neraText("Nera.NeverSung"));
		return;
	}
	const qint64 days = date.daysTo(QDate::currentDate());
	const QString ago = days <= 0 ? neraText("Nera.Today") : neraText("Nera.DaysAgo").arg(days);
	lastSung->setText(neraText("Nera.LastSung").arg(QLocale().toString(date, QLocale::ShortFormat), ago));
}

QString SongsTab::currentTitle() const
{
	return songList->currentItem() ? songList->currentItem()->text() : QString();
}

bool SongsTab::open(const QString &id)
{
	filter->clear();
	refreshSongs(id);
	return songList->currentItem() && songList->currentItem()->data(Qt::UserRole).toString() == id;
}

bool SongsTab::hasSong(const QString &title, const QString &lyrics) const
{
	for (const QJsonValue value : songs) {
		const QJsonObject song = value.toObject();
		if (song.value("title").toString().trimmed() == title.trimmed() &&
		    song.value("lyrics").toString().trimmed() == lyrics.trimmed()) {
			return true;
		}
	}
	return false;
}

int SongsTab::syncNow()
{
	if (syncFolder.isEmpty() || !QDir(syncFolder).exists()) {
		return 0;
	}
	QDir inbox(QDir(syncFolder).filePath(QString::fromUtf8(INBOX)));
	inbox.mkpath(QStringLiteral("."));
	QDir done(inbox.filePath(QString::fromUtf8(DONE)));
	done.mkpath(QStringLiteral("."));

	int imported = 0;
	const QDateTime settled = QDateTime::currentDateTime().addSecs(-20);
	const QFileInfoList files =
		inbox.entryInfoList({QStringLiteral("*.txt"), QStringLiteral("*.xml")}, QDir::Files);
	for (const QFileInfo &info : files) {
		/* A file still being uploaded by the sync program is left for the next round. */
		if (info.size() <= 0 || info.size() > MAX_SONG_FILE || info.lastModified() > settled) {
			continue;
		}
		QString title;
		QString lyrics;
		if (readSongFile(info.absoluteFilePath(), title, lyrics) && !hasSong(title, lyrics)) {
			addFromRemote(title.left(200), lyrics.left(50000));
			++imported;
		}
		const QString target = done.filePath(info.fileName());
		QFile::remove(target);
		QFile::rename(info.absoluteFilePath(), target);
	}

	/* The folder can empty itself (7 or 30 days); 0 keeps everything. */
	const QDateTime limit = QDateTime::currentDateTime().addDays(-keepDays);
	for (const QDir &folder : {inbox, done}) {
		if (keepDays <= 0) {
			break;
		}
		for (const QFileInfo &info : folder.entryInfoList(QDir::Files)) {
			if (info.lastModified() < limit) {
				QFile::remove(info.absoluteFilePath());
			}
		}
	}
	return imported;
}

bool SongsTab::sendSelected()
{
	const int index = currentSong();
	if (index < 0 || syncFolder.isEmpty() || !QDir(syncFolder).exists()) {
		return false;
	}
	const QJsonObject song = songs.at(index).toObject();
	QDir inbox(QDir(syncFolder).filePath(QString::fromUtf8(INBOX)));
	inbox.mkpath(QStringLiteral("."));
	QSaveFile file(inbox.filePath(safeName(song.value("title").toString()) + QStringLiteral(".txt")));
	if (!file.open(QIODevice::WriteOnly)) {
		return false;
	}
	file.write(song.value("lyrics").toString().toUtf8());
	return file.commit();
}

void SongsTab::syncDialog()
{
	QDialog dialog(this);
	dialog.setWindowTitle(neraText("Nera.Shared"));
	auto *layout = new QVBoxLayout(&dialog);
	layout->setSizeConstraint(QLayout::SetFixedSize);
	layout->setSpacing(10);
	auto *intro = new QLabel(neraText("Nera.SharedIntro"));
	intro->setWordWrap(true);
	intro->setMinimumWidth(500);
	layout->addWidget(intro);

	auto *row = new QHBoxLayout();
	auto *path = new QLineEdit(syncFolder);
	path->setReadOnly(true);
	path->setPlaceholderText(neraText("Nera.SharedNone"));
	auto *choose = new QPushButton(neraText("Nera.SharedChoose"));
	row->addWidget(path, 1);
	row->addWidget(choose);
	layout->addLayout(row);

	auto *keepRow = new QHBoxLayout();
	keepRow->addWidget(new QLabel(neraText("Nera.SharedKeep")));
	auto *keep = new QComboBox();
	keep->addItem(neraText("Nera.SharedKeep7"), 7);
	keep->addItem(neraText("Nera.SharedKeep30"), 30);
	keep->addItem(neraText("Nera.SharedKeepNever"), 0);
	const int keepIndex = keep->findData(keepDays);
	keep->setCurrentIndex(keepIndex < 0 ? 1 : keepIndex);
	keepRow->addWidget(keep);
	keepRow->addStretch();
	layout->addLayout(keepRow);

	auto *state = new QLabel();
	state->setWordWrap(true);
	layout->addWidget(state);
	auto *actions = new QHBoxLayout();
	auto *fetch = new QPushButton(neraText("Nera.SharedFetch"));
	auto *send = new QPushButton(neraText("Nera.SharedSend"));
	auto *stop = new QPushButton(neraText("Nera.SharedStop"));
	actions->addWidget(fetch);
	actions->addWidget(send);
	actions->addStretch();
	actions->addWidget(stop);
	layout->addLayout(actions);
	auto *note = new QLabel(neraText("Nera.SharedNote"));
	note->setWordWrap(true);
	note->setStyleSheet(QStringLiteral("color: #8a93a3;"));
	layout->addWidget(note);

	const auto refresh = [&]() {
		const bool on = !syncFolder.isEmpty();
		fetch->setEnabled(on);
		send->setEnabled(on);
		stop->setEnabled(on);
		path->setText(syncFolder);
	};
	refresh();

	connect(choose, &QPushButton::clicked, &dialog, [&]() {
		const QString folder = QFileDialog::getExistingDirectory(&dialog, neraText("Nera.SharedChoose"), syncFolder);
		if (folder.isEmpty()) {
			return;
		}
		syncFolder = folder;
		neraWriteJson("sync.json", QJsonDocument(QJsonObject{{"folder", folder}, {"keepDays", keepDays}}));
		const int count = syncNow();
		state->setText(neraText("Nera.SharedReady").arg(count));
		refresh();
	});
	connect(keep, &QComboBox::currentIndexChanged, &dialog, [&]() {
		keepDays = keep->currentData().toInt();
		neraWriteJson("sync.json", QJsonDocument(QJsonObject{{"folder", syncFolder}, {"keepDays", keepDays}}));
	});
	connect(fetch, &QPushButton::clicked, &dialog, [&]() {
		state->setText(neraText("Nera.SharedDone").arg(syncNow()));
	});
	connect(send, &QPushButton::clicked, &dialog, [&]() {
		state->setText(neraText(sendSelected() ? "Nera.SharedSent" : "Nera.SharedNoSong"));
	});
	connect(stop, &QPushButton::clicked, &dialog, [&]() {
		syncFolder.clear();
		neraWriteJson("sync.json", QJsonDocument(QJsonObject{{"folder", QString()}, {"keepDays", keepDays}}));
		state->setText(neraText("Nera.SharedOff"));
		refresh();
	});
	dialog.exec();
}

QJsonArray SongsTab::titles() const
{
	QJsonArray result;
	for (const QJsonValue value : songs) {
		result.append(value.toObject().value("title").toString());
	}
	return result;
}

void SongsTab::addFromRemote(const QString &title, const QString &lyrics)
{
	const int index = currentSong();
	const QString keep = index >= 0 ? songs.at(index).toObject().value("id").toString() : QString();
	songs.append(QJsonObject{{"id", QUuid::createUuid().toString(QUuid::WithoutBraces)},
				 {"title", title.trimmed()},
				 {"lyrics", lyrics.trimmed()}});
	save();
	refreshSongs(keep);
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
		const int mine = ++*generation; /* the answer of an older search is ignored */
		results->clear();
		lyrics->clear();
		seen->clear();
		state->setText(neraText("Nera.Searching"));
		curlGet(this, QStringLiteral("https://lrclib.net/api/search"), {{QStringLiteral("q"), words}}, QString(),
			[addItem, list, label, generation, mine](bool ok, const QByteArray &body, const QString &error) {
				if (*generation != mine || !list || !label) {
					return;
				}
				if (!ok) {
					label->setText(neraText("Nera.NetworkError") + QLatin1Char('\n') + error);
					return;
				}
				for (const QJsonValue value : QJsonDocument::fromJson(body).array()) {
					const QJsonObject song = value.toObject();
					const QString text = song.value("plainLyrics").toString();
					if (!text.isEmpty()) {
						addItem(song.value("trackName").toString(), song.value("artistName").toString(), text);
					}
				}
				/* Words of a song cannot be searched: when the title is not found, the song is typed by hand. */
				label->setText(list->count() > 0 ? neraText("Nera.Results").arg(list->count())
								 : neraText("Nera.NotFound"));
			});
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
