#include "remote-server.hpp"
#include "nera-common.hpp"
#include "qr-code.hpp"

#include <obs-module.h>

#include <QCheckBox>
#include <QDialog>
#include <QFile>
#include <QFormLayout>
#include <QFrame>
#include <QHostAddress>
#include <QJsonDocument>
#include <QLabel>
#include <QImage>
#include <QLineEdit>
#include <QPixmap>
#include <QHBoxLayout>
#include <QNetworkInterface>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSpinBox>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>

namespace {

constexpr int MAX_REQUEST = 64 * 1024;

QByteArray reply(int status, const char *reason, const QByteArray &type, const QByteArray &body)
{
	QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + " " + reason + "\r\n";
	out += "Content-Type: " + type + "\r\n";
	out += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
	out += "Cache-Control: no-store\r\nConnection: close\r\n\r\n";
	return out + body;
}

QByteArray pageFile(const char *name)
{
	char *path = obs_module_file(name);
	if (!path) {
		return QByteArray();
	}
	QFile file(QString::fromUtf8(path));
	bfree(path);
	return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

/* A QR code as a picture, with a quiet border. */
QPixmap qrPixmap(const QString &text, int pixels)
{
	const std::vector<std::vector<bool>> modules = neraQrModules(text.toStdString());
	if (modules.empty()) {
		return QPixmap();
	}
	const int count = static_cast<int>(modules.size());
	const int border = 3;
	QImage image(count + 2 * border, count + 2 * border, QImage::Format_RGB32);
	image.fill(Qt::white);
	for (int y = 0; y < count; ++y) {
		for (int x = 0; x < count; ++x) {
			if (modules[static_cast<size_t>(y)][static_cast<size_t>(x)]) {
				image.setPixel(x + border, y + border, qRgb(0, 0, 0));
			}
		}
	}
	/* Whole pixels per module, so that the squares stay sharp and a phone reads them. */
	const int scale = qMax(1, pixels / image.width());
	return QPixmap::fromImage(image.scaled(image.width() * scale, image.height() * scale, Qt::KeepAspectRatio,
					       Qt::FastTransformation));
}

/* The address a phone on the same network can reach: a private address first. */
QString localAddress()
{
	QString fallback;
	for (const QHostAddress &address : QNetworkInterface::allAddresses()) {
		if (address.protocol() != QAbstractSocket::IPv4Protocol || address.isLoopback()) {
			continue;
		}
		const QString text = address.toString();
		if (text.startsWith(QLatin1String("192.168.")) || text.startsWith(QLatin1String("10.")) ||
		    text.startsWith(QLatin1String("172."))) {
			return text;
		}
		if (fallback.isEmpty()) {
			fallback = text;
		}
	}
	return fallback;
}

QJsonObject loadSettings()
{
	return neraReadJson("remote.json").object();
}

} // namespace

RemoteServer::RemoteServer(Handler h, QObject *parent) : QObject(parent), handler(std::move(h)) {}

bool RemoteServer::running() const
{
	return server && server->isListening();
}

bool RemoteServer::start(quint16 port, const QString &code)
{
	stop();
	accessCode = code;
	server = new QTcpServer(this);
	connect(server, &QTcpServer::newConnection, this, &RemoteServer::accept);
	if (!server->listen(QHostAddress::Any, port)) {
		delete server;
		server = nullptr;
		return false;
	}
	return true;
}

void RemoteServer::stop()
{
	if (server) {
		server->close();
		server->deleteLater();
		server = nullptr;
	}
}

void RemoteServer::accept()
{
	while (server && server->hasPendingConnections()) {
		QTcpSocket *socket = server->nextPendingConnection();
		connect(socket, &QTcpSocket::readyRead, this, [this, socket]() { serve(socket); });
		connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
	}
}

void RemoteServer::serve(QTcpSocket *socket)
{
	const QByteArray data = socket->property("request").toByteArray() + socket->readAll();
	if (data.size() > MAX_REQUEST) {
		socket->disconnectFromHost();
		return;
	}
	const int headerEnd = static_cast<int>(data.indexOf("\r\n\r\n"));
	if (headerEnd < 0) {
		socket->setProperty("request", data);
		return;
	}
	const QList<QByteArray> lines = data.left(headerEnd).split('\n');
	int length = 0;
	for (const QByteArray &line : lines) {
		if (line.toLower().startsWith("content-length:")) {
			length = line.mid(15).trimmed().toInt();
		}
	}
	if (data.size() < headerEnd + 4 + length) {
		socket->setProperty("request", data);
		return;
	}
	const QByteArray body = data.mid(headerEnd + 4, length);
	const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
	const QUrl url = QUrl::fromEncoded(first.value(1));
	const QString path = url.path();

	QByteArray answer;
	if (path == QLatin1String("/")) {
		answer = reply(200, "OK", "text/html; charset=utf-8", pageFile("web/nera-remote.html"));
	} else if (path == QLatin1String("/songs")) {
		answer = reply(200, "OK", "text/html; charset=utf-8", pageFile("web/nera-songs.html"));
	} else if (path == QLatin1String("/stage")) {
		answer = reply(200, "OK", "text/html; charset=utf-8", pageFile("web/nera-stage.html"));
	} else if (path.startsWith(QLatin1String("/api/"))) {
		const QUrlQuery query(url);
		if (query.queryItemValue(QStringLiteral("code")) != accessCode) {
			answer = reply(401, "Unauthorized", "application/json", "{}");
		} else if (path == QLatin1String("/api/songs")) {
			const QJsonArray titles = handler.songs ? handler.songs() : QJsonArray();
			answer = reply(200, "OK", "application/json", QJsonDocument(titles).toJson(QJsonDocument::Compact));
		} else if (handler.query && (path == QLatin1String("/api/search") || path == QLatin1String("/api/notes")) &&
			   first.value(0) == "GET") {
			QJsonObject arguments;
			for (const auto &pair : query.queryItems(QUrl::FullyDecoded)) {
				arguments.insert(pair.first, pair.second);
			}
			answer = reply(200, "OK", "application/json",
				       QJsonDocument(handler.query(path.mid(5), arguments)).toJson(QJsonDocument::Compact));
		} else if (path == QLatin1String("/api/state")) {
			QJsonObject state = handler.state ? handler.state() : QJsonObject();
			answer = reply(200, "OK", "application/json", QJsonDocument(state).toJson(QJsonDocument::Compact));
		} else {
			const QString action = path.mid(5);
			const QJsonObject arguments = QJsonDocument::fromJson(body).object();
			if (handler.act) {
				handler.act(action, arguments);
			}
			answer = reply(200, "OK", "application/json", "{}");
		}
	} else {
		answer = reply(404, "Not Found", "text/plain", "Not found");
	}
	socket->write(answer);
	socket->disconnectFromHost();
}

void neraRemoteAutoStart(RemoteServer *server)
{
	const QJsonObject settings = loadSettings();
	if (settings.value("enabled").toBool(false)) {
		server->start(static_cast<quint16>(settings.value("port").toInt(8765)),
			      settings.value("code").toString());
	}
}

void neraRemoteDialog(QWidget *parent, RemoteServer *server)
{
	QJsonObject settings = loadSettings();
	QString code = settings.value("code").toString();
	if (code.isEmpty()) {
		code = QString::number(QRandomGenerator::global()->bounded(1000, 10000));
	}

	QDialog dialog(parent);
	dialog.setWindowTitle(neraText("Remote.Title"));
	auto *layout = new QVBoxLayout(&dialog);
	layout->setSizeConstraint(QLayout::SetFixedSize);
	layout->setSpacing(12);

	auto *intro = new QLabel(neraText("Remote.Intro"));
	intro->setWordWrap(true);
	intro->setMinimumWidth(540);
	layout->addWidget(intro);

	auto *enabled = new QCheckBox(neraText("Remote.Enable"));
	enabled->setChecked(server->running());
	layout->addWidget(enabled);

	/* Three cards: what to scan, the picture, and the address in small print. */
	auto *cards = new QWidget();
	auto *cardsLayout = new QHBoxLayout(cards);
	cardsLayout->setContentsMargins(0, 0, 0, 0);
	cardsLayout->setSpacing(10);
	struct Card {
		QLabel *picture;
		QLabel *address;
	};
	const auto makeCard = [&](const QString &title, const QString &hint) {
		auto *frame = new QFrame();
		frame->setFrameShape(QFrame::StyledPanel);
		auto *column = new QVBoxLayout(frame);
		column->setSpacing(6);
		auto *heading = new QLabel(QStringLiteral("<b>") + title.toHtmlEscaped() + QStringLiteral("</b>"));
		heading->setAlignment(Qt::AlignCenter);
		auto *picture = new QLabel();
		picture->setAlignment(Qt::AlignCenter);
		auto *caption = new QLabel(hint);
		caption->setAlignment(Qt::AlignCenter);
		caption->setWordWrap(true);
		auto *address = new QLabel();
		address->setAlignment(Qt::AlignCenter);
		address->setWordWrap(true);
		address->setTextInteractionFlags(Qt::TextSelectableByMouse);
		address->setStyleSheet(QStringLiteral("color: #8a93a3; font-size: 11px;"));
		column->addWidget(heading);
		column->addWidget(picture, 0, Qt::AlignCenter);
		column->addWidget(caption);
		column->addWidget(address);
		column->addStretch();
		cardsLayout->addWidget(frame, 1);
		return Card{picture, address};
	};
	const Card controlCard = makeCard(neraText("Remote.CardControl"), neraText("Remote.ScanControl"));
	const Card stageCard = makeCard(neraText("Remote.CardStage"), neraText("Remote.ScanStage"));
	const Card songsCard = makeCard(neraText("Remote.CardSongs"), neraText("Remote.ScanSongs"));
	layout->addWidget(cards);

	auto *options = new QFormLayout();
	auto *codeRow = new QHBoxLayout();
	auto *codeEdit = new QLineEdit(code);
	codeEdit->setMaximumWidth(120);
	auto *newCode = new QPushButton(neraText("Remote.NewCode"));
	codeRow->addWidget(codeEdit);
	codeRow->addWidget(newCode);
	codeRow->addStretch();
	options->addRow(neraText("Remote.Code"), codeRow);
	auto *port = new QSpinBox();
	port->setRange(1024, 65535);
	port->setValue(settings.value("port").toInt(8765));
	port->setMaximumWidth(120);
	options->addRow(neraText("Remote.Port"), port);
	layout->addLayout(options);

	auto *note = new QLabel(neraText("Remote.Note"));
	note->setWordWrap(true);
	note->setStyleSheet(QStringLiteral("color: #8a93a3;"));
	layout->addWidget(note);

	auto *footer = new QHBoxLayout();
	auto *result = new QLabel();
	auto *apply = new QPushButton(neraText("Remote.Apply"));
	apply->setDefault(true);
	footer->addWidget(result, 1);
	footer->addWidget(apply);
	layout->addLayout(footer);

	const auto refresh = [=, &dialog]() {
		const QString host = localAddress();
		const QString base = QStringLiteral("http://") + host + QLatin1Char(':') + QString::number(port->value());
		const QString suffix = QStringLiteral("?code=") + QUrl::toPercentEncoding(codeEdit->text().trimmed());
		const bool show = enabled->isChecked() && !host.isEmpty();
		cards->setVisible(show);
		if (show) {
			const auto fill = [](const Card &card, const QString &url, const QString &shown) {
				const QPixmap pixmap = qrPixmap(url, 150);
				card.picture->setPixmap(pixmap);
				card.picture->setFixedSize(pixmap.size());
				card.address->setText(shown);
			};
			fill(controlCard, base + QStringLiteral("/") + suffix, base + QStringLiteral("/"));
			fill(stageCard, base + QStringLiteral("/stage") + suffix, base + QStringLiteral("/stage"));
			fill(songsCard, base + QStringLiteral("/songs") + suffix, base + QStringLiteral("/songs"));
		}
		dialog.layout()->invalidate();
		dialog.layout()->activate();
	};
	QObject::connect(enabled, &QCheckBox::toggled, &dialog, refresh);
	QObject::connect(port, &QSpinBox::valueChanged, &dialog, refresh);
	QObject::connect(codeEdit, &QLineEdit::textChanged, &dialog, refresh);
	QObject::connect(newCode, &QPushButton::clicked, &dialog, [codeEdit]() {
		codeEdit->setText(QString::number(QRandomGenerator::global()->bounded(1000, 10000)));
	});
	refresh();

	QObject::connect(apply, &QPushButton::clicked, &dialog, [&]() {
		const QString chosen = codeEdit->text().trimmed();
		neraWriteJson("remote.json", QJsonDocument(QJsonObject{{"enabled", enabled->isChecked()},
								      {"port", port->value()},
								      {"code", chosen}}));
		if (enabled->isChecked()) {
			const bool ok = server->start(static_cast<quint16>(port->value()), chosen);
			result->setText(neraText(ok ? "Remote.Started" : "Remote.PortBusy"));
		} else {
			server->stop();
			result->setText(neraText("Remote.Stopped"));
		}
	});
	dialog.exec();
}
