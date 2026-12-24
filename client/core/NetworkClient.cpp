#include "NetworkClient.h"

#include <QTimer>

#include <stdexcept>

#include "common/EnvelopeFactory.h"
#include "common/Logger.h"

#include "NetworkWorker.h"

namespace qm {

NetworkClient::NetworkClient(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<qm::proto::Envelope>("qm::proto::Envelope");
}

NetworkClient::~NetworkClient()
{
    shutdown();
}

void NetworkClient::start()
{
    if (m_thread.isRunning())
        return;

    m_worker = new NetworkWorker;
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);

    // Ignore late socket events from a cancelled login or a previous endpoint.
    connect(m_worker, &NetworkWorker::encrypted, this, [this](quint64 id, const QByteArray &cert,
                                                               const QString &local, const QString &peer) {
        if (id != m_generation || state() != State::Connecting) return;
        m_peerCertificate = cert;
        m_localAddress = local;
        m_peerAddress = peer;
        setState(State::Connected);
    });
    connect(m_worker, &NetworkWorker::disconnected, this, [this](quint64 id) {
        if (id != m_generation) return;
        m_peerCertificate.clear();
        m_localAddress.clear();
        m_peerAddress.clear();
        failPending(QStringLiteral("Connection closed"));
        setState(State::Disconnected);
    });
    connect(m_worker, &NetworkWorker::error, this, [this](quint64 id, const QString &message) {
        if (id == m_generation) Q_EMIT errorOccurred(message);
    });
    connect(m_worker, &NetworkWorker::envelope, this, [this](quint64 id, const proto::Envelope &env) {
        if (id == m_generation) onWorkerFrame(env);
    });

    m_thread.start();
}

void NetworkClient::shutdown()
{
    disconnectFromServer();
    if (m_thread.isRunning()) {
        m_thread.quit();
        m_thread.wait(3000);
    }
    m_worker = nullptr;
}

void NetworkClient::connectToServer(const QString &host, quint16 port, const QString &caFile)
{
    m_host = host;
    m_port = port;
    m_caFile = caFile;
    start();
    ++m_generation;
    m_peerCertificate.clear();
    setState(State::Connecting);
    QMetaObject::invokeMethod(m_worker, "connectTo", Qt::QueuedConnection,
                              Q_ARG(QString, host),
                              Q_ARG(quint16, port), Q_ARG(quint64, m_generation));
}

void NetworkClient::disconnectFromServer()
{
    ++m_generation;
    m_peerCertificate.clear();
    failPending(QStringLiteral("Disconnected"));
    if (m_worker) {
        QMetaObject::invokeMethod(m_worker, "disconnectHost", Qt::QueuedConnection);
    }
    setState(State::Disconnected);
}

QFuture<proto::Envelope> NetworkClient::request(proto::Envelope envelope, int timeoutMs)
{
    if (envelope.seq() == 0)
        envelope.set_seq(EnvelopeFactory::nextSeq());

    auto promise = std::make_shared<QPromise<proto::Envelope>>();
    promise->start();
    const quint64 seq = envelope.seq();
    {
        QMutexLocker locker(&m_pendingMutex);
        m_pending.insert(seq, promise);
    }

    QTimer::singleShot(timeoutMs, this, [this, seq] {
        QMutexLocker locker(&m_pendingMutex);
        if (auto p = m_pending.take(seq)) {
            p->setException(std::make_exception_ptr(std::runtime_error("request timeout")));
            p->finish();
        }
    });

    post(envelope);
    return promise->future();
}

void NetworkClient::post(proto::Envelope envelope)
{
    if (envelope.seq() == 0)
        envelope.set_seq(EnvelopeFactory::nextSeq());

    if (!m_worker) {
        Q_EMIT errorOccurred(QStringLiteral("Network not started"));
        return;
    }

    const QByteArray frame = FrameCodec::encode(envelope);
    QMetaObject::invokeMethod(m_worker, "sendFrame", Qt::QueuedConnection,
                              Q_ARG(QByteArray, frame));
}

NetworkClient::State NetworkClient::state() const
{
    return m_state.load();
}

void NetworkClient::onWorkerFrame(const proto::Envelope &envelope)
{
    if (envelope.reply_to() != 0) {
        std::shared_ptr<QPromise<proto::Envelope>> promise;
        {
            QMutexLocker locker(&m_pendingMutex);
            promise = m_pending.take(envelope.reply_to());
        }
        if (promise) {
            promise->addResult(envelope);
            promise->finish();
        } else if (envelope.has_error()) {
            Q_EMIT postFailed(envelope.reply_to(),QString::fromStdString(envelope.error().message()));
        }
        return;
    }
    Q_EMIT envelopeReceived(envelope);
}

void NetworkClient::failPending(const QString &reason)
{
    QMutexLocker locker(&m_pendingMutex);
    for (auto it = m_pending.begin(); it != m_pending.end(); ++it) {
        it.value()->setException(std::make_exception_ptr(std::runtime_error(reason.toStdString())));
        it.value()->finish();
    }
    m_pending.clear();
}

void NetworkClient::setState(State state)
{
    if (m_state.exchange(state) == state)
        return;
    Q_EMIT stateChanged(state);
}

} // namespace qm
