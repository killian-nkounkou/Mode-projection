#include "nera-backup.hpp"
#include "nera-common.hpp"

#include <QDate>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QFileDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QStringList>

namespace {

/* Everything the panels save in the configuration folder. */
const QStringList &savedFiles()
{
	static const QStringList files = {"settings.json", "options.json",      "songs.json",       "setlist.json", "services.json",
					  "screen-style.json",  "screen-style-song.json",
					  "live-style.json",    "live-style-song.json", "bible.txt"};
	return files;
}

QJsonObject bundle()
{
	QJsonObject files;
	for (const QString &name : savedFiles()) {
		QFile file(neraConfigPath(name.toUtf8().constData()));
		if (file.open(QIODevice::ReadOnly)) {
			files[name] = QString::fromUtf8(file.readAll());
		}
	}
	return QJsonObject{{"nera", 1}, {"files", files}};
}

} // namespace

void neraAutoBackup()
{
	const QString folder = neraConfigPath("backups");
	if (!QDir().mkpath(folder)) {
		return;
	}
	const QString target = folder + QStringLiteral("/NERA-") + QDate::currentDate().toString(Qt::ISODate) + ".nera";
	if (QFile::exists(target)) {
		return;
	}
	const QJsonObject data = bundle();
	if (data.value("files").toObject().isEmpty()) {
		return; /* nothing to protect yet */
	}
	QSaveFile out(target);
	if (out.open(QIODevice::WriteOnly)) {
		out.write(QJsonDocument(data).toJson());
		out.commit();
	}
	const QStringList old = QDir(folder).entryList({"NERA-*.nera"}, QDir::Files, QDir::Name);
	for (int i = 0; i < old.size() - 10; ++i) {
		QFile::remove(folder + QLatin1Char('/') + old.at(i));
	}
}

void neraExportSettings(QWidget *parent)
{
	const QString suggestion = QStringLiteral("NERA-") + QDate::currentDate().toString(Qt::ISODate) + ".nera";
	const QString target = QFileDialog::getSaveFileName(parent, neraText("Nera.ExportTitle"), suggestion,
							    neraText("Nera.BackupFilter"));
	if (target.isEmpty()) {
		return;
	}
	QSaveFile out(target);
	if (!out.open(QIODevice::WriteOnly)) {
		QMessageBox::warning(parent, neraText("Nera.ExportTitle"), neraText("Nera.BackupFailed"));
		return;
	}
	out.write(QJsonDocument(bundle()).toJson());
	if (!out.commit()) {
		QMessageBox::warning(parent, neraText("Nera.ExportTitle"), neraText("Nera.BackupFailed"));
		return;
	}
	QMessageBox::information(parent, neraText("Nera.ExportTitle"), neraText("Nera.ExportDone"));
}

void neraImportSettings(QWidget *parent)
{
	const QString source = QFileDialog::getOpenFileName(parent, neraText("Nera.ImportTitle"), QString(),
							    neraText("Nera.BackupFilter"));
	if (source.isEmpty()) {
		return;
	}
	QFile in(source);
	const QJsonObject root = in.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(in.readAll()).object()
							      : QJsonObject();
	const QJsonObject files = root.value("files").toObject();
	if (!root.contains("nera") || files.isEmpty()) {
		QMessageBox::warning(parent, neraText("Nera.ImportTitle"), neraText("Nera.ImportInvalid"));
		return;
	}
	if (QMessageBox::question(parent, neraText("Nera.ImportTitle"), neraText("Nera.ImportAsk")) !=
	    QMessageBox::Yes) {
		return;
	}
	for (const QString &name : savedFiles()) {
		if (!files.contains(name)) {
			continue;
		}
		QSaveFile out(neraConfigPath(name.toUtf8().constData()));
		if (out.open(QIODevice::WriteOnly)) {
			out.write(files.value(name).toString().toUtf8());
			out.commit();
		}
	}
	QMessageBox::information(parent, neraText("Nera.ImportTitle"), neraText("Nera.ImportDone"));
}

void neraShowHelp(QWidget *parent)
{
	QMessageBox box(parent);
	box.setWindowTitle(neraText("Nera.HelpTitle"));
	box.setTextFormat(Qt::RichText);
	box.setText(neraText("Nera.HelpText"));
	box.exec();
}
