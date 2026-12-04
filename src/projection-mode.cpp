#include "projection-mode.hpp"
#include "stage-scene.hpp"

#include <obs-module.h>
#include <obs.hpp>
#include <plugin-support.h>
#include <util/platform.h>

#include <QAction>
#include <QBoxLayout>
#include <QDockWidget>
#include <QGuiApplication>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QStackedWidget>
#include <QTime>

namespace {

QString tr_(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

/* Same size policy and minimum width as the buttons of the OBS controls. */
QPushButton *controlButton(const QString &text, QWidget *parent)
{
	auto *button = new QPushButton(text, parent);
	button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	button->setMinimumWidth(150);
	return button;
}

} // namespace

ProjectionMode::ProjectionMode(QMainWindow *window_) : QObject(window_), window(window_)
{
	obs_frontend_add_event_callback(frontendEvent, this);
	connect(&clock, &QTimer::timeout, this, &ProjectionMode::tick);
}

ProjectionMode::~ProjectionMode()
{
	shutdown();
}

void ProjectionMode::frontendEvent(enum obs_frontend_event event, void *data)
{
	auto *self = static_cast<ProjectionMode *>(data);

	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		self->install();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STARTING:
	case OBS_FRONTEND_EVENT_RECORDING_STARTING:
	case OBS_FRONTEND_EVENT_REPLAY_BUFFER_STARTING:
	case OBS_FRONTEND_EVENT_VIRTUALCAM_STARTED:
		/* An output was started by a hotkey or a remote control: show the
		 * Live controls so that it can be stopped. */
		if (self->projection) {
			self->setProjection(false);
		}
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		if (self->projection) {
			StageScene::ensure();
		}
		break;
	case OBS_FRONTEND_EVENT_SCRIPTING_SHUTDOWN:
	case OBS_FRONTEND_EVENT_EXIT:
		self->shutdown();
		break;
	default:
		break;
	}
}

void ProjectionMode::shutdown()
{
	if (stopped) {
		return;
	}
	stopped = true;
	clock.stop();
	obs_frontend_remove_event_callback(frontendEvent, this);
}

void ProjectionMode::install()
{
	if (stack) {
		return;
	}

	/* "controlsDock" and "modeSwitch" are internal OBS names, not part of the
	 * plugin API. If a future version renames them, do nothing. */
	auto *dock = window->findChild<QDockWidget *>(QStringLiteral("controlsDock"));
	QWidget *original = dock ? dock->widget() : nullptr;
	auto *studioButton = original ? original->findChild<QPushButton *>(QStringLiteral("modeSwitch")) : nullptr;
	auto *layout = studioButton ? qobject_cast<QBoxLayout *>(studioButton->parentWidget()->layout()) : nullptr;

	if (!layout) {
		obs_log(LOG_WARNING, "Controls dock not recognised in this OBS version, plugin disabled");
		return;
	}

	liveControls = original;
	enterButton = controlButton(tr_("Mode.Projection"), studioButton->parentWidget());
	layout->insertWidget(layout->indexOf(studioButton) + 1, enterButton);
	connect(enterButton, &QPushButton::clicked, this, [this]() { setProjection(true); });

	stack = new QStackedWidget(dock);
	stack->addWidget(original);
	stack->addWidget(createProjectionPage());
	dock->setWidget(stack);
	stack->setCurrentWidget(original);

	loadSettings();
	if (savedProjection && !outputsActive()) {
		setProjection(true, false);
	}

	/* A message from a previous session must not stay on the stage. */
	clearMessage();
}

QWidget *ProjectionMode::createProjectionPage()
{
	auto *page = new QWidget(stack);
	auto *layout = new QVBoxLayout(page);
	layout->setContentsMargins(4, 4, 4, 4);
	layout->setSpacing(2);

	auto *stageButton = controlButton(tr_("Controls.StageDisplay"), page);
	layout->addWidget(stageButton);
	connect(stageButton, &QPushButton::clicked, this, [this, stageButton]() { openStageMenu(stageButton); });

	messageEdit = new QLineEdit(page);
	messageEdit->setPlaceholderText(tr_("Controls.MessagePlaceholder"));
	layout->addWidget(messageEdit);
	connect(messageEdit, &QLineEdit::returnPressed, this, &ProjectionMode::sendMessage);

	auto *messageRow = new QHBoxLayout();
	auto *send = new QPushButton(tr_("Controls.Send"), page);
	auto *clear = new QPushButton(tr_("Controls.Clear"), page);
	messageRow->addWidget(send);
	messageRow->addWidget(clear);
	layout->addLayout(messageRow);
	connect(send, &QPushButton::clicked, this, &ProjectionMode::sendMessage);
	connect(clear, &QPushButton::clicked, this, &ProjectionMode::clearMessage);

	auto *timerRow = new QHBoxLayout();
	timerButton = new QPushButton(tr_("Controls.TimerStart"), page);
	auto *reset = new QPushButton(tr_("Controls.TimerReset"), page);
	timerRow->addWidget(timerButton);
	timerRow->addWidget(reset);
	layout->addLayout(timerRow);
	connect(timerButton, &QPushButton::clicked, this, &ProjectionMode::toggleTimer);
	connect(reset, &QPushButton::clicked, this, &ProjectionMode::resetTimer);

	auto *settings = controlButton(tr_("Controls.Settings"), page);
	layout->addWidget(settings);
	connect(settings, &QPushButton::clicked, this, [this]() {
		if (!liveControls) {
			return;
		}
		if (auto *button = liveControls->findChild<QPushButton *>(QStringLiteral("settingsButton"))) {
			button->click();
		}
	});

	auto *live = controlButton(tr_("Mode.Live"), page);
	layout->addWidget(live);
	connect(live, &QPushButton::clicked, this, [this]() { setProjection(false); });

	layout->addStretch();
	return page;
}

bool ProjectionMode::outputsActive() const
{
	return obs_frontend_streaming_active() || obs_frontend_recording_active() ||
	       obs_frontend_replay_buffer_active() || obs_frontend_virtualcam_active();
}

void ProjectionMode::setProjection(bool enabled, bool save)
{
	if (!stack || !liveControls || enabled == projection) {
		return;
	}

	if (enabled && outputsActive()) {
		QMessageBox::information(window, tr_("Mode.Projection"), tr_("Mode.OutputsActive"));
		return;
	}

	projection = enabled;

	if (enabled) {
		/* When restoring at startup, keep the studio mode state saved from
		 * the previous session. */
		if (save) {
			studioModeBefore = obs_frontend_preview_program_mode_active();
		}
		obs_frontend_set_preview_program_mode(true);
		StageScene::ensure();
		stack->setCurrentIndex(1);
		tick();
		clock.start(500);
	} else {
		clock.stop();
		clearMessage();
		stack->setCurrentIndex(0);
		obs_frontend_set_preview_program_mode(studioModeBefore);
	}

	savedProjection = enabled;
	saveSettings();
}

void ProjectionMode::openStageMenu(QPushButton *button)
{
	if (!StageScene::ensure()) {
		QMessageBox::warning(window, tr_("Controls.StageDisplay"), tr_("Stage.CannotCreate"));
		return;
	}
	tick();

	QMenu menu(window);
	const QList<QScreen *> screens = QGuiApplication::screens();
	for (int i = 0; i < screens.size(); i++) {
		const QRect area = screens[i]->geometry();
		const qreal ratio = screens[i]->devicePixelRatio();
		const QString label = tr_("Stage.Screen")
					      .arg(i + 1)
					      .arg(screens[i]->name())
					      .arg(qRound(area.width() * ratio))
					      .arg(qRound(area.height() * ratio));
		connect(menu.addAction(label), &QAction::triggered, this, [i]() {
			const QByteArray scene = StageScene::sceneName().toUtf8();
			obs_frontend_open_projector("Scene", i, "", scene.constData());
		});
	}
	menu.addSeparator();
	connect(menu.addAction(tr_("Stage.Window")), &QAction::triggered, this, []() {
		const QByteArray scene = StageScene::sceneName().toUtf8();
		obs_frontend_open_projector("Scene", -1, "", scene.constData());
	});

	menu.exec(button->mapToGlobal(QPoint(0, button->height())));
}

void ProjectionMode::sendMessage()
{
	if (messageEdit) {
		StageScene::ensure();
		StageScene::setMessage(messageEdit->text().trimmed());
	}
}

void ProjectionMode::clearMessage()
{
	if (messageEdit) {
		messageEdit->clear();
	}
	StageScene::setMessage(QString());
}

void ProjectionMode::toggleTimer()
{
	if (running.isValid()) {
		elapsedBefore += running.elapsed();
		running.invalidate();
		timerButton->setText(tr_("Controls.TimerStart"));
	} else {
		running.start();
		timerButton->setText(tr_("Controls.TimerStop"));
	}
	tick();
}

void ProjectionMode::resetTimer()
{
	elapsedBefore = 0;
	if (running.isValid()) {
		running.restart();
	}
	tick();
}

void ProjectionMode::tick()
{
	const qint64 seconds = (elapsedBefore + (running.isValid() ? running.elapsed() : 0)) / 1000;
	const QString minutes = QStringLiteral("%1:%2")
					.arg(seconds / 60, 2, 10, QLatin1Char('0'))
					.arg(seconds % 60, 2, 10, QLatin1Char('0'));

	StageScene::setClock(QTime::currentTime().toString(QStringLiteral("HH:mm")));
	StageScene::setTimer(minutes);
}

void ProjectionMode::loadSettings()
{
	char *path = obs_module_config_path("settings.json");
	if (!path) {
		return;
	}
	OBSDataAutoRelease data = obs_data_create_from_json_file_safe(path, "bak");
	bfree(path);
	if (!data) {
		return;
	}
	savedProjection = obs_data_get_bool(data, "projection");
	studioModeBefore = obs_data_get_bool(data, "studio_mode_before");
}

void ProjectionMode::saveSettings() const
{
	char *directory = obs_module_config_path("");
	char *path = obs_module_config_path("settings.json");

	if (directory && path) {
		os_mkdirs(directory);
		OBSDataAutoRelease data = obs_data_create();
		obs_data_set_bool(data, "projection", savedProjection);
		obs_data_set_bool(data, "studio_mode_before", studioModeBefore);
		obs_data_save_json_safe(data, path, "tmp", "bak");
	}

	bfree(directory);
	bfree(path);
}
