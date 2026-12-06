#include "nera-songs.hpp"
#include "nera-common.hpp"
#include "bible.hpp"

#include <QBoxLayout>
#include <QDialog>
#include <QDialogButtonBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QSplitter>
#include <QUuid>

#include <algorithm>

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

/* Searches lrclib.net, the service Bible Song Pro uses. */
void SongsTab::searchOnline()
{
	QDialog dialog(this);
	dialog.setWindowTitle(neraText("Nera.Online"));
	dialog.resize(520, 600);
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

	const auto search = [this, query, results, lyrics, state]() {
		if (query->text().trimmed().isEmpty()) {
			return;
		}
		results->clear();
		lyrics->clear();
		state->setText(neraText("Nera.Searching"));

		/* The system's curl does the secure request: the Qt shipped with OBS has no TLS on every system. */
		auto *process = new QProcess(this);
		const QPointer<QListWidget> list(results);
		const QPointer<QLabel> label(state);
		connect(process, &QProcess::finished, this, [process, list, label](int code, QProcess::ExitStatus) {
			process->deleteLater();
			if (!list || !label) {
				return;
			}
			if (code != 0) {
				label->setText(neraText("Nera.NetworkError") + QLatin1Char('\n') +
					       QString::fromUtf8(process->readAllStandardError()).trimmed());
				return;
			}
			const QByteArray body = process->readAllStandardOutput();
			const QJsonArray found = QJsonDocument::fromJson(body).array();
			for (const QJsonValue value : found) {
				const QJsonObject song = value.toObject();
				const QString words = song.value("plainLyrics").toString();
				if (words.isEmpty()) {
					continue;
				}
				auto *item = new QListWidgetItem(
					QStringLiteral("%1 : %2").arg(song.value("trackName").toString(),
								      song.value("artistName").toString()),
					list);
				item->setData(Qt::UserRole, song.value("trackName").toString());
				item->setData(Qt::UserRole + 1, words);
			}
			label->setText(neraText("Nera.Results").arg(list->count()));
		});
		connect(process, &QProcess::errorOccurred, this, [process, label](QProcess::ProcessError error) {
			/* Only when curl could not be started; other failures end in finished(). */
			if (error == QProcess::FailedToStart && label) {
				label->setText(neraText("Nera.NoCurl"));
				process->deleteLater();
			}
		});
		process->start(QStringLiteral("curl"), {QStringLiteral("-sS"), QStringLiteral("-f"), QStringLiteral("-L"),
							QStringLiteral("--max-time"), QStringLiteral("15"),
							QStringLiteral("-A"), QStringLiteral("NERA OBS plugin"),
							QStringLiteral("-G"), QStringLiteral("--data-urlencode"),
							QStringLiteral("q=") + query->text().trimmed(),
							QStringLiteral("https://lrclib.net/api/search")});
	};
	const auto add = [this, results, state]() {
		if (const QListWidgetItem *item = results->currentItem()) {
			addSong(item->data(Qt::UserRole).toString(), item->data(Qt::UserRole + 1).toString());
			state->setText(neraText("Nera.SongAdded"));
		}
	};
	connect(go, &QPushButton::clicked, &dialog, search);
	connect(query, &QLineEdit::returnPressed, &dialog, search);
	connect(results, &QListWidget::currentItemChanged, &dialog, [lyrics](QListWidgetItem *item) {
		lyrics->setPlainText(item ? item->data(Qt::UserRole + 1).toString() : QString());
	});
	connect(import, &QPushButton::clicked, &dialog, add);
	query->setFocus();
	dialog.exec();
}
