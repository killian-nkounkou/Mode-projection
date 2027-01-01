#include "nera-voice.hpp"
#include "nera-common.hpp"
#include "nera-voice-parse.hpp"

#include <obs-module.h>
#include <media-io/audio-io.h>
#include <util/base.h>

#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <vector>

#ifdef NERA_VOICE
#include <whisper.h>
#endif

namespace {

[[maybe_unused]] constexpr int kWhisperRate = 16000;
[[maybe_unused]] constexpr size_t kRingSeconds = 20;
[[maybe_unused]] constexpr int kWindowSeconds = 8;      /* what the recognition reads each time */
[[maybe_unused]] constexpr float kQuiet = 0.008f;       /* below this level, nobody is talking */

QJsonObject options()
{
	return neraReadJson("options.json").object();
}

void saveOptionValue(const char *key, const QString &value)
{
	QJsonObject current = options();
	current[QLatin1String(key)] = value;
	neraWriteJson("options.json", QJsonDocument(current));
}

} // namespace

QString neraVoiceSource()
{
	return options().value("voiceSource").toString();
}

QString neraVoiceModel()
{
	const QString id = options().value("voiceModel").toString();
	for (const VoiceEngine::Model &model : VoiceEngine::models()) {
		if (model.id == id) {
			return id;
		}
	}
	return QStringLiteral("turbo");
}

VoiceEngine::VoiceEngine(QObject *parent) : QObject(parent)
{
	network = new QNetworkAccessManager(this);
}

VoiceEngine::~VoiceEngine()
{
	stop();
	cancelDownload();
}

bool VoiceEngine::available()
{
#ifdef NERA_VOICE
	return true;
#else
	return false;
#endif
}

QList<VoiceEngine::Model> VoiceEngine::models()
{
	const QString base = QStringLiteral("https://huggingface.co/ggerganov/whisper.cpp/resolve/main/");
	return {{QStringLiteral("turbo"), QStringLiteral("ggml-large-v3-turbo-q5_0.bin"),
		 base + QStringLiteral("ggml-large-v3-turbo-q5_0.bin"), 574LL * 1024 * 1024},
		{QStringLiteral("small"), QStringLiteral("ggml-small-q5_1.bin"),
		 base + QStringLiteral("ggml-small-q5_1.bin"), 181LL * 1024 * 1024}};
}

QStringList VoiceEngine::audioSources()
{
	QStringList names;
	obs_enum_sources(
		[](void *param, obs_source_t *item) {
			if (obs_source_get_output_flags(item) & OBS_SOURCE_AUDIO) {
				static_cast<QStringList *>(param)->append(QString::fromUtf8(obs_source_get_name(item)));
			}
			return true;
		},
		&names);
	names.sort(Qt::CaseInsensitive);
	return names;
}

QString VoiceEngine::modelPath(const QString &id) const
{
	for (const Model &model : models()) {
		if (model.id == id) {
			return neraConfigPath("models") + QLatin1Char('/') + model.file;
		}
	}
	return QString();
}

bool VoiceEngine::modelReady(const QString &id) const
{
	const QString path = modelPath(id);
	return !path.isEmpty() && QFileInfo::exists(path);
}

void VoiceEngine::downloadModel(const QString &id)
{
	if (reply) {
		return;
	}
	QString url;
	for (const Model &model : models()) {
		if (model.id == id) {
			url = model.url;
		}
	}
	const QString path = modelPath(id);
	if (url.isEmpty() || path.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath())) {
		emit downloadFinished(false, neraText("Nera.VoiceDownloadFailed"));
		return;
	}
	partial = new QFile(path + QStringLiteral(".part"));
	if (!partial->open(QIODevice::WriteOnly)) {
		delete partial;
		partial = nullptr;
		emit downloadFinished(false, neraText("Nera.VoiceDownloadFailed"));
		return;
	}
	QNetworkRequest request{QUrl(url)};
	request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
	request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("NERA"));
	request.setTransferTimeout(60000); /* no data for a minute: give up */
	reply = network->get(request);
	connect(reply, &QNetworkReply::readyRead, this, [this]() {
		if (reply && partial) {
			partial->write(reply->readAll());
		}
	});
	connect(reply, &QNetworkReply::downloadProgress, this,
		[this](qint64 received, qint64 all) { emit downloadProgress(received, all); });
	connect(reply, &QNetworkReply::finished, this, [this, path]() {
		QNetworkReply *done = reply;
		reply = nullptr;
		bool ok = done->error() == QNetworkReply::NoError;
		QString why = done->errorString();
		const int httpStatus = done->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		if (partial) {
			partial->write(done->readAll());
			partial->close();
		}
		/* A real model is big and starts with the mark of the ggml files. */
		if (ok && partial) {
			QFile check(partial->fileName());
			ok = check.size() > 50LL * 1024 * 1024 && check.open(QIODevice::ReadOnly) && check.read(4) == "lmgg";
			if (!ok && why.isEmpty()) {
				why = QStringLiteral("incomplete file");
			}
		}
		if (ok && partial) {
			QFile::remove(path);
			ok = partial->rename(path);
		} else if (partial) {
			partial->remove();
		}
		delete partial;
		partial = nullptr;
		done->deleteLater();
		if (!ok) {
			blog(LOG_WARNING, "[NERA] voice: download failed (HTTP %d): %s", httpStatus, why.toUtf8().constData());
		}
		QString message = neraText("Nera.VoiceDownloaded");
		if (!ok) {
			message = neraText("Nera.VoiceDownloadFailed") + QStringLiteral("\n(") + why;
			if (httpStatus > 0) {
				message += QStringLiteral(", HTTP ") + QString::number(httpStatus);
			}
			message += QLatin1Char(')');
		}
		emit downloadFinished(ok, message);
	});
}

void VoiceEngine::cancelDownload()
{
	if (reply) {
		reply->abort(); /* "finished" then cleans up */
	}
}

/* ---- audio ---- */

void VoiceEngine::capture(void *param, obs_source_t *, const audio_data *data, bool muted)
{
	if (!muted) {
		static_cast<VoiceEngine *>(param)->addSamples(data);
	}
}

/* Any number of channels at the rate of OBS becomes one channel at 16 kHz. */
void VoiceEngine::addSamples(const audio_data *data)
{
	std::lock_guard<std::mutex> guard(lock);
	const double step = double(kWhisperRate) / double(sampleRate);
	for (uint32_t i = 0; i < data->frames; ++i) {
		float mono = 0.0f;
		int used = 0;
		for (int c = 0; c < channels && c < MAX_AV_PLANES; ++c) {
			if (data->data[c]) {
				mono += reinterpret_cast<const float *>(data->data[c])[i];
				++used;
			}
		}
		sum += used ? mono / float(used) : 0.0f;
		++count;
		phase += step;
		if (phase >= 1.0) {
			phase -= 1.0;
			ring.push_back(sum / float(count));
			sum = 0.0f;
			count = 0;
			++total;
		}
	}
	const size_t most = kRingSeconds * kWhisperRate;
	if (ring.size() > most) {
		ring.erase(ring.begin(), ring.begin() + static_cast<std::ptrdiff_t>(ring.size() - most));
	}
}

bool VoiceEngine::start(const QString &sourceName, const QString &modelId, QString &error)
{
	if (active) {
		return true;
	}
	if (!available()) {
		error = neraText("Nera.VoiceUnavailable");
		return false;
	}
	if (!modelReady(modelId)) {
		error = neraText("Nera.VoiceNoModel");
		return false;
	}
	source = obs_get_source_by_name(sourceName.toUtf8().constData());
	if (sourceName.isEmpty() || !source) {
		error = neraText("Nera.VoiceNoSource");
		return false;
	}
	audio_t *audio = obs_get_audio();
	sampleRate = audio ? static_cast<int>(audio_output_get_sample_rate(audio)) : 48000;
	channels = audio ? static_cast<int>(audio_output_get_channels(audio)) : 2;
	{
		std::lock_guard<std::mutex> guard(lock);
		ring.clear();
		total = 0;
		phase = 0.0;
		sum = 0.0f;
		count = 0;
	}
	stopping = false;
	active = true;
	obs_source_add_audio_capture_callback(source, &VoiceEngine::capture, this);
	worker = std::thread([this, file = modelPath(modelId)]() { work(file); });
	return true;
}

void VoiceEngine::stop()
{
	if (!active && !worker.joinable()) {
		return;
	}
	stopping = true;
	if (source) {
		obs_source_remove_audio_capture_callback(source, &VoiceEngine::capture, this);
		obs_source_release(source);
		source = nullptr;
	}
	if (worker.joinable()) {
		worker.join();
	}
	active = false;
}

/* ---- recognition, on a thread of its own ---- */

void VoiceEngine::work(QString modelFile)
{
#ifdef NERA_VOICE
	emit status(neraText("Nera.VoiceLoading"));
	whisper_context_params contextParams = whisper_context_default_params();
#if defined(__APPLE__) && defined(__x86_64__)
	contextParams.use_gpu = false; /* older graphics cards of Intel Macs are slower than the processor */
#endif
	whisper_context *context = whisper_init_from_file_with_params(modelFile.toUtf8().constData(), contextParams);
	if (!context) {
		blog(LOG_WARNING, "[NERA] voice: cannot load %s", modelFile.toUtf8().constData());
		emit status(neraText("Nera.VoiceLoadFailed"));
		active = false;
		return;
	}
	const QByteArray hint = neraBookNamesHint().toUtf8();
	const int threads = qBound(2, int(std::thread::hardware_concurrency()) - 1, 4);
	emit status(neraText("Nera.VoiceListening"));

	SpokenReference last;
	qint64 lastAt = 0;
	/* One reading per sentence: we wait for the speaker to stop (or for a long stretch of speech). */
	const quint64 frame = kWhisperRate / 10; /* 100 ms */
	const quint64 endOfSentence = quint64(kWhisperRate) * 7 / 10;
	const quint64 longest = quint64(kWhisperRate) * 6;
	quint64 scanned = 0;
	quint64 voiceStart = 0;
	quint64 voiceEnd = 0;
	quint64 voiced = 0;
	bool pending = false;
	double noise = 0.004; /* level of the room, learned on the way */
	while (!stopping) {
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		std::vector<float> window;
		quint64 now = 0;
		{
			std::lock_guard<std::mutex> guard(lock);
			now = total;
			/* look at the new audio, 100 ms at a time */
			while (scanned + frame <= now) {
				const size_t back = size_t(now - scanned);
				if (back > ring.size()) {
					scanned = now - ring.size(); /* too late: the oldest was dropped */
					continue;
				}
				const size_t from = ring.size() - back;
				double energy = 0.0;
				for (size_t k = 0; k < frame; ++k) {
					energy += double(ring[from + k]) * double(ring[from + k]);
				}
				const double level = std::sqrt(energy / double(frame));
				noise = level < noise ? level : noise * 0.998 + level * 0.002;
				if (level > std::max(double(kQuiet), noise * 3.0)) {
					if (!pending) {
						pending = true;
						voiceStart = scanned;
						voiced = 0;
					}
					voiceEnd = scanned + frame;
					voiced += frame;
				}
				scanned += frame;
			}
			if (pending && voiced >= frame * 4 &&
			    (now - voiceEnd >= endOfSentence || now - voiceStart >= longest)) {
				const quint64 wanted = std::min<quint64>(now - voiceStart + kWhisperRate / 2, quint64(kWindowSeconds) * kWhisperRate);
				const size_t take = std::min<size_t>(ring.size(), size_t(wanted));
				window.assign(ring.end() - static_cast<std::ptrdiff_t>(take), ring.end());
			}
		}
		if (pending && window.empty() && voiced < frame * 4 && now - voiceEnd >= endOfSentence) {
			pending = false; /* a click, a cough */
		}
		if (window.empty()) {
			continue;
		}
		pending = false;
		/* The recognition reads at least 3 s: the end is filled with silence. */
		const size_t minimum = size_t(3) * kWhisperRate;
		if (window.size() < minimum) {
			window.resize(minimum, 0.0f);
		}

		emit status(neraText("Nera.VoiceAnalysing"));
		whisper_full_params params = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
		params.language = "fr";
		params.n_threads = threads;
		params.translate = false;
		params.no_context = true;
		params.no_timestamps = true;
		params.single_segment = true;
		params.print_progress = false;
		params.print_realtime = false;
		params.print_special = false;
		params.print_timestamps = false;
		params.suppress_blank = true;
		params.temperature = 0.0f;
		params.initial_prompt = hint.constData();
		/* The recognition normally works on 30 s; a short sentence needs much less, and it goes faster. */
		const int seconds = int(window.size() / kWhisperRate) + 1;
		params.audio_ctx = std::min(1500, ((seconds * 50 + 100 + 1) / 2) * 2);
		QString text;
		if (whisper_full(context, params, window.data(), static_cast<int>(window.size())) == 0) {
			for (int i = 0; i < whisper_full_n_segments(context); ++i) {
				text += QString::fromUtf8(whisper_full_get_segment_text(context, i));
			}
		}
		text = text.trimmed();
		if (stopping) {
			break;
		}
		emit status(neraText("Nera.VoiceListening"));
		if (text.isEmpty()) {
			continue;
		}
		emit heard(text);
		SpokenReference found;
		if (neraParseSpokenReference(text, found)) {
			const qint64 at = QDateTime::currentSecsSinceEpoch();
			if (!(found == last) || at - lastAt > 30) {
				last = found;
				lastAt = at;
				emit suggestion(found.book, found.chapter, found.verse, text);
			}
		}
		/* what was said while the recognition was working is read next */
		scanned = std::min<quint64>(scanned, total);
	}
	whisper_free(context);
#else
	Q_UNUSED(modelFile);
#endif
	active = false;
}

/* ---- settings dialog ---- */

void neraShowVoiceSettings(QWidget *parent, VoiceEngine *engine)
{
	QDialog dialog(parent);
	dialog.setWindowTitle(neraText("Nera.VoiceSettings"));
	dialog.setMinimumWidth(420);
	auto *layout = new QVBoxLayout(&dialog);
	auto *intro = new QLabel(neraText("Nera.VoiceIntro"));
	intro->setWordWrap(true);
	layout->addWidget(intro);

	layout->addWidget(new QLabel(neraText("Nera.VoiceSource")));
	auto *sourceBox = new QComboBox();
	const QString chosen = neraVoiceSource();
	const QStringList sources = VoiceEngine::audioSources();
	sourceBox->addItems(sources);
	sourceBox->setCurrentText(chosen);
	layout->addWidget(sourceBox);

	layout->addWidget(new QLabel(neraText("Nera.VoiceModel")));
	auto *modelBox = new QComboBox();
	modelBox->addItem(neraText("Nera.VoiceModelTurbo"), QStringLiteral("turbo"));
	modelBox->addItem(neraText("Nera.VoiceModelSmall"), QStringLiteral("small"));
	modelBox->setCurrentIndex(qMax(0, modelBox->findData(neraVoiceModel())));
	layout->addWidget(modelBox);

	auto *state = new QLabel();
	state->setWordWrap(true);
	auto *bar = new QProgressBar();
	bar->hide();
	auto *download = new QPushButton(neraText("Nera.VoiceDownload"));
	layout->addWidget(state);
	layout->addWidget(bar);
	layout->addWidget(download);

	const auto refresh = [=]() {
		const QString id = modelBox->currentData().toString();
		const bool ready = engine->modelReady(id);
		state->setText(ready ? neraText("Nera.VoiceReady") : neraText("Nera.VoiceToDownload"));
		download->setVisible(!ready && !engine->downloading());
	};
	refresh();
	QObject::connect(modelBox, &QComboBox::currentIndexChanged, &dialog, [=](int) { refresh(); });
	QObject::connect(download, &QPushButton::clicked, &dialog, [=]() {
		download->hide();
		bar->setValue(0);
		bar->show();
		state->setText(neraText("Nera.VoiceDownloading"));
		engine->downloadModel(modelBox->currentData().toString());
	});
	QObject::connect(engine, &VoiceEngine::downloadProgress, &dialog, [=](qint64 received, qint64 all) {
		bar->setRange(0, all > 0 ? 1000 : 0);
		if (all > 0) {
			bar->setValue(int(received * 1000 / all));
		}
	});
	QObject::connect(engine, &VoiceEngine::downloadFinished, &dialog, [=](bool ok, const QString &message) {
		bar->hide();
		refresh();
		if (!ok) {
			state->setText(message);
		}
	});

	auto *folder = new QPushButton(neraText("Nera.VoiceOpenFolder"));
	QObject::connect(folder, &QPushButton::clicked, &dialog, [engine]() {
		const QString dir = QFileInfo(engine->modelPath(QStringLiteral("turbo"))).absolutePath();
		QDir().mkpath(dir);
		QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
	});
	layout->addWidget(folder);
	auto *close = new QPushButton(neraText("Nera.Close"));
	QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
	layout->addWidget(close);
	dialog.exec();
	saveOptionValue("voiceSource", sourceBox->currentText());
	saveOptionValue("voiceModel", modelBox->currentData().toString());
}
