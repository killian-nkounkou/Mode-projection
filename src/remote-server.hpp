#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>

class QTcpServer;
class QWidget;

/* A small web server on the local network: a phone opens the remote control or the stage display in its browser. */
class RemoteServer : public QObject {
public:
	struct Handler {
		std::function<QJsonObject()> state;
		std::function<QJsonArray()> songs;
		/* Answers for the pages that ask something: "search" (q), "notes". */
		std::function<QJsonObject(const QString &what, const QJsonObject &arguments)> query;
		std::function<void(const QString &action, const QJsonObject &arguments)> act;
	};

	explicit RemoteServer(Handler handler, QObject *parent = nullptr);

	bool start(quint16 port, const QString &code);
	void stop();
	bool running() const;

private:
	void accept();
	void serve(class QTcpSocket *socket);

	Handler handler;
	QTcpServer *server = nullptr;
	QString accessCode;
};

/* Settings window: on or off, port, access code and the addresses to type on the phone. */
void neraRemoteDialog(QWidget *parent, RemoteServer *server);

/* Starts the server at launch when it was left on. */
void neraRemoteAutoStart(RemoteServer *server);
