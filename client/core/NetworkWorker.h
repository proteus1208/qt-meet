#pragma once

#include <QObject>

#include "common/FrameCodec.h"

class QSslSocket;

namespace qm {

/// Aim: owns the QSslSocket on the network thread for NetworkClient; frames in, envelopes out.
class NetworkWorker : public QObject
{
    Q_OBJECT

public:
    explicit NetworkWorker(QObject *parent = nullptr);

public Q_SLOTS:
    void connectTo(const QString &host, quint16 port, quint64 generation);
    void disconnectHost();
    void sendFrame(const QByteArray &frame);

Q_SIGNALS:
    void encrypted(quint64 generation, const QByteArray &certificate, const QString &localAddress, const QString &peerAddress);
    void disconnected(quint64 generation);
    void error(quint64 generation, const QString &message);
    void envelope(quint64 generation, const qm::proto::Envelope &env);

private:
    void onReadyRead();

    QSslSocket *m_socket = nullptr;
    quint64 m_generation = 0;
    FrameCodec  m_codec;
};

} // namespace qm
