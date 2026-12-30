#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

class QNetworkAccessManager;
class QNetworkReply;
class QFile;
class QWidget;
typedef struct obs_source obs_source_t;
struct audio_data;

/* Listens to an audio source of OBS, understands Bible references said aloud and suggests them.
 * The speech recognition is whisper.cpp, which runs on this computer. Nothing is ever shown by itself. */
class VoiceEngine : public QObject {
	Q_OBJECT

public:
	struct Model {
		QString id;
		QString file;
		QString url;
		qint64 size; /* approximate, in bytes */
	};

	explicit VoiceEngine(QObject *parent = nullptr);
	~VoiceEngine() override;

	/* False when the plugin was built without the speech recognition. */
	static bool available();
	static QList<Model> models();
	static QStringList audioSources();

	QString modelPath(const QString &id) const;
	bool modelReady(const QString &id) const;
	void downloadModel(const QString &id);
	void cancelDownload();
	bool downloading() const { return reply != nullptr; }

	bool running() const { return active; }
	/* Starts listening; false (and a message) when something is missing. */
	bool start(const QString &source, const QString &modelId, QString &error);
	void stop();

signals:
	void suggestion(int book, int chapter, int verse, const QString &heard);
	void heard(const QString &text);
	void status(const QString &text);
	void downloadProgress(qint64 received, qint64 total);
	void downloadFinished(bool ok, const QString &message);

private:
	static void capture(void *param, obs_source_t *source, const audio_data *data, bool muted);
	void addSamples(const audio_data *data);
	void work(QString modelFile);

	std::atomic<bool> active{false};
	std::atomic<bool> stopping{false};
	std::thread worker;
	obs_source_t *source = nullptr;

	std::mutex lock;
	std::vector<float> ring; /* 16 kHz, mono */
	quint64 total = 0;       /* samples received since the start */
	int sampleRate = 48000;
	int channels = 2;
	double phase = 0.0;
	float sum = 0.0f;
	int count = 0;

	QNetworkAccessManager *network = nullptr;
	QNetworkReply *reply = nullptr;
	QFile *partial = nullptr;
};

/* Choice of the audio source and of the model, and the download of the model. */
void neraShowVoiceSettings(QWidget *parent, VoiceEngine *engine);
/* What was chosen there. */
QString neraVoiceSource();
QString neraVoiceModel();
