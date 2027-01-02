#include "nera-dock.hpp"
#include "nera-backup.hpp"
#include "browser-event.hpp"
#include "lt-editor.hpp"
#include "nera-common.hpp"
#include "nera-extras.hpp"
#include "nera-songs.hpp"
#include "nera-voice.hpp"
#include "stage-scene.hpp"

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <graphics/vec2.h>

#include <QBoxLayout>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QLabel>
#include <QScrollArea>
#include <QToolButton>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QUrl>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextEdit>
#include <algorithm>

#include <cstring>

namespace {

const int MAX_RESULTS = 300;

QString tr_(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

QString configPath(const char *relative)
{
	char *path = obs_module_config_path(relative);
	const QString result = QString::fromUtf8(path ? path : "");
	bfree(path);
	return result;
}

QString bibleFolder()
{
	const QString folder = configPath("bibles");
	QDir().mkpath(folder);
	return folder;
}

QString lastBibleFile()
{
	QFile file(configPath("bible.txt"));
	return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).trimmed() : QString();
}

struct Outgoing {
	QJsonObject screenStyle; /* full screen */
	QJsonObject bandStyle;   /* lower third */
	QByteArray ndiName;
	const char *event;
	QJsonObject detail;
	bool projection;
};

bool isNeraSource(obs_source_t *source)
{
	if (strcmp(obs_source_get_unversioned_id(source), "browser_source") != 0) {
		return false;
	}
	OBSDataAutoRelease settings = obs_source_get_settings(source);
	const QString file = QString::fromUtf8(obs_data_get_string(settings, "local_file"));
	return obs_data_get_bool(settings, "is_local_file") &&
	       (file.endsWith(QLatin1String("nera-screen.html")) ||
		file.endsWith(QLatin1String("nera-lower-thirds.html")) || file.endsWith(QLatin1String("nera-stage.html")));
}

/* The theme pads the items, which the default size hint underestimates for
 * wrapped text: the last line of a verse would be cut off. */
class VerseDelegate : public QStyledItemDelegate {
public:
	explicit VerseDelegate(QListWidget *view) : QStyledItemDelegate(view), list(view) {}

	QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
	{
		const int width = qMax(80, list->viewport()->width() - 36);
		const QRect text = option.fontMetrics.boundingRect(QRect(0, 0, width, 100000), Qt::TextWordWrap,
								   index.data().toString());
		return QSize(width, text.height() + 16);
	}

private:
	QListWidget *list;
};

} // namespace

/* One value of options.json, changed without losing the others. */
static void saveOption(const char *key, const QJsonValue &value)
{
	QJsonObject options = neraReadJson("options.json").object();
	options[QString::fromUtf8(key)] = value;
	neraWriteJson("options.json", QJsonDocument(options));
}

static QString highlightColorName()
{
	const QString name = neraReadJson("options.json").object().value("highlightColor").toString();
	return QColor(name).isValid() ? name : QStringLiteral("#f1dc8c");
}

/* Dark text on a light highlight, light text on a dark one. */
static QColor highlightTextColor(const QColor &back)
{
	return back.lightness() > 140 ? QColor(31, 31, 31) : QColor(255, 255, 255);
}

NeraDock::NeraDock(QWidget *parent) : QWidget(parent)
{
	/* Everything sits in a scroll area, so that the panel stays usable on a small screen. */
	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	auto *content = new QWidget();
	scroll->setWidget(content);
	auto *root = new QVBoxLayout(this);
	root->setContentsMargins(0, 0, 0, 0);
	root->addWidget(scroll);

	auto *outer = new QVBoxLayout(content);
	tabs = new QTabWidget();
	outer->addWidget(tabs, 1);

	auto *biblePage = new QWidget();
	auto *layout = new QVBoxLayout(biblePage);

	auto *top = new QHBoxLayout();
	bibleBox = new QComboBox();
	auto *import = new QPushButton(tr_("Nera.Import"));
	top->addWidget(bibleBox, 1);
	top->addWidget(import);
	layout->addLayout(top);
	versionBox = new QCheckBox(tr_("Nera.ShowVersion"));
	versionBox->setChecked(neraReadJson("options.json").object().value("showVersion").toBool(false));
	layout->addWidget(versionBox);
	connect(versionBox, &QCheckBox::toggled, this, [this](bool on) {
		saveOption("showVersion", on);
		/* What is on the screen follows at once. */
		if (!onAir.isEmpty() && !songOnAir && !pending) {
			QString reference = onAir.value("reference").toString();
			const qsizetype cut = reference.indexOf(QStringLiteral(" ("));
			if (cut > 0) {
				reference.truncate(cut);
			}
			put(onAir.value("text").toString(), reference + versionSuffix(currentVersion()));
		}
	});

	queryEdit = new QLineEdit();
	queryEdit->setPlaceholderText(tr_("Nera.Search"));
	queryEdit->setClearButtonEnabled(true);
	layout->addWidget(queryEdit);

	auto *position = new QHBoxLayout();
	bookBox = new QComboBox();
	chapterBox = new QSpinBox();
	chapterBox->setRange(1, 1);
	position->addWidget(bookBox, 1);
	position->addWidget(chapterBox);
	layout->addLayout(position);

	/* Bible references said aloud: suggested, never shown by themselves. */
	voice = new VoiceEngine(this);
	auto *listen = new QHBoxLayout();
	listenButton = new QPushButton(tr_("Nera.VoiceListen"));
	listenButton->setCheckable(true);
	auto *voiceSettings = new QPushButton(tr_("Nera.VoiceSettings"));
	voiceStatus = new QLabel();
	voiceStatus->setStyleSheet(QStringLiteral("color: #9aa0ab;"));
	voiceStatus->setWordWrap(true);
	listen->addWidget(listenButton);
	listen->addWidget(voiceSettings);
	listen->addWidget(voiceStatus, 1);
	layout->addLayout(listen);
	/* Built without the speech recognition: nothing to show. */
	if (!VoiceEngine::available()) {
		listenButton->hide();
		voiceSettings->hide();
		voiceStatus->hide();
	}
	suggestionBar = new QWidget();
	suggestionBar->setStyleSheet(QStringLiteral("QWidget#bar { border: 1px solid #5a8dee; border-radius: 8px; }"));
	suggestionBar->setObjectName(QStringLiteral("bar"));
	auto *suggestionRow = new QHBoxLayout(suggestionBar);
	suggestionLabel = new QLabel();
	suggestionLabel->setWordWrap(true);
	auto *accept = new QPushButton(tr_("Nera.VoiceShow"));
	auto *ignore = new QPushButton(tr_("Nera.VoiceIgnore"));
	suggestionRow->addWidget(suggestionLabel, 1);
	suggestionRow->addWidget(accept);
	suggestionRow->addWidget(ignore);
	suggestionBar->hide();
	layout->addWidget(suggestionBar);
	suggestionTimer = new QTimer(this);
	suggestionTimer->setSingleShot(true);
	suggestionTimer->setInterval(60000);
	connect(suggestionTimer, &QTimer::timeout, suggestionBar, &QWidget::hide);
	connect(accept, &QPushButton::clicked, this, &NeraDock::acceptSuggestion);
	connect(ignore, &QPushButton::clicked, this, [this]() {
		suggestionBar->hide();
		suggestionTimer->stop();
	});
	connect(listenButton, &QPushButton::toggled, this, &NeraDock::toggleListening);
	connect(voiceSettings, &QPushButton::clicked, this, [this]() { neraShowVoiceSettings(this, voice); });
	connect(voice, &VoiceEngine::suggestion, this, &NeraDock::showSuggestion);
	connect(voice, &VoiceEngine::status, voiceStatus, &QLabel::setText);
	connect(voice, &VoiceEngine::heard, this, [this](const QString &text) {
		voiceStatus->setText(tr_("Nera.VoiceHeard") + QStringLiteral(" « ") + text.left(80) + QStringLiteral(" »"));
	});

	info = new QLabel();
	info->setWordWrap(true);
	backButton = new QPushButton(tr_("Nera.BackToResults"));
	backButton->hide();
	auto *infoRow = new QHBoxLayout();
	infoRow->addWidget(info, 1);
	infoRow->addWidget(backButton);
	layout->addLayout(infoRow);
	connect(backButton, &QPushButton::clicked, this, [this]() {
		backButton->hide();
		showResults(lastFound);
	});

	list = new QListWidget();
	list->setWordWrap(true);
	list->setTextElideMode(Qt::ElideNone);
	list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	list->setResizeMode(QListView::Adjust);
	list->setItemDelegate(new VerseDelegate(list));
	layout->addWidget(list, 1);
	auto *toList = new QPushButton(neraText("Nera.ToList"));
	layout->addWidget(toList);

	songs = new SongsTab();
	setList = new SetList();
	stylePanel = new StylePanel();
	tabs->addTab(biblePage, neraText("Nera.TabBible"));
	tabs->addTab(songs, neraText("Nera.TabSongs"));
	tabs->addTab(setList, neraText("Nera.TabList"));
	tabs->addTab(stylePanel, neraText("Nera.TabStyle"));

	connect(toList, &QPushButton::clicked, this, &NeraDock::addVerseToList);
	connect(songs, &SongsTab::projected, this, [this](const QString &text) { put(text, QString(), true); });
	connect(songs, &SongsTab::addRequested, this, [this](const QString &id, const QString &title) {
		setList->add({{"type", "song"}, {"id", id}, {"title", title}});
	});
	connect(setList, &SetList::chosen, this, &NeraDock::openEntry);
	connect(stylePanel, &StylePanel::changed, this, [this]() {
		send();
		resend.start();
	});

	view = new QTextEdit();
	view->setReadOnly(true);
	view->setMaximumHeight(90);
	view->setPlaceholderText(tr_("Nera.OnAir"));
	outer->addWidget(view);

	nextLabel = new QLabel();
	nextLabel->setWordWrap(true);
	nextLabel->setStyleSheet(
		QStringLiteral("color: %1; font-size: 15px; padding: 8px 10px; border: 1px solid %1; border-radius: 8px;")
			.arg(QStringLiteral("#9099a8")));
	nextLabel->hide();
	outer->addWidget(nextLabel);

	auto *previewRow = new QHBoxLayout();
	previewBox = new QCheckBox(tr_("Nera.Preview"));
	goButton = new QPushButton(tr_("Nera.Go"));
	goButton->setEnabled(false);
	previewRow->addWidget(previewBox);
	previewRow->addStretch();
	previewRow->addWidget(goButton);
	outer->addLayout(previewRow);

	auto *bottom = new QHBoxLayout();
	auto *add = new QPushButton(tr_("Nera.Add"));
	connect(add, &QPushButton::clicked, this, [this]() { addToScene(false); });
	auto *clear = new QPushButton(tr_("Nera.Clear"));
	bottom->addWidget(add);
	auto *highlight = new QPushButton(tr_("Nera.Highlight"));
	auto *highlightColor = new QToolButton();
	highlightColor->setToolTip(tr_("Nera.HighlightColor"));
	highlightColor->setFixedSize(28, 28);
	const auto paintSwatch = [highlightColor]() {
		highlightColor->setStyleSheet(QStringLiteral("QToolButton { background: %1; border: 1px solid #5a6270; border-radius: 6px; }")
						      .arg(highlightColorName()));
	};
	paintSwatch();
	connect(highlightColor, &QToolButton::clicked, this, [this, paintSwatch]() {
		const QColor chosen = QColorDialog::getColor(QColor(highlightColorName()), this, tr_("Nera.HighlightColor"));
		if (!chosen.isValid()) {
			return;
		}
		saveOption("highlightColor", chosen.name());
		paintSwatch();
		showOnAir();
		if (!pending && !live.isEmpty()) {
			send();
		}
	});
	auto *ndi = new QPushButton(tr_("Nera.Ndi"));
	bottom->addWidget(highlight);
	bottom->addWidget(highlightColor);
	bottom->addWidget(ndi);
	bottom->addStretch();
	bottom->addWidget(clear);
	auto *help = new QToolButton();
	help->setText(tr_("Nera.HelpShort"));
	help->setToolTip(tr_("Nera.HelpTitle"));
	help->setAutoRaise(true);
	connect(help, &QToolButton::clicked, this, [this]() { neraShowHelp(this); });
	tabs->setCornerWidget(help, Qt::TopRightCorner);
	outer->addLayout(bottom);

	connect(import, &QPushButton::clicked, this, &NeraDock::importBible);
	connect(bibleBox, &QComboBox::currentIndexChanged, this,
		[this]() { loadBible(bibleBox->currentData().toString()); });
	connect(bookBox, &QComboBox::currentIndexChanged, this, [this](int index) {
		if (index < 0 || index >= bible.books().size()) {
			return;
		}
		const QSignalBlocker block(chapterBox);
		chapterBox->setRange(1, qMax(1, bible.books().at(index).chapters));
		chapterBox->setValue(1);
		showChapter();
	});
	connect(chapterBox, &QSpinBox::valueChanged, this, [this]() { showChapter(); });
	connect(queryEdit, &QLineEdit::textChanged, this, [this]() { typing.start(); });
	connect(queryEdit, &QLineEdit::returnPressed, this, &NeraDock::querySubmitted);
	connect(list, &QListWidget::itemClicked, this, &NeraDock::project);
	/* Enter on the keyboard; a double click also arrives here, harmlessly. */
	connect(list, &QListWidget::itemActivated, this, &NeraDock::project);
	connect(clear, &QPushButton::clicked, this, &NeraDock::clearOutput);
	connect(highlight, &QPushButton::clicked, this, &NeraDock::toggleHighlight);
	connect(goButton, &QPushButton::clicked, this, &NeraDock::go);
	connect(ndi, &QPushButton::clicked, this, &NeraDock::enableNdi);
	connect(previewBox, &QCheckBox::toggled, this, [this](bool on) {
		/* Leaving preview mode puts what is waiting on screen. */
		if (!on && pending) {
			go();
		}
	});

	typing.setSingleShot(true);
	typing.setInterval(250);
	connect(&typing, &QTimer::timeout, this, &NeraDock::queryChanged);

	/* A source added or reloaded later gets what is on air within a second. */
	resend.setInterval(1000);
	connect(&resend, &QTimer::timeout, this, &NeraDock::send);

	refreshBibleList(lastBibleFile());
	resend.start();
}

/* Sends the NERA source over NDI with DistroAV's "Dedicated NDI Output" filter (the alpha channel is kept).
 * The filter is found by looking at the filters OBS knows, so nothing depends on DistroAV's inner names. */
void NeraDock::enableNdi()
{
	const char *filterId = nullptr;
	const char *id = nullptr;
	for (size_t i = 0; obs_enum_filter_types(i, &id); i++) {
		const QString name = QString::fromUtf8(id).toLower();
		if (name.contains(QLatin1String("ndi")) && !name.contains(QLatin1String("audio"))) {
			filterId = id;
			break;
		}
	}
	if (!filterId) {
		info->setText(tr_("Nera.NdiMissing"));
		return;
	}
	/* The NDI output has a source of its own, so that it can differ from what the projector shows. */
	const QByteArray sourceName = tr_("Nera.NdiSource").toUtf8();
	OBSSourceAutoRelease source = obs_get_source_by_name(sourceName.constData());
	if (!source) {
		char *page = obs_module_file("web/nera-screen.html");
		if (!page) {
			return;
		}
		OBSDataAutoRelease created = obs_data_create();
		obs_data_set_bool(created, "is_local_file", true);
		obs_data_set_string(created, "local_file", page);
		obs_data_set_int(created, "width", 1920);
		obs_data_set_int(created, "height", 1080);
		bfree(page);
		source = obs_source_create("browser_source", sourceName.constData(), created, nullptr);
		if (!source) {
			info->setText(tr_("LT.NoBrowser"));
			return;
		}
	}
	bool already = false;
	obs_source_enum_filters(
		source,
		[](obs_source_t *, obs_source_t *filter, void *param) {
			const QString name = QString::fromUtf8(obs_source_get_id(filter)).toLower();
			if (name.contains(QLatin1String("ndi")) && !name.contains(QLatin1String("audio"))) {
				*static_cast<bool *>(param) = true;
			}
		},
		&already);
	if (already) {
		info->setText(tr_("Nera.NdiAlready"));
		return;
	}
	OBSDataAutoRelease settings = obs_data_create();
	OBSSourceAutoRelease filter = obs_source_create(filterId, "NERA NDI", settings, nullptr);
	if (filter) {
		obs_source_filter_add(source, filter);
		info->setText(tr_("Nera.NdiDone"));
		holdNdi();
	}
}

void NeraDock::setProjection(bool enabled)
{
	projection = enabled;
	stylePanel->setMode(enabled);
	send();
}

/* DistroAV only sends a source that is drawn. The NDI source is in no scene, so a view of its own draws it:
 * it then moves whatever scene the program shows. */
void NeraDock::holdNdi()
{
	if (ndiView) {
		return;
	}
	const QByteArray name = tr_("Nera.NdiSource").toUtf8();
	OBSSourceAutoRelease source = obs_get_source_by_name(name.constData());
	if (!source) {
		return;
	}
	ndiView = obs_view_create();
	obs_view_set_source(ndiView, 0, source);
	if (!obs_view_add(ndiView)) {
		obs_view_set_source(ndiView, 0, nullptr);
		obs_view_destroy(ndiView);
		ndiView = nullptr;
	}
}

void NeraDock::releaseNdi()
{
	if (ndiView) {
		obs_view_remove(ndiView);
		obs_view_set_source(ndiView, 0, nullptr);
		obs_view_destroy(ndiView);
		ndiView = nullptr;
	}
}

void NeraDock::pause()
{
	if (voice) {
		voice->stop();
	}
	releaseNdi();
	resend.stop();
}

void NeraDock::resume()
{
	holdNdi();
	resend.start();
}

void NeraDock::importBible()
{
	const QString source = QFileDialog::getOpenFileName(this, tr_("Nera.Import"), QString(),
							    QStringLiteral("XML (*.xml)"));
	if (source.isEmpty()) {
		return;
	}

	Bible check;
	QString error;
	if (!check.load(source, &error)) {
		QMessageBox::warning(this, tr_("Nera.Import"), tr_("Nera.ImportFailed") + QLatin1Char('\n') + error);
		return;
	}

	const QString fileName = QFileInfo(source).fileName();
	const QString target = QDir(bibleFolder()).filePath(fileName);
	if (QFileInfo(source) != QFileInfo(target)) {
		QFile::remove(target);
		if (!QFile::copy(source, target)) {
			QMessageBox::warning(this, tr_("Nera.Import"), tr_("Nera.CopyFailed"));
			return;
		}
	}
	refreshBibleList(fileName);
}

void NeraDock::refreshBibleList(const QString &select)
{
	{
		const QSignalBlocker block(bibleBox);
		bibleBox->clear();
		const QStringList files = QDir(bibleFolder()).entryList({QStringLiteral("*.xml")}, QDir::Files);
		for (const QString &file : files) {
			bibleBox->addItem(QFileInfo(file).completeBaseName(), file);
		}
		bibleBox->setCurrentIndex(qMax(0, bibleBox->findData(select)));
	}
	loadBible(bibleBox->currentData().toString());
}

void NeraDock::loadBible(const QString &fileName)
{
	if (fileName.isEmpty()) {
		info->setText(tr_("Nera.NoBible"));
		return;
	}

	QString error;
	if (!bible.load(QDir(bibleFolder()).filePath(fileName), &error)) {
		info->setText(tr_("Nera.ImportFailed"));
		return;
	}
	if (!bible.title().isEmpty()) {
		const QSignalBlocker block(bibleBox);
		bibleBox->setItemText(bibleBox->currentIndex(), bible.title());
	}

	QFile last(configPath("bible.txt"));
	if (last.open(QIODevice::WriteOnly)) {
		last.write(fileName.toUtf8());
	}

	{
		const QSignalBlocker blockBook(bookBox);
		const QSignalBlocker blockChapter(chapterBox);
		bookBox->clear();
		for (const Bible::Book &book : bible.books()) {
			bookBox->addItem(book.name);
		}
		chapterBox->setRange(1, qMax(1, bible.books().first().chapters));
		chapterBox->setValue(1);
	}
	showChapter();
}

void NeraDock::showChapter(int selectVerse)
{
	const int index = bookBox->currentIndex();
	if (index < 0 || index >= bible.books().size()) {
		return;
	}
	searching = false;
	backButton->hide();
	info->clear();
	list->clear();

	const Bible::Book &book = bible.books().at(index);
	for (int i = book.first; i < book.first + book.count; i++) {
		const Bible::Verse &verse = bible.verses().at(i);
		if (verse.chapter != chapterBox->value()) {
			continue;
		}
		auto *item = new QListWidgetItem(QStringLiteral("%1  %2").arg(verse.number).arg(verse.text), list);
		item->setData(Qt::UserRole, i);
		if (i == selectVerse) {
			list->setCurrentItem(item);
		}
	}
	if (list->currentItem()) {
		list->scrollToItem(list->currentItem(), QAbstractItemView::PositionAtCenter);
	} else {
		list->scrollToTop();
	}
}

void NeraDock::showResults(const QList<int> &found)
{
	searching = true;
	lastFound = found;
	backButton->hide();
	list->clear();
	for (const int i : found) {
		const Bible::Verse &verse = bible.verses().at(i);
		auto *item = new QListWidgetItem(bible.reference(verse) + QLatin1Char('\n') + verse.text, list);
		item->setData(Qt::UserRole, i);
	}
	const QString count = found.size() >= MAX_RESULTS ? QStringLiteral("%1+").arg(MAX_RESULTS)
							  : QString::number(found.size());
	info->setText(tr_("Nera.Results").arg(count));
}

/* While typing: search the words. A reference waits for Enter. */
void NeraDock::queryChanged()
{
	const QString query = queryEdit->text();
	if (bible.isEmpty()) {
		return;
	}
	if (bible.findReference(query) < 0 && Bible::normalise(query).size() >= 3) {
		showResults(bible.search(query, MAX_RESULTS));
	} else if (searching) {
		showChapter();
	}
}

void NeraDock::toggleListening(bool on)
{
	if (!on) {
		voice->stop();
		voiceStatus->clear();
		return;
	}
	QString error;
	if (!voice->start(neraVoiceSource(), neraVoiceModel(), error)) {
		{
			const QSignalBlocker block(listenButton);
			listenButton->setChecked(false);
		}
		voiceStatus->setText(error);
		neraShowVoiceSettings(this, voice);
	}
}

void NeraDock::showSuggestion(int book, int chapter, int verse, const QString &heard)
{
	const int index = bible.findVerse(book, chapter, verse);
	if (index < 0) {
		return; /* this Bible has no such verse */
	}
	suggestedVerse = index;
	suggestedWhole = verse == 0 && !(bible.books().at(bible.verses().at(index).book).chapters == 1);
	QString reference = bible.reference(bible.verses().at(index));
	if (suggestedWhole) {
		reference = reference.section(QLatin1Char(':'), 0, 0);
	}
	suggestionLabel->setText(QStringLiteral("<b>%1</b><br><span style=\"color:#9aa0ab\">%2 « %3 »</span>")
					 .arg(reference.toHtmlEscaped(), tr_("Nera.VoiceHeard").toHtmlEscaped(),
					      heard.left(90).toHtmlEscaped()));
	suggestionBar->show();
	suggestionTimer->start();
}

/* The operator agrees: the verse is shown in its chapter, and projected. */
void NeraDock::acceptSuggestion()
{
	suggestionBar->hide();
	suggestionTimer->stop();
	if (suggestedVerse < 0 || suggestedVerse >= bible.verses().size()) {
		return;
	}
	tabs->setCurrentIndex(0);
	showContext(suggestedVerse);
	if (!suggestedWhole) {
		if (QListWidgetItem *item = list->currentItem()) {
			project(item);
		}
	}
}

/* Enter shows the verse and selects it; a second Enter projects it. */
void NeraDock::querySubmitted()
{
	typing.stop();
	if (bible.isEmpty()) {
		return;
	}
	const int found = bible.findReference(queryEdit->text());
	if (found < 0) {
		queryChanged();
		if (list->count() > 0) {
			list->setCurrentRow(0);
			list->setFocus();
		}
		return;
	}

	const Bible::Verse &verse = bible.verses().at(found);
	{
		const QSignalBlocker blockBook(bookBox);
		const QSignalBlocker blockChapter(chapterBox);
		bookBox->setCurrentIndex(verse.book);
		chapterBox->setRange(1, qMax(1, bible.books().at(verse.book).chapters));
		chapterBox->setValue(verse.chapter);
	}
	showChapter(found);
	list->setFocus();
}

QString NeraDock::currentVersion() const
{
	return bible.title().isEmpty() ? bibleBox->currentText() : bible.title();
}

QString NeraDock::versionSuffix(const QString &version) const
{
	if (!versionBox || !versionBox->isChecked() || version.isEmpty()) {
		return QString();
	}
	/* "French Louis Segond" becomes "FLS": the first letter of each word. A short name is kept as it is. */
	QString shortName;
	const QStringList words = version.split(QLatin1Char(' '), Qt::SkipEmptyParts);
	if (words.size() > 1) {
		for (const QString &word : words) {
			if (word.at(0).isLetterOrNumber()) {
				shortName += word.at(0).toUpper();
			}
		}
	} else {
		shortName = version;
	}
	return QStringLiteral(" (") + shortName + QLatin1Char(')');
}

void NeraDock::project(QListWidgetItem *item)
{
	const int index = item->data(Qt::UserRole).toInt();
	if (index < 0 || index >= bible.verses().size()) {
		return;
	}
	const Bible::Verse &verse = bible.verses().at(index);
	put(verse.text, bible.reference(verse) + versionSuffix(currentVersion()));
	/* A verse found by its words is shown in its chapter, so that the reading can go on. */
	if (searching) {
		showContext(index);
	}
}

/* Shows the chapter of a verse, with the verse selected. */
void NeraDock::showContext(int verseIndex)
{
	const Bible::Verse &verse = bible.verses().at(verseIndex);
	{
		const QSignalBlocker blockBook(bookBox);
		const QSignalBlocker blockChapter(chapterBox);
		bookBox->setCurrentIndex(verse.book);
		chapterBox->setRange(1, qMax(1, bible.books().at(verse.book).chapters));
		chapterBox->setValue(verse.chapter);
	}
	const QList<int> results = lastFound;
	showChapter(verseIndex);
	lastFound = results;
	backButton->setVisible(!results.isEmpty());
	list->setFocus();
}

/* The next verse, page of the song or entry of the list, from the list the text came from. */
QString NeraDock::nextText() const
{
	QListWidget *source = list;
	switch (tabs->currentIndex()) {
	case 1:
		source = songs->pages();
		break;
	case 2:
		source = setList->entries();
		break;
	default:
		break;
	}
	QListWidgetItem *current = source->currentItem();
	if (!current) {
		return QString();
	}
	const QListWidgetItem *item = source->item(source->row(current) + 1);
	if (!item) {
		return QString();
	}
	if (source == list) {
		const int index = item->data(Qt::UserRole).toInt();
		if (index < 0 || index >= bible.verses().size()) {
			return QString();
		}
		const Bible::Verse &verse = bible.verses().at(index);
		return bible.reference(verse) + QStringLiteral(" - ") + verse.text;
	}
	return item->text();
}

void NeraDock::put(const QString &text, const QString &reference, bool song)
{
	songOnAir = song;
	onAir = {{"text", text}, {"reference", reference}};
	const QString next = nextText();
	if (!next.isEmpty()) {
		onAir["next"] = next;
	}
	nextLabel->setVisible(!next.isEmpty());
	nextLabel->setText(tr_("Nera.Next") + QLatin1Char(' ') + QFontMetrics(nextLabel->font()).elidedText(
									     QString(next).replace(QLatin1Char('\n'), QLatin1Char(' ')),
									     Qt::ElideRight, 4 * qMax(200, nextLabel->width())));
	marks.clear();
	showOnAir();
	pending = previewBox->isChecked();
	goButton->setEnabled(pending);
	if (!pending) {
		go();
	}
}

/* Puts the text of the box on the screen. */
void NeraDock::go()
{
	live = onAir;
	pending = false;
	goButton->setEnabled(false);
	cleared = false;
	{
		const QString reference = live.value("reference").toString();
		QString title = reference;
		if (title.isEmpty()) {
			title = songOnAir ? songs->currentTitle()
					  : live.value("text").toString().section(QLatin1Char('\n'), 0, 0).left(60);
		}
		setList->logPlayed(title);
	}
	send();
	resend.start();
}

void NeraDock::addVerseToList()
{
	const QListWidgetItem *item = list->currentItem();
	if (!item) {
		return;
	}
	const int index = item->data(Qt::UserRole).toInt();
	if (index < 0 || index >= bible.verses().size()) {
		return;
	}
	const Bible::Verse &verse = bible.verses().at(index);
	/* The text is kept, so the entry survives a change of Bible. */
	setList->add({{"type", "verse"},
		      {"title", bible.reference(verse)},
		      {"text", verse.text},
		      {"version", currentVersion()}});
}

/* A verse of the list is projected at once; a song opens on its pages. */
void NeraDock::openEntry(const QJsonObject &entry)
{
	if (entry.value("type").toString() == QLatin1String("verse")) {
		put(entry.value("text").toString(),
		    entry.value("title").toString() + versionSuffix(entry.value("version").toString()));
	} else if (songs->open(entry.value("id").toString())) {
		tabs->setCurrentWidget(songs);
	}
}

/* The list the keyboard shortcuts and the phone work on: the one of the tab on display. */
static QListWidget *activeList(const QTabWidget *tabs, QListWidget *bibleList, SongsTab *songs, SetList *setList)
{
	switch (tabs->currentIndex()) {
	case 1:
		return songs->pages();
	case 2:
		return setList->entries();
	default:
		return bibleList;
	}
}

void NeraDock::select(int row)
{
	QListWidget *target = activeList(tabs, list, songs, setList);
	if (row < 0 || row >= target->count()) {
		return;
	}
	target->setCurrentRow(row);
	if (QListWidgetItem *item = target->item(row)) {
		if (target == setList->entries()) {
			emit target->itemClicked(item);
		} else {
			emit target->itemActivated(item);
		}
	}
}

QJsonObject NeraDock::remoteSearch(const QString &query) const
{
	QJsonArray results;
	if (!bible.isEmpty() && query.trimmed().size() >= 2) {
		QList<int> found;
		int exact = bible.findReference(query);
		if (exact < 0) {
			/* only a book name ("1 Corinthiens"): its first chapter */
			const int book = bible.findBook(query);
			if (book >= 0) {
				exact = bible.findReference(bible.books().at(book).name + QStringLiteral(" 1"));
			}
		}
		if (exact >= 0) {
			/* the verse asked, and the ones after it in the chapter */
			const Bible::Verse &first = bible.verses().at(exact);
			for (int i = exact; i < bible.verses().size() && found.size() < 8; ++i) {
				const Bible::Verse &verse = bible.verses().at(i);
				if (verse.book != first.book || verse.chapter != first.chapter) {
					break;
				}
				found.append(i);
			}
		} else if (Bible::normalise(query).size() >= 3) {
			found = bible.search(query, 30);
		}
		for (const int i : found) {
			const Bible::Verse &verse = bible.verses().at(i);
			results.append(QJsonObject{{"i", i}, {"ref", bible.reference(verse)}, {"text", verse.text.left(300)}});
		}
	}
	return {{"results", results}};
}

/* The verse is shown in its chapter and projected, like a double click. */
void NeraDock::remoteOpenVerse(int index)
{
	if (index < 0 || index >= bible.verses().size()) {
		return;
	}
	tabs->setCurrentIndex(0);
	showContext(index);
	if (QListWidgetItem *item = list->currentItem()) {
		project(item);
	}
}

QJsonObject NeraDock::remoteNotes()
{
	return setList->notesState();
}

void NeraDock::remoteSaveNotes(const QString &id, const QString &text)
{
	setList->saveNotes(id, text);
}

QJsonArray NeraDock::songTitles() const
{
	return songs->titles();
}

void NeraDock::addSongFromRemote(const QString &title, const QString &lyrics)
{
	songs->addFromRemote(title, lyrics);
}

void NeraDock::step(int delta)
{
	QListWidget *target = activeList(tabs, list, songs, setList);
	const int row = qBound(0, target->currentRow() + delta, target->count() - 1);
	if (target->count() == 0 || (target->currentRow() >= 0 && row == target->currentRow())) {
		return;
	}
	select(row);
}

QJsonObject NeraDock::remoteState() const
{
	QJsonArray items;
	const QListWidget *source = activeList(tabs, list, songs, setList);
	const int count = qMin(source->count(), 300);
	for (int i = 0; i < count; ++i) {
		items.append(source->item(i)->text().left(160));
	}
	QJsonObject state = {{"text", live.value("text").toString()},
			     {"reference", live.value("reference").toString()},
			     {"next", live.value("next").toString()},
			     {"items", items},
			     {"row", source->currentRow()}};
	return state;
}

void NeraDock::clearOutput()
{
	onAir = {};
	live = {};
	pending = false;
	goButton->setEnabled(false);
	marks.clear();
	cleared = true;
	nextLabel->hide();
	showOnAir();
	send();
	resend.start();
}

/* The text on air, with highlighted words shown as on the screen. */
void NeraDock::showOnAir()
{
	view->clear();
	const QString text = onAir.value("text").toString();
	QTextCursor cursor(view->document());
	QTextCharFormat normal;
	QTextCharFormat marked;
	const QColor markBack(highlightColorName());
	marked.setBackground(markBack);
	marked.setForeground(highlightTextColor(markBack));
	int at = 0;
	auto flush = [&](int to, const QTextCharFormat &format) {
		if (to > at) {
			cursor.insertText(text.mid(at, to - at), format);
			at = to;
		}
	};
	for (const auto &range : marks) {
		flush(range.first, normal);
		flush(range.second, marked);
	}
	flush(static_cast<int>(text.size()), normal);
}

/* Select words in the box, press the button: they are highlighted on screen;
 * pressing it again on the same words removes the highlight. */
void NeraDock::toggleHighlight()
{
	const QTextCursor selection = view->textCursor();
	int from = selection.selectionStart();
	int to = selection.selectionEnd();
	const QString text = onAir.value("text").toString();
	if (text.isEmpty() || from == to) {
		return;
	}
	/* Whole words only. */
	while (from > 0 && text.at(from - 1).isLetterOrNumber() && text.at(from).isLetterOrNumber()) {
		--from;
	}
	while (to < text.size() && text.at(to).isLetterOrNumber() && text.at(to - 1).isLetterOrNumber()) {
		++to;
	}
	/* Do not start or end on a space. */
	while (from < to && text.at(from).isSpace()) {
		++from;
	}
	while (to > from && text.at(to - 1).isSpace()) {
		--to;
	}
	if (from >= to) {
		return;
	}
	QList<QPair<int, int>> kept;
	bool removed = false;
	for (const auto &range : marks) {
		if (range.second <= from || range.first >= to) {
			kept.append(range);
		} else {
			removed = true;
		}
	}
	if (!removed) {
		kept.append({from, to});
	}
	std::sort(kept.begin(), kept.end());
	marks = kept;
	/* The page reads "==" around highlighted words. */
	QString out;
	int at = 0;
	for (const auto &range : marks) {
		out += text.mid(at, range.first - at) + "==" + text.mid(range.first, range.second - range.first) + "==";
		at = range.second;
	}
	out += text.mid(at);
	onAir["marked"] = out;
	showOnAir();
	if (!pending) {
		live = onAir;
		send();
	}
}

void NeraDock::send()
{
	QJsonObject detail = live;
	if (detail.contains("marked")) {
		detail["text"] = detail.take("marked");
	}
	/* Local pictures and videos reach the page as http://absolute/<path>. */
	const auto pageUrl = [](const QString &file) {
		QString path = QUrl::fromLocalFile(file).toString().mid(7);
		if (path.size() > 2 && path.at(0) == QLatin1Char('/') && path.at(2) == QLatin1Char(':')) {
			path.remove(0, 1); /* Windows: "/C:/..." */
		}
		return QStringLiteral("http://absolute/") + path;
	};
	const auto prepare = [&](bool band) {
		QJsonObject style = stylePanel->styleFor(band, songOnAir);
		style["mode"] = band ? "live" : "projection";
		style["markColor"] = highlightColorName();
		style["markText"] = highlightTextColor(QColor(highlightColorName())).name();
		const QString image = style.value("backImage").toString();
		if (!image.isEmpty() && QFileInfo::exists(image)) {
			style["backImageUrl"] = pageUrl(image);
		}
		const QString video = style.value("backVideo").toString();
		if (!video.isEmpty() && QFileInfo::exists(video)) {
			style["backVideoUrl"] = pageUrl(video);
		}
		return style;
	};
	Outgoing out{prepare(false), prepare(true), tr_("Nera.NdiSource").toUtf8(),
		     cleared ? "nera-clear" : (live.isEmpty() ? nullptr : "nera-show"), detail, projection};
	obs_enum_sources(
		[](void *param, obs_source_t *source) {
			if (isNeraSource(source)) {
				const auto *message = static_cast<const Outgoing *>(param);
				/* The NDI source is always a lower third, whatever the mode of OBS; the other
				 * sources follow the mode: Projection is full screen, Live is the lower third. */
				OBSDataAutoRelease own = obs_source_get_settings(source);
				if (QString::fromUtf8(obs_data_get_string(own, "local_file")).endsWith(QLatin1String("nera-stage.html"))) {
					/* The stage display has its own look; it only needs the text. */
					if (message->event) {
						sendBrowserEvent(source, message->event, message->detail);
					}
					return true;
				}
				const bool ndi = message->ndiName == obs_source_get_name(source);
				const bool band = ndi || !message->projection;
				sendBrowserEvent(source, "nera-style", band ? message->bandStyle : message->screenStyle);
				/* Only the source that matches the mode shows the text. */
				OBSDataAutoRelease settings = obs_source_get_settings(source);
				/* The page nera-screen.html adapts to the mode itself; the old separate
				 * lower third page only shows in live mode. */
				const bool oldBand = QString::fromUtf8(obs_data_get_string(settings, "local_file"))
							     .endsWith(QLatin1String("nera-lower-thirds.html"));
				if (message->event && (!oldBand || band)) {
					sendBrowserEvent(source, message->event, message->detail);
				} else if (message->event) {
					sendBrowserEvent(source, "nera-clear", QJsonObject());
				}
			}
			return true;
		},
		&out);
}

/* Adds the NERA source to the scene being edited, creating it the first time. */
/* Adds NERA to the scene being edited and, from a program scene, to the stage display too:
 * one click, and each of the two has a source of its own. */
void NeraDock::addToScene(bool lowerThird)
{
	OBSSourceAutoRelease sceneSource = obs_frontend_preview_program_mode_active()
						   ? obs_frontend_get_current_preview_scene()
						   : obs_frontend_get_current_scene();
	if (!sceneSource) {
		return;
	}
	const bool here = addNeraTo(sceneSource, lowerThird);
	if (here) {
		info->setText(tr_("Nera.Added"));
	}
}

bool NeraDock::addNeraTo(obs_source_t *sceneSource, bool lowerThird)
{
	char *page = obs_module_file(lowerThird ? "web/nera-lower-thirds.html" : "web/nera-screen.html");
	if (!page) {
		return false;
	}
	const QByteArray path(page);
	bfree(page);

	obs_scene_t *scene = obs_scene_from_source(sceneSource);
	obs_video_info video = {};
	if (!scene || !obs_get_video_info(&video)) {
		return false;
	}

	const bool stage = false;
	const QString sourceName = tr_(lowerThird ? "Nera.LowerThirdSource" : "Nera.ScreenSource");
	const QByteArray name = sourceName.toUtf8();
	if (obs_scene_find_source(scene, name.constData())) {
		info->setText(tr_("Nera.AlreadyThere"));
		return false;
	}

	OBSSourceAutoRelease source = obs_get_source_by_name(name.constData());
	if (!source) {
		OBSDataAutoRelease settings = obs_data_create();
		obs_data_set_bool(settings, "is_local_file", true);
		obs_data_set_string(settings, "local_file", path.constData());
		/* The lower third is laid out in 1920x1080. */
		obs_data_set_int(settings, "width", lowerThird ? 1920 : video.base_width);
		obs_data_set_int(settings, "height", lowerThird ? 1080 : video.base_height);
		source = obs_source_create("browser_source", name.constData(), settings, nullptr);
	}
	if (!source) {
		info->setText(tr_("LT.NoBrowser"));
		return false;
	}

	obs_sceneitem_t *item = obs_scene_add(scene, source);
	if (item && lowerThird) {
		vec2 bounds;
		vec2_set(&bounds, static_cast<float>(video.base_width), static_cast<float>(video.base_height));
		obs_sceneitem_set_bounds_type(item, OBS_BOUNDS_SCALE_INNER);
		obs_sceneitem_set_bounds(item, &bounds);
	}
	if (item && stage) {
		/* On the stage display the text is a window on the lower part, under the clock. */
		vec2 bounds, position;
		vec2_set(&bounds, static_cast<float>(video.base_width) * 0.8f, static_cast<float>(video.base_height) * 0.55f);
		vec2_set(&position, static_cast<float>(video.base_width) * 0.1f, static_cast<float>(video.base_height) * 0.4f);
		obs_sceneitem_set_bounds_type(item, OBS_BOUNDS_SCALE_INNER);
		obs_sceneitem_set_bounds(item, &bounds);
		obs_sceneitem_set_pos(item, &position);
	}
	if (lowerThird) {
		/* Give the page the saved style once it has loaded. */
		QTimer::singleShot(2000, this, []() { LowerThirdsEditor::pushSavedStyle(); });
	}
	return true;
}
