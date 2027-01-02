/*
Mode Projection
Copyright (C) 2026 killian-nkounkou

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#include "lt-editor.hpp"
#include "nera-backup.hpp"
#include "remote-server.hpp"
#include "stage-scene.hpp"
#include "nera-dock.hpp"
#include "projection-mode.hpp"

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <plugin-support.h>

#include <QApplication>
#include <QJsonArray>
#include <QMainWindow>
#include <QPointer>
#include <QTimer>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("mode-projection", "en-US")

static QPointer<ProjectionMode> projectionMode;
static QPointer<LowerThirdsEditor> lowerThirds;
static QPointer<NeraDock> nera;

/* The old lower thirds editor has no menu entry any more: NERA's Style tab does that job. */
[[maybe_unused]] static void openLowerThirds(void *data)
{
	if (!lowerThirds) {
		lowerThirds = new LowerThirdsEditor(static_cast<QMainWindow *>(data));
	}
	lowerThirds->show();
	lowerThirds->raise();
	lowerThirds->activateWindow();
}

static void lowerThirdsEvent(enum obs_frontend_event event, void *)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_SCENE_CHANGED:
	case OBS_FRONTEND_EVENT_TRANSITION_STOPPED:
		StageScene::programChanged();
		break;
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		/* The page keeps its style by itself; resend it once it has had
		 * time to load, in case its storage was emptied. */
		QTimer::singleShot(5000, qApp, []() { LowerThirdsEditor::pushSavedStyle(); });
		/* The stage display is made, or mended, by itself. */
		StageScene::programChanged();
		QTimer::singleShot(1500, qApp, []() { StageScene::ensure(); });
		if (nera) {
			nera->resume();
		}
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP:
		StageScene::releaseProgram();
		/* fall through */
	case OBS_FRONTEND_EVENT_SCRIPTING_SHUTDOWN:
	case OBS_FRONTEND_EVENT_EXIT:
		if (lowerThirds) {
			/* No question while OBS is closing or switching. */
			lowerThirds->hide();
			lowerThirds->releasePreview();
		}
		if (nera) {
			nera->pause();
		}
		break;
	default:
		break;
	}
}

static obs_hotkey_id keyNext = OBS_INVALID_HOTKEY_ID;
static obs_hotkey_id keyPrevious = OBS_INVALID_HOTKEY_ID;
static obs_hotkey_id keyClear = OBS_INVALID_HOTKEY_ID;

/* Hotkeys arrive on another thread: the panel is driven from the interface thread. */
static void hotkey(void *data, obs_hotkey_id, obs_hotkey_t *, bool pressed)
{
	if (!pressed || !nera) {
		return;
	}
	const int action = static_cast<int>(reinterpret_cast<intptr_t>(data));
	QMetaObject::invokeMethod(
		nera,
		[action]() {
			if (!nera) {
				return;
			}
			if (action == 0) {
				nera->clearOutput();
			} else {
				nera->step(action);
			}
		},
		Qt::QueuedConnection);
}

static void menuExport(void *)
{
	neraExportSettings(static_cast<QMainWindow *>(obs_frontend_get_main_window()));
}

static void menuImport(void *)
{
	neraImportSettings(static_cast<QMainWindow *>(obs_frontend_get_main_window()));
}

static RemoteServer *remote = nullptr;

static void menuRemote(void *)
{
	if (remote) {
		neraRemoteDialog(static_cast<QMainWindow *>(obs_frontend_get_main_window()), remote);
	}
}

static void menuHelp(void *)
{
	neraShowHelp(static_cast<QMainWindow *>(obs_frontend_get_main_window()));
}

bool obs_module_load(void)
{
	auto *window = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	if (!window) {
		obs_log(LOG_WARNING, "no main window, plugin disabled");
		return false;
	}

	StageScene::registerSources();
	projectionMode = new ProjectionMode(window);
	obs_frontend_add_event_callback(lowerThirdsEvent, nullptr);

	neraAutoBackup();
	nera = new NeraDock();
	obs_frontend_add_dock_by_id("nera", "NERA", nera);
	/* Projection mode: full screen text. Live mode: lower third. */
	QObject::connect(projectionMode, &ProjectionMode::modeChanged, nera, &NeraDock::setProjection);
	keyNext = obs_hotkey_register_frontend("nera.next", obs_module_text("Nera.KeyNext"), hotkey,
					       reinterpret_cast<void *>(static_cast<intptr_t>(1)));
	keyPrevious = obs_hotkey_register_frontend("nera.previous", obs_module_text("Nera.KeyPrevious"), hotkey,
						   reinterpret_cast<void *>(static_cast<intptr_t>(-1)));
	keyClear = obs_hotkey_register_frontend("nera.clear", obs_module_text("Nera.KeyClear"), hotkey, nullptr);
	obs_frontend_add_tools_menu_item(obs_module_text("Remote.Menu"), menuRemote, nullptr);
	obs_frontend_add_tools_menu_item(obs_module_text("Nera.MenuExport"), menuExport, nullptr);
	obs_frontend_add_tools_menu_item(obs_module_text("Nera.MenuImport"), menuImport, nullptr);
	obs_frontend_add_tools_menu_item(obs_module_text("Nera.MenuHelp"), menuHelp, nullptr);
	RemoteServer::Handler handler;
	handler.state = []() {
		QJsonObject state = nera ? nera->remoteState() : QJsonObject();
		const QJsonObject stage = StageScene::state();
		for (auto it = stage.begin(); it != stage.end(); ++it) {
			state.insert(it.key(), it.value());
		}
		state.insert("lang", QString::fromUtf8(obs_module_text("Stage.Lang")));
		if (projectionMode) {
			state.insert("timerInfo", projectionMode->timerInfo());
		}
		return state;
	};
	handler.songs = []() { return nera ? nera->songTitles() : QJsonArray(); };
	handler.query = [](const QString &what, const QJsonObject &arguments) {
		if (!nera) {
			return QJsonObject();
		}
		if (what == QLatin1String("search")) {
			return nera->remoteSearch(arguments.value("q").toString().left(200));
		}
		return nera->remoteNotes();
	};
	handler.act = [](const QString &action, const QJsonObject &arguments) {
		if (action == QLatin1String("message")) {
			StageScene::setMessage(arguments.value("text").toString());
		} else if (projectionMode && action == QLatin1String("timer")) {
			projectionMode->remoteTimer(arguments.value("do").toString(), arguments.value("minutes").toInt());
		} else if (nera && action == QLatin1String("addSong")) {
			const QString title = arguments.value("title").toString().trimmed();
			const QString lyrics = arguments.value("lyrics").toString().trimmed();
			if (!title.isEmpty() && !lyrics.isEmpty()) {
				nera->addSongFromRemote(title, lyrics);
			}
		} else if (nera && action == QLatin1String("next")) {
			nera->step(1);
		} else if (nera && action == QLatin1String("previous")) {
			nera->step(-1);
		} else if (nera && action == QLatin1String("clear")) {
			nera->clearOutput();
		} else if (nera && action == QLatin1String("openVerse")) {
			nera->remoteOpenVerse(arguments.value("i").toInt(-1));
		} else if (nera && action == QLatin1String("notes")) {
			nera->remoteSaveNotes(arguments.value("id").toString().left(64), arguments.value("text").toString().left(20000));
		} else if (nera && action == QLatin1String("select")) {
			nera->select(arguments.value("row").toInt(-1));
		}
	};
	remote = new RemoteServer(handler);
	neraRemoteAutoStart(remote);
	obs_log(LOG_INFO, "plugin loaded (version %s)", PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
	StageScene::releaseProgram();
	delete remote;
	remote = nullptr;
	obs_hotkey_unregister(keyNext);
	obs_hotkey_unregister(keyPrevious);
	obs_hotkey_unregister(keyClear);
	obs_log(LOG_INFO, "plugin unloaded");
}
