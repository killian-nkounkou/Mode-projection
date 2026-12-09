#pragma once

#include <QString>

/* The stage display is an ordinary OBS scene: a dark background, a mirror of
 * the program, and one page (nera-stage.html) drawing the panels: verse or song,
 * clock, countdown and message. */
namespace StageScene {

/* Makes the sources of the program mirror (call once, when the module loads). */
void registerSources();

/* Creates the scene and its sources when they are missing. Returns false
 * if the scene could not be created (name already used by another source). */
bool ensure();

QString sceneName();

void setClock(const QString &text);
void setTimer(const QString &text);
void setMessage(const QString &text);

} // namespace StageScene
