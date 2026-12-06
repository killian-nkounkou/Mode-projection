#pragma once

#include <obs-module.h>

#include <QByteArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QFile>
#include <QDir>
#include <QString>

/* Small helpers shared by the NERA panel. */
inline QString neraText(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

inline QString neraConfigPath(const char *relative)
{
	char *root = obs_module_config_path("");
	if (root) {
		QDir().mkpath(QString::fromUtf8(root));
	}
	bfree(root);
	char *path = obs_module_config_path(relative);
	const QString result = QString::fromUtf8(path ? path : "");
	bfree(path);
	return result;
}

inline QJsonDocument neraReadJson(const char *name)
{
	QFile file(neraConfigPath(name));
	return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()) : QJsonDocument();
}

/* Written to a temporary file first, so that a crash cannot empty a library. */
inline void neraWriteJson(const char *name, const QJsonDocument &json)
{
	QSaveFile file(neraConfigPath(name));
	if (file.open(QIODevice::WriteOnly)) {
		file.write(json.toJson());
		file.commit();
	}
}
