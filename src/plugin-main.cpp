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
#include "nera-dock.hpp"
#include "projection-mode.hpp"

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <plugin-support.h>

#include <QApplication>
#include <QMainWindow>
#include <QPointer>
#include <QTimer>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("mode-projection", "en-US")

static QPointer<ProjectionMode> projectionMode;
static QPointer<LowerThirdsEditor> lowerThirds;
static QPointer<NeraDock> nera;

/* The lower thirds editor is independent from the two modes. */
static void openLowerThirds(void *data)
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
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		/* The page keeps its style by itself; resend it once it has had
		 * time to load, in case its storage was emptied. */
		QTimer::singleShot(5000, qApp, []() { LowerThirdsEditor::pushSavedStyle(); });
		if (nera) {
			nera->resume();
		}
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP:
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

bool obs_module_load(void)
{
	auto *window = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	if (!window) {
		obs_log(LOG_WARNING, "no main window, plugin disabled");
		return false;
	}

	projectionMode = new ProjectionMode(window);
	/* The old lower third editor has no menu entry any more: NERA's Style tab does that job. */
	(void)openLowerThirds;
	obs_frontend_add_event_callback(lowerThirdsEvent, nullptr);

	nera = new NeraDock();
	obs_frontend_add_dock_by_id("nera", "NERA", nera);
	/* Projection mode: full screen text. Live mode: lower third. */
	QObject::connect(projectionMode, &ProjectionMode::modeChanged, nera, &NeraDock::setProjection);
	obs_log(LOG_INFO, "plugin loaded (version %s)", PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
	obs_log(LOG_INFO, "plugin unloaded");
}
