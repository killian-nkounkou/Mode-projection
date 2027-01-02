#pragma once

#include <QJsonArray>
#include <QJsonObject>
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

/* Tell the mirror which scene is on air (interface thread); releaseProgram() when OBS closes or changes collection. */
void programChanged();
void releaseProgram();

void setClock(const QString &text);
void setTimer(const QString &text);
void setMessage(const QString &text);
/* Notes of the service, its name, the list of the service and the row in progress, length of the countdown. */
void setNotes(const QString &text);
void setService(const QString &text);
void setPlan(const QJsonArray &items, int row);
void setTimerTotal(int seconds);

/* What the stage display shows now (clock, timer, message), for the phone pages. */
QJsonObject state();

/* What the operator wants on the stage display: main (text on air), next, program, clock, timer, message. */
QJsonObject elements();
void setElements(const QJsonObject &elements);
/* A window with one checkbox per element; applies the choice to the scene and to the pages. */
void showOptions(class QWidget *parent);

} // namespace StageScene
