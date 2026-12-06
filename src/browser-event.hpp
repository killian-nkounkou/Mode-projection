#pragma once

#include <obs.h>

#include <QJsonDocument>
#include <QJsonObject>

/* Delivers a DOM event to the page of a browser source. */
inline void sendBrowserEvent(obs_source_t *source, const char *name, const QJsonObject &detail)
{
	const QByteArray json = QJsonDocument(detail).toJson(QJsonDocument::Compact);
	calldata_t data = {};
	calldata_set_string(&data, "eventName", name);
	calldata_set_string(&data, "jsonString", json.constData());
	proc_handler_call(obs_source_get_proc_handler(source), "javascript_event", &data);
	calldata_free(&data);
}
