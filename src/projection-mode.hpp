#pragma once

#include <obs-frontend-api.h>

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>

class QLineEdit;
class QMainWindow;
class QPushButton;
class QStackedWidget;
class QWidget;

/* Turns the Controls dock into a two page stack: the original OBS controls
 * (Live) and the projection commands. Nothing else in the window is moved. */
class ProjectionMode : public QObject {
	Q_OBJECT

public:
	explicit ProjectionMode(QMainWindow *window);
	~ProjectionMode() override;

private:
	static void frontendEvent(enum obs_frontend_event event, void *data);

	void install();
	void shutdown();
	void setProjection(bool enabled, bool save = true);
	bool outputsActive() const;

	QWidget *createProjectionPage();
	void openStageMenu(QPushButton *button);
	void sendMessage();
	void clearMessage();
	void toggleTimer();
	void resetTimer();
	void tick();

	void loadSettings();
	void saveSettings() const;

	QMainWindow *window;
	QPointer<QStackedWidget> stack;
	QPointer<QWidget> liveControls;
	QPointer<QPushButton> enterButton;
	QPointer<QLineEdit> messageEdit;
	QPointer<QPushButton> timerButton;

	QTimer clock;
	QElapsedTimer running;
	qint64 elapsedBefore = 0;

	bool projection = false;
	bool savedProjection = false;
	bool studioModeBefore = false;
	bool stopped = false;
};
