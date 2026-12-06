#pragma once

#include <obs-frontend-api.h>

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>

class QLineEdit;
class QMainWindow;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QWidget;

/* Adds a Live / Projection selector at the top of the window and turns the
 * Controls dock into a two page stack: the original OBS controls (Live) and
 * the projection commands. */
class ProjectionMode : public QObject {
	Q_OBJECT

public:
	explicit ProjectionMode(QMainWindow *window);
	~ProjectionMode() override;

signals:
	void modeChanged(bool projection);

private:
	static void frontendEvent(enum obs_frontend_event event, void *data);

	void install();
	void shutdown();
	void setProjection(bool enabled, bool save = true);
	bool outputsActive() const;
	void createModeBar();
	void syncModeBar();

	QWidget *createProjectionPage();
	void openStageMenu(QPushButton *button);
	void sendMessage();
	void clearMessage();
	void toggleTimer();
	void resetTimer();
	void addMinutes(int minutes);
	void tick();

	void loadSettings();
	void saveSettings() const;

	QMainWindow *window;
	QPointer<QStackedWidget> stack;
	QPointer<QWidget> liveControls;
	QPointer<QPushButton> liveButton;
	QPointer<QPushButton> projectionButton;
	QPointer<QLineEdit> titleEdit;
	QPointer<QSpinBox> durationBox;
	QPointer<QLineEdit> messageEdit;
	QPointer<QPushButton> timerButton;

	QTimer clock;
	QElapsedTimer running;
	qint64 elapsedBefore = 0;
	qint64 addedMs = 0;

	bool projection = false;
	bool savedProjection = false;
	bool studioModeBefore = false;
	bool stopped = false;
};
