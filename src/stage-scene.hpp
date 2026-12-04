#pragma once

#include <QString>

/* The stage display is an ordinary OBS scene, so the operator can move and
 * restyle its elements, and add the Bible Song Pro source to it, with the
 * usual OBS tools. */
namespace StageScene {

/* Creates the scene and its text sources when they are missing. Returns false
 * if the scene could not be created (name already used by another source). */
bool ensure();

QString sceneName();

void setClock(const QString &text);
void setTimer(const QString &text);
void setTitle(const QString &text);
void setMessage(const QString &text);

} // namespace StageScene
