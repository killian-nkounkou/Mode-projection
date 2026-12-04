#include "stage-scene.hpp"

#include <obs-module.h>
#include <obs.hpp>

namespace {

#if defined(_WIN32)
const char *const TEXT_SOURCE = "text_gdiplus";
const char *const FONT_FACE = "Arial";
#elif defined(__APPLE__)
const char *const TEXT_SOURCE = "text_ft2_source";
const char *const FONT_FACE = "Helvetica";
#else
const char *const TEXT_SOURCE = "text_ft2_source";
const char *const FONT_FACE = "Sans Serif";
#endif

QByteArray name(const char *key)
{
	return QByteArray(obs_module_text(key));
}

/* Adds a text source to the scene unless a source of that name already
 * exists there. Position and size are fractions of the canvas. With "wrap",
 * long text wraps inside the same margin on both sides. */
void ensureText(obs_scene_t *scene, const char *key, float x, float y, float height, const char *initialText,
		bool wrap = false)
{
	const QByteArray sourceName = name(key);

	if (obs_scene_find_source(scene, sourceName.constData())) {
		return;
	}

	obs_video_info ovi = {};
	if (!obs_get_video_info(&ovi)) {
		return;
	}

	const float width = static_cast<float>(ovi.base_width);
	const float canvasHeight = static_cast<float>(ovi.base_height);

	OBSSourceAutoRelease source = obs_get_source_by_name(sourceName.constData());
	if (!source) {
		OBSDataAutoRelease font = obs_data_create();
		obs_data_set_string(font, "face", FONT_FACE);
		obs_data_set_int(font, "size", static_cast<int>(canvasHeight * height));

		OBSDataAutoRelease settings = obs_data_create();
		obs_data_set_obj(settings, "font", font);
		obs_data_set_string(settings, "text", initialText);
		if (wrap) {
			const int wrapWidth = static_cast<int>(width * (1.0f - 2.0f * x));
			/* FreeType 2 wrapping */
			obs_data_set_int(settings, "custom_width", wrapWidth);
			obs_data_set_bool(settings, "word_wrap", true);
			/* GDI+ wrapping */
			obs_data_set_bool(settings, "extents", true);
			obs_data_set_bool(settings, "extents_wrap", true);
			obs_data_set_int(settings, "extents_cx", wrapWidth);
			obs_data_set_int(settings, "extents_cy", static_cast<int>(canvasHeight * height * 2.6f));
		}

		const char *id = obs_get_latest_input_type_id(TEXT_SOURCE);
		source = obs_source_create(id ? id : TEXT_SOURCE, sourceName.constData(), settings, nullptr);
	}
	if (!source) {
		return;
	}

	obs_sceneitem_t *item = obs_scene_add(scene, source);
	if (item) {
		vec2 position;
		vec2_set(&position, width * x, canvasHeight * y);
		obs_sceneitem_set_pos(item, &position);
	}
}

void setText(const char *key, const QString &text)
{
	OBSSourceAutoRelease source = obs_get_source_by_name(name(key).constData());
	if (!source) {
		return;
	}

	const QByteArray utf8 = text.toUtf8();
	OBSDataAutoRelease current = obs_source_get_settings(source);
	if (utf8 == obs_data_get_string(current, "text")) {
		return;
	}

	OBSDataAutoRelease settings = obs_data_create();
	obs_data_set_string(settings, "text", utf8.constData());
	obs_source_update(source, settings);
}

} // namespace

namespace StageScene {

QString sceneName()
{
	return QString::fromUtf8(obs_module_text("Stage.Scene"));
}

bool ensure()
{
	const QByteArray scene = name("Stage.Scene");
	OBSSourceAutoRelease existing = obs_get_source_by_name(scene.constData());
	OBSSceneAutoRelease created;
	obs_scene_t *target = nullptr;

	if (existing) {
		target = obs_scene_from_source(existing);
	} else {
		created = obs_scene_create(scene.constData());
		target = created;
	}
	if (!target) {
		return false;
	}

	ensureText(target, "Stage.Clock", 0.03f, 0.03f, 0.08f, "00:00");
	ensureText(target, "Stage.Timer", 0.78f, 0.03f, 0.08f, "00:00");

	/* The title goes under the countdown, wherever the user has put it. */
	float titleX = 0.78f;
	float titleY = 0.13f;
	obs_video_info ovi = {};
	obs_sceneitem_t *timer = obs_scene_find_source(target, name("Stage.Timer").constData());
	if (timer && obs_get_video_info(&ovi)) {
		vec2 position;
		obs_sceneitem_get_pos(timer, &position);
		titleX = position.x / static_cast<float>(ovi.base_width);
		titleY = position.y / static_cast<float>(ovi.base_height) + 0.10f;
	}
	ensureText(target, "Stage.Title", titleX, titleY, 0.045f, "");

	ensureText(target, "Stage.Message", 0.03f, 0.74f, 0.07f, "", true);
	return true;
}

void setClock(const QString &text)
{
	setText("Stage.Clock", text);
}

void setTimer(const QString &text)
{
	setText("Stage.Timer", text);
}

void setTitle(const QString &text)
{
	setText("Stage.Title", text);
}

void setMessage(const QString &text)
{
	setText("Stage.Message", text);
}

} // namespace StageScene
