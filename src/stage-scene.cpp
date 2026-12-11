#include "stage-scene.hpp"
#include "browser-event.hpp"

#include <obs-module.h>
#include <obs.hpp>

#include <QJsonObject>

namespace {

/* What the page shows; sent again at every tick, so a page that loads late catches up. */
QString clockText;
QString timerText;
QString messageText;

/* ---- A source that shows the program, for the "Programme" panel. ---- */

const char *mirrorName(void *)
{
	return "NERA - Programme";
}

void *mirrorCreate(obs_data_t *, obs_source_t *)
{
	return bzalloc(1);
}

void mirrorDestroy(void *data)
{
	bfree(data);
}

uint32_t mirrorWidth(void *)
{
	obs_video_info ovi = {};
	return obs_get_video_info(&ovi) ? ovi.base_width : 1920;
}

uint32_t mirrorHeight(void *)
{
	obs_video_info ovi = {};
	return obs_get_video_info(&ovi) ? ovi.base_height : 1080;
}

void mirrorRender(void *, gs_effect_t *)
{
	gs_texture_t *texture = obs_get_main_texture();
	if (!texture) {
		return;
	}
	gs_effect_t *effect = obs_get_base_effect(OBS_EFFECT_OPAQUE);
	gs_eparam_t *image = gs_effect_get_param_by_name(effect, "image");
	gs_effect_set_texture(image, texture);
	while (gs_effect_loop(effect, "Draw")) {
		gs_draw_sprite(texture, 0, gs_texture_get_width(texture), gs_texture_get_height(texture));
	}
}

obs_source_info mirrorInfo()
{
	obs_source_info info = {};
	info.id = "nera_program_mirror";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_DO_NOT_DUPLICATE;
	info.get_name = mirrorName;
	info.create = mirrorCreate;
	info.destroy = mirrorDestroy;
	info.get_width = mirrorWidth;
	info.get_height = mirrorHeight;
	info.video_render = mirrorRender;
	return info;
}

QByteArray name(const char *key)
{
	return QByteArray(obs_module_text(key));
}

/* The stage page and the mirror use these places of a 1920x1080 picture. */
constexpr float MIRROR_X = 1004.0f;
constexpr float MIRROR_Y = 268.0f;
constexpr float MIRROR_W = 868.0f;
constexpr float MIRROR_H = 488.0f;

obs_sceneitem_t *itemNamed(obs_scene_t *scene, const QByteArray &sourceName)
{
	return obs_scene_find_source(scene, sourceName.constData());
}

/* The sources of the first versions (text sources and the old NERA source) are not used any more. */
void removeOld(obs_scene_t *scene)
{
	for (const char *key : {"Stage.Clock", "Stage.Timer", "Stage.Title", "Stage.Message"}) {
		if (obs_sceneitem_t *item = itemNamed(scene, name(key))) {
			obs_sceneitem_remove(item);
		}
	}
	const QByteArray old = QByteArray(obs_module_text("Nera.ScreenSource")) + " - " + obs_module_text("Nera.StageSuffix");
	if (obs_sceneitem_t *item = itemNamed(scene, old)) {
		obs_sceneitem_remove(item);
	}
}

void pushState()
{
	OBSSourceAutoRelease display = obs_get_source_by_name(name("Stage.Display").constData());
	if (!display) {
		return;
	}
	sendBrowserEvent(display, "stage-state",
			 {{"clock", clockText}, {"timer", timerText}, {"message", messageText}, {"lang", QString::fromUtf8(obs_module_text("Stage.Lang"))}});
}

} // namespace

namespace StageScene {

void registerSources()
{
	static obs_source_info info = mirrorInfo();
	obs_register_source(&info);
}

QString sceneName()
{
	return QString::fromUtf8(obs_module_text("Stage.Scene"));
}

bool ensure()
{
	const QByteArray sceneTitle = name("Stage.Scene");
	OBSSourceAutoRelease existing = obs_get_source_by_name(sceneTitle.constData());
	OBSSceneAutoRelease created;
	obs_scene_t *target = nullptr;

	if (existing) {
		target = obs_scene_from_source(existing);
	} else {
		created = obs_scene_create(sceneTitle.constData());
		target = created;
	}
	obs_video_info ovi = {};
	if (!target || !obs_get_video_info(&ovi)) {
		return false;
	}
	const float scaleX = static_cast<float>(ovi.base_width) / 1920.0f;
	const float scaleY = static_cast<float>(ovi.base_height) / 1080.0f;

	removeOld(target);

	/* Background, at the very bottom. */
	const QByteArray backName = name("Stage.Background");
	if (!itemNamed(target, backName)) {
		OBSSourceAutoRelease source = obs_get_source_by_name(backName.constData());
		if (!source) {
			OBSDataAutoRelease settings = obs_data_create();
			obs_data_set_int(settings, "color", 0xFF100C0B); /* ABGR: #0b0c10 */
			obs_data_set_int(settings, "width", ovi.base_width);
			obs_data_set_int(settings, "height", ovi.base_height);
			source = obs_source_create("color_source", backName.constData(), settings, nullptr);
		}
		if (source) {
			if (obs_sceneitem_t *item = obs_scene_add(target, source)) {
				obs_sceneitem_set_order(item, OBS_ORDER_MOVE_BOTTOM);
			}
		}
	}

	/* The program, in the hole of the "Programme" panel. */
	const QByteArray mirrorSource = name("Stage.Program");
	if (!itemNamed(target, mirrorSource)) {
		OBSSourceAutoRelease source = obs_get_source_by_name(mirrorSource.constData());
		if (!source) {
			source = obs_source_create("nera_program_mirror", mirrorSource.constData(), nullptr, nullptr);
		}
		if (source) {
			if (obs_sceneitem_t *item = obs_scene_add(target, source)) {
				vec2 position, bounds;
				vec2_set(&position, MIRROR_X * scaleX, MIRROR_Y * scaleY);
				vec2_set(&bounds, MIRROR_W * scaleX, MIRROR_H * scaleY);
				obs_sceneitem_set_pos(item, &position);
				obs_sceneitem_set_bounds_type(item, OBS_BOUNDS_SCALE_INNER);
				obs_sceneitem_set_bounds(item, &bounds);
			}
		}
	}

	/* The panels, on top. */
	const QByteArray displayName = name("Stage.Display");
	if (!itemNamed(target, displayName)) {
		OBSSourceAutoRelease source = obs_get_source_by_name(displayName.constData());
		if (!source) {
			char *page = obs_module_file("web/nera-stage.html");
			if (page) {
				OBSDataAutoRelease settings = obs_data_create();
				obs_data_set_bool(settings, "is_local_file", true);
				obs_data_set_string(settings, "local_file", page);
				obs_data_set_int(settings, "width", ovi.base_width);
				obs_data_set_int(settings, "height", ovi.base_height);
				bfree(page);
				source = obs_source_create("browser_source", displayName.constData(), settings, nullptr);
			}
		}
		if (source) {
			if (obs_sceneitem_t *item = obs_scene_add(target, source)) {
				obs_sceneitem_set_order(item, OBS_ORDER_MOVE_TOP);
			}
		}
	}
	return true;
}

QJsonObject state()
{
	return {{"clock", clockText}, {"timer", timerText}, {"message", messageText}};
}

void setClock(const QString &text)
{
	clockText = text;
	pushState();
}

void setTimer(const QString &text)
{
	timerText = text;
	pushState();
}

void setMessage(const QString &text)
{
	messageText = text;
	pushState();
}

} // namespace StageScene
