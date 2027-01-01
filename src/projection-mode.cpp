#include "projection-mode.hpp"
#include "stage-scene.hpp"

#include <obs-module.h>
#include <obs.hpp>
#include <plugin-support.h>
#include <util/platform.h>

#include <QAction>
#include <QButtonGroup>
#include <QBoxLayout>
#include <QDockWidget>
#include <QGuiApplication>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QScreen>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTime>
#include <QToolBar>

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

/* 1:00:00, 09:30, or -02:15 once the time is over. */
QString formatRemaining(qint64 ms)
{
	/* Round up while counting down, so that 00:00 means the time is over. */
	const qint64 seconds = ms > 0 ? (ms + 999) / 1000 : -(-ms / 1000);
	const qint64 value = qAbs(seconds);
	const QLatin1Char zero('0');

	QString text = QStringLiteral("%1:%2").arg((value / 60) % 60, 2, 10, zero).arg(value % 60, 2, 10, zero);
	if (value >= 3600) {
		text = QStringLiteral("%1:%2").arg(value / 3600).arg(text);
	}
	return seconds < 0 ? QLatin1Char('-') + text : text;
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

	/* "controlsDock" is an internal OBS name, not part of the plugin API. If
	 * a future version renames it, do nothing. */
	auto *dock = window->findChild<QDockWidget *>(QStringLiteral("controlsDock"));
	QWidget *original = dock ? dock->widget() : nullptr;

	if (!original) {
		obs_log(LOG_WARNING, "Controls dock not recognised in this OBS version, plugin disabled");
		return;
	}

	liveControls = original;

	stack = new QStackedWidget(dock);
	stack->addWidget(original);
	stack->addWidget(createProjectionPage());
	dock->setWidget(stack);
	stack->setCurrentWidget(original);

	createModeBar();
	loadSettings();
	if (savedProjection && !outputsActive()) {
		setProjection(true, false);
	}

	/* A message from a previous session must not stay on the stage. */
	clearMessage();
}

void ProjectionMode::createModeBar()
{
	auto *bar = new QToolBar(window);
	bar->setObjectName(QStringLiteral("modeProjectionBar"));
	bar->setMovable(false);
	bar->setFloatable(false);
	bar->setContextMenuPolicy(Qt::PreventContextMenu);
	bar->toggleViewAction()->setVisible(false);

	/* Push buttons: the OBS theme highlights the checked one, which it does
	 * not do for toolbar actions. */
	liveButton = new QPushButton(tr_("Mode.Live"), bar);
	projectionButton = new QPushButton(tr_("Mode.Projection"), bar);
	auto *group = new QButtonGroup(bar);
	for (QPushButton *button : {liveButton.data(), projectionButton.data()}) {
		button->setCheckable(true);
		button->setMinimumWidth(130);
		group->addButton(button);
		bar->addWidget(button);
	}
	liveButton->setChecked(true);
	window->addToolBar(Qt::TopToolBarArea, bar);

	connect(liveButton, &QPushButton::clicked, this, [this]() { setProjection(false); });
	connect(projectionButton, &QPushButton::clicked, this, [this]() { setProjection(true); });
}

void ProjectionMode::syncModeBar()
{
	if (liveButton && projectionButton) {
		(projection ? projectionButton : liveButton)->setChecked(true);
	}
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
	durationBox = new QSpinBox(page);
	durationBox->setRange(1, 600);
	durationBox->setValue(60);
	durationBox->setSuffix(tr_("Controls.MinutesSuffix"));
	timerButton = new QPushButton(tr_("Controls.TimerStart"), page);
	auto *reset = new QPushButton(tr_("Controls.TimerReset"), page);
	timerRow->addWidget(durationBox);
	timerRow->addWidget(timerButton);
	timerRow->addWidget(reset);
	layout->addLayout(timerRow);
	connect(durationBox, &QSpinBox::valueChanged, this, [this]() {
		tick();
		saveSettings();
	});
	connect(timerButton, &QPushButton::clicked, this, &ProjectionMode::toggleTimer);
	connect(reset, &QPushButton::clicked, this, &ProjectionMode::resetTimer);

	auto *addRow = new QHBoxLayout();
	for (const int minutes : {5, 10, 15}) {
		auto *add = new QPushButton(QStringLiteral("+%1 min").arg(minutes), page);
		addRow->addWidget(add);
		connect(add, &QPushButton::clicked, this, [this, minutes]() { addMinutes(minutes); });
	}
	layout->addLayout(addRow);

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

	layout->addStretch();

	/* On a small screen the controls scroll instead of pushing the window out. */
	auto *scroll = new QScrollArea(stack);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	scroll->setWidget(page);
	return scroll;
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
		syncModeBar();
		QMessageBox::information(window, tr_("Mode.Projection"), tr_("Mode.OutputsActive"));
		return;
	}

	projection = enabled;
	syncModeBar();
	emit modeChanged(projection);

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
	connect(menu.addAction(tr_("Stage.Options")), &QAction::triggered, this, [this]() { StageScene::showOptions(window); });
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
		timerButton->setText(tr_("Controls.TimerPause"));
		/* The duration can only be changed again after a reset. */
		durationBox->setEnabled(false);
	}
	tick();
}

void ProjectionMode::remoteTimer(const QString &action, int minutes)
{
	if (!durationBox) {
		return;
	}
	if (action == QLatin1String("toggle")) {
		toggleTimer();
	} else if (action == QLatin1String("reset")) {
		resetTimer();
	} else if (action == QLatin1String("add")) {
		addMinutes(qBound(1, minutes, 120));
	} else if (action == QLatin1String("set") && !running.isValid()) {
		durationBox->setValue(qBound(1, minutes, 600));
		tick();
	}
}

QJsonObject ProjectionMode::timerInfo() const
{
	return {{"running", running.isValid()},
		{"minutes", durationBox ? durationBox->value() : 0}};
}

void ProjectionMode::resetTimer()
{
	elapsedBefore = 0;
	addedMs = 0;
	running.invalidate();
	timerButton->setText(tr_("Controls.TimerStart"));
	durationBox->setEnabled(true);
	tick();
}

void ProjectionMode::addMinutes(int minutes)
{
	addedMs += minutes * 60000LL;
	tick();
}

void ProjectionMode::tick()
{
	if (!durationBox) {
		return;
	}
	const qint64 elapsed = elapsedBefore + (running.isValid() ? running.elapsed() : 0);
	const qint64 remaining = durationBox->value() * 60000LL + addedMs - elapsed;

	StageScene::setClock(QTime::currentTime().toString(QStringLiteral("HH:mm")));
	StageScene::setTimer(formatRemaining(remaining));
	StageScene::setTimerTotal(static_cast<int>((durationBox->value() * 60000LL + addedMs) / 1000));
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

	/* Setting these widgets saves the settings: block that while loading. */
	const QSignalBlocker blockDuration(durationBox);
	if (obs_data_has_user_value(data, "duration_minutes")) {
		durationBox->setValue(static_cast<int>(obs_data_get_int(data, "duration_minutes")));
	}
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
		if (durationBox) {
			obs_data_set_int(data, "duration_minutes", durationBox->value());
		}
		obs_data_save_json_safe(data, path, "tmp", "bak");
	}

	bfree(directory);
	bfree(path);
}
