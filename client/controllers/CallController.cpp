#include "CallController.h"

#include <QAudioDevice>
#include <QCoreApplication>
#include <QFutureWatcher>
#include <QMediaDevices>
#include <QWindowCapture>
#include <QVideoFrame>
#include <QtGlobal>
#include <algorithm>

#include "common/EnvelopeFactory.h"
#include "common/Ids.h"
#include "common/Logger.h"
#include "controllers/SessionController.h"
#include "core/CallEngine.h"
#include "common/ResourceMonitor.h"
#include "core/NetworkClient.h"
#include "media/BandwidthProfile.h"
#include "media/MediaSource.h"
#include "media/CaptureSource.h"
#include "models/ParticipantModel.h"

namespace qm {

CallController::CallController(NetworkClient *network, SessionController *session, CallEngine *engine,
                               ParticipantModel *participants, QObject *parent)
    : QObject(parent)
    , m_network(network)
    , m_session(session)
    , m_engine(engine)
    , m_participants(participants)
{
    connect(&m_desktop,&DesktopShare::shareInvalidated,this,[this] {
        if (m_engine && m_screenSharing) {
            m_engine->setScreenSharing(false);
            Q_EMIT errorOccurred(tr("Display layout changed. Choose a new sharing source."));
        }
    });
    connect(this,&CallController::callEnded,&m_desktop,&DesktopShare::stop);
    connect(m_network, &NetworkClient::envelopeReceived, this, &CallController::onEvent);
    connect(&m_recorder,&SessionRecorder::changed,this,[this] {
        if (m_engine) m_engine->setRecorder(recording() ? &m_recorder : nullptr);
        Q_EMIT recordingChanged();
        postMediaState();
    });
    connect(&m_recorder,&SessionRecorder::saved,this,&CallController::recordingSaved);
    connect(&m_recorder,&SessionRecorder::failed,this,&CallController::errorOccurred);
    connect(m_session, &SessionController::sessionChanged, this, [this] {
        if (!m_session->loggedIn()) {
            hangup();
            setJoining(false);
            m_channels.clear();
            m_stations.clear();
            m_pendingSignals.clear();
            Q_EMIT channelsChanged();
        }
    });
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [this] {
        hangup();
        leaveMeeting();
        leaveChannel();
    });
    if (m_engine) {
        connect(m_engine,&CallEngine::voiceLevel,this,[this](UserId user, int level, bool local) {
            if (local) {
                if (level!=m_localLevel) {
                    m_localLevel=level;
                    Q_EMIT localLevelChanged();
                }
                user=m_session->userId();
            } else if (!user) user=m_peer;
            if (user) m_participants->setLevel(user,level);
        });
        connect(m_engine, &CallEngine::qualityChanged, this, &CallController::qualityChanged);
        connect(m_engine, &CallEngine::errorOccurred, this, &CallController::errorOccurred);
        connect(m_engine, &CallEngine::connectedChanged, this, [this](bool ok) {
            qCInfo(lcRtc) << "Call media connected" << ok;
        });
        connect(m_engine,&CallEngine::shareAudioChanged,this,[this] {
            Q_EMIT shareAudioChanged();
            if (m_engine->isActive()) postMediaState();
        });
        connect(m_engine, &CallEngine::screenSharingChanged, this, [this](bool sharing) {
            if (m_screenSharing == sharing)
                return;
            m_screenSharing = sharing;
            m_participants->setLocalPresentation(sharing);
            if (!sharing) {
                m_shareTarget.clear();
                m_desktop.stop();
            }
            if (m_engine->isActive()) postMediaState();
            Q_EMIT screenSharingChanged();
        });
    }
    refreshDevices();

    m_bandwidthTimer = new QTimer(this);
    m_bandwidthTimer->setSingleShot(true);
    m_bandwidthTimer->setInterval(250);
    connect(m_bandwidthTimer, &QTimer::timeout, this, [this] {
        applyBandwidth();
        if (m_state == State::Watching)
            postChannelBandwidth();
        else
            postMediaState();
    });
}

bool CallController::joining() const
{
    if (m_joining) return true;
    for (auto *item : findChildren<CallController *>(Qt::FindDirectChildrenOnly))
        if (item->m_joining) return true;
    return false;
}

CallController *CallController::createSession()
{
    auto *monitor = m_engine ? new ResourceMonitor : nullptr;
    RtcConfig config;
    config.portRangeBegin = m_session->rtcPortMin();
    config.portRangeEnd = m_session->rtcPortMax();
    auto *engine = monitor ? new CallEngine(m_network,monitor,config) : nullptr;
    auto *people = new ParticipantModel;
    auto *child = new CallController(m_network,m_session,engine,people,this);
    child->m_owner = this;
    if (engine) {
        engine->setParent(child);
        monitor->setParent(engine);
        monitor->start();
    }
    people->setParent(child);
    connect(child,&CallController::joiningChanged,this,&CallController::joiningChanged);
    connect(child,&CallController::meetingJoinFailed,this,&CallController::meetingJoinFailed);
    connect(child,&CallController::errorOccurred,this,&CallController::errorOccurred);
    connect(child,&CallController::callEnded,this,&CallController::callEnded);
    connect(child,&CallController::callEnded,child,&QObject::deleteLater);
    connect(child,&CallController::joiningChanged,child,[child] {
        if (!child->m_joining)
            QTimer::singleShot(0,child,[child] {
                if (!child->m_creating && !child->m_joining && child->state() == State::Idle)
                    child->deleteLater();
            });
    });
    return child;
}

CallController::State CallController::state() const
{
    return m_state;
}

QAbstractItemModel *CallController::participants() const
{
    return m_participants;
}

QString CallController::meetingCode() const
{
    return m_meetingCode;
}

QString CallController::meetingTitle() const
{
    return m_meetingTitle;
}

qint64 CallController::meetingConversationId() const
{
    return qint64(m_meetingConversationId);
}

QString CallController::channelName() const
{
    return m_channelName;
}

QVariantList CallController::channels() const
{
    return m_channels;
}

QString CallController::peerName() const
{
    return m_peerName;
}

qint64 CallController::peerId() const
{
    return qint64(m_peer);
}

bool CallController::micEnabled() const
{
    return m_micEnabled;
}

void CallController::setMicEnabled(bool enabled)
{
    if (m_micEnabled == enabled)
        return;
    if (enabled) {
        if (m_previewCapture && (m_state==State::InCall || m_state==State::InMeeting)) previewDevices(nullptr,false,false);
        auto *owner = m_owner ? m_owner : this;
        if (owner != this) owner->setMicEnabled(false);
        for (auto *s : owner->findChildren<CallController *>(Qt::FindDirectChildrenOnly))
            if (s != this) s->setMicEnabled(false);
    }
    m_micEnabled = enabled;
    if (m_engine)
        m_engine->setMicEnabled(enabled);
    postMediaState();
    Q_EMIT micEnabledChanged();
}

bool CallController::cameraEnabled() const
{
    return m_cameraEnabled;
}

void CallController::setCameraEnabled(bool enabled)
{
    if (m_cameraEnabled == enabled)
        return;
    m_cameraEnabled = enabled;
    if (m_engine)
        m_engine->setCameraEnabled(enabled);
    postMediaState();
    Q_EMIT cameraEnabledChanged();
}

bool CallController::speakerEnabled() const
{
    return m_speakerEnabled;
}

void CallController::setSpeakerEnabled(bool enabled)
{
    if (m_speakerEnabled == enabled)
        return;
    m_speakerEnabled = enabled;
    if (m_engine)
        m_engine->setSpeakerEnabled(enabled);
    Q_EMIT speakerEnabledChanged();
}

bool CallController::screenSharing() const
{
    return m_screenSharing;
}

bool CallController::shareAudio() const { return m_engine && m_engine->shareAudio(); }
bool CallController::canExcludeCallAudio() const { return CallEngine::canExcludeCallAudio(); }
bool CallController::excludesCallAudio() const { return m_engine && m_engine->excludesCallAudio(); }
void CallController::setExcludeCallAudio(bool enabled)
{
    if (!m_engine || enabled==excludesCallAudio()) return;
    m_engine->setExcludeCallAudio(enabled);
    Q_EMIT shareAudioChanged();
}

void CallController::setShareAudio(bool enabled)
{
    if (!m_engine) return;
    if (enabled && (!m_screenSharing || outputAsInput() ||
        (m_state!=State::InCall && m_state!=State::InMeeting))) return;
    m_engine->setShareAudio(enabled);
}

void CallController::setScreenSharing(bool enabled)
{
    if (!m_engine || (m_state != State::InCall && m_state != State::InMeeting))
        return;
    if (enabled) startDesktopSharing("all",-1);
    else m_engine->setScreenSharing(false);
}

void CallController::setShareMode(int mode)
{
    if (mode < 0 || mode > 2 || mode == m_shareMode) return;
    m_shareMode = mode;
    if (m_engine) m_engine->setScreenMode(BandwidthProfile::ScreenMode(mode));
    Q_EMIT shareModeChanged();
}

static QString windowLabel(const QCapturableWindow &window,int number)
{
    const auto title=window.description().trimmed();
    // Some Windows backends only provide an HWND for untitled windows.
    bool handle=false;
    if (title.startsWith("Window 0x")) title.mid(9).toULongLong(&handle,16);
    return handle || title.isEmpty() ? CallController::tr("Window %1").arg(number) : title;
}

QStringList CallController::listShareWindows()
{
    m_shareWindows.clear();
    QStringList names;
    for (const auto &window : QWindowCapture::capturableWindows()) {
        if (!window.isValid() || window.description().trimmed().isEmpty()) continue;
        m_shareWindows.append(window);
        names.append(windowLabel(window,m_shareWindows.size()));
    }
    return names;
}

QCapturableWindow CallController::shareWindowAt(int source) const
{
    return source > 0 ? m_shareWindows.value(source - 1) : QCapturableWindow{};
}

void CallController::startDesktopSharing(const QString &type, int index)
{
    if (!m_engine || !m_engine->isActive() || m_screenSharing ||
            (m_state != State::InCall && m_state != State::InMeeting)) return;
    const auto source = m_desktop.source(type,index);
    if (source.location.isEmpty()) {
        Q_EMIT errorOccurred(tr("This screen selection is unavailable. Choose a source again."));
        return;
    }
    m_shareTarget = source.displayName;
    m_engine->setCamera(source);
    if (m_engine->isScreenSharing()) m_desktop.started(type == "area");
    else m_shareTarget.clear();
}

void CallController::startSharing(int source)
{
    if (!m_engine || m_screenSharing || (m_state != State::InCall && m_state != State::InMeeting)) return;
    if (source == 0) return setScreenSharing(true);
    // Resolve against the exact native window chosen in this dialog. Never
    // search by title, which can be duplicated or change between clicks.
    const auto window = shareWindowAt(source);
    if (source < 1 || !window.isValid() || !QWindowCapture::capturableWindows().contains(window)) {
        Q_EMIT errorOccurred(tr("The window closed. Refresh the window list and choose another."));
        return;
    }
    m_shareTarget = windowLabel(window,source);
    m_engine->shareWindow(window);
}

qreal CallController::micVolume() const
{
    return m_micVolume;
}

void CallController::setMicVolume(qreal volume)
{
    volume = qBound(0.0, volume, 1.0);
    if (qFuzzyCompare(m_micVolume, volume))
        return;
    m_micVolume = volume;
    if (m_engine)
        m_engine->setMicVolume(volume);
    Q_EMIT micVolumeChanged();
}

qreal CallController::speakerVolume() const
{
    return m_speakerVolume;
}

void CallController::setSpeakerVolume(qreal volume)
{
    volume = qBound(0.0, volume, 1.0);
    if (qFuzzyCompare(m_speakerVolume, volume))
        return;
    m_speakerVolume = volume;
    if (m_engine)
        m_engine->setSpeakerVolume(volume);
    Q_EMIT speakerVolumeChanged();
}

QStringList CallController::videoDevices() const
{
    QStringList names;
    names.reserve(m_videoSources.size());
    for (const SourceSpec &spec : m_videoSources)
        names.append(spec.displayName.isEmpty() ? spec.location : spec.displayName);
    return names;
}

bool CallController::hasMicrophone() const
{
    return m_microphoneIndex >= 0 && m_microphoneIndex < m_microphones.size()
        && !m_microphones.at(m_microphoneIndex).location.isEmpty();
}

QStringList CallController::microphoneDevices() const
{
    QStringList names;
    names.reserve(m_microphones.size());
    for (const SourceSpec &spec : m_microphones)
        names.append(spec.displayName.isEmpty() ? spec.location : spec.displayName);
    return names;
}

QStringList CallController::speakerDevices() const
{
    return m_speakerNames;
}

int CallController::videoIndex() const
{
    return m_videoIndex;
}

void CallController::setVideoIndex(int index)
{
    if (index < 0 || index >= m_videoSources.size() || index == m_videoIndex)
        return;
    m_videoIndex = index;
    const SourceSpec &spec = m_videoSources.at(index);
    if (m_engine)
        m_engine->setCamera(spec);
    Q_EMIT deviceSelectionChanged();
}

int CallController::microphoneIndex() const
{
    return m_microphoneIndex;
}

void CallController::setMicrophoneIndex(int index)
{
    if (index < 0 || index >= m_microphones.size() || index == m_microphoneIndex)
        return;
    if (index>=m_loopbackStart && shareAudio()) {
        Q_EMIT errorOccurred(tr("Computer sound is already shared. Turn it off in sharing settings first."));
        Q_EMIT deviceSelectionChanged();
        return;
    }
    m_microphoneIndex = index;
    if (m_engine)
        m_engine->setMicrophone(m_microphones.at(index));
    Q_EMIT deviceSelectionChanged();
}

int CallController::speakerIndex() const
{
    return m_speakerIndex;
}

void CallController::setSpeakerIndex(int index)
{
    if (index < 0 || index >= m_speakerIds.size() || index == m_speakerIndex)
        return;
    m_speakerIndex = index;
    if (m_engine)
        m_engine->setSpeakerId(m_speakerIds.at(index));
    Q_EMIT deviceSelectionChanged();
}

void CallController::setAutomaticQuality(bool enabled)
{
    if (m_automaticQuality == enabled)
        return;
    m_automaticQuality = enabled;
    if (m_engine)
        m_engine->setAutomaticQuality(enabled);
    Q_EMIT qualityChanged();
}

QVariantMap CallController::quality() const
{
    const auto profile = m_engine && m_engine->isActive() ? m_engine->bandwidthProfile()
        : BandwidthProfile::fromVideoBitrateKbps(m_bandwidthKbps);
    const auto sent = m_engine ? m_engine->outgoingQuality() : AdaptiveBitrate::Sample{};
    const auto received = m_engine ? m_engine->incomingQuality() : AdaptiveBitrate::Sample{};
    const bool outbound = m_state != State::Watching && sent.valid;
    const auto &sample = outbound ? sent : received;
    const auto size = m_engine ? m_engine->receivedSize() : QSize{};
    return {
        {"valid", sample.valid}, {"outbound", outbound},
        {"multicast", m_engine && m_engine->receivingMulticast()},
        {"renderer", ResourceMonitor::rendererName()},
        {"cpu", m_engine ? m_engine->cpuPercent() : -1},
        {"encoder", m_engine ? m_engine->encoderName() : QString{}},
        {"decoder", m_engine ? m_engine->decoderName() : QString{}},
        {"encodeUs", m_engine ? m_engine->encodeUs() : 0},
        {"decodeUs", m_engine ? m_engine->decodeUs() : 0},
        {"deviceLimited", m_engine && m_engine->deviceLimited()},
        {"receiverLimited", m_engine && m_engine->receiverLimited()},
        {"loss", sample.lossPermille / 10.0}, {"jitter", sample.jitterMs},
        {"delay", sample.delayGrowthMs}, {"delivered", sample.videoKbps},
        {"target", profile.videoBitrate / 1000}, {"width", profile.width},
        {"height", profile.height}, {"fps", profile.fps},
        {"receivedWidth", size.width()}, {"receivedHeight", size.height()}
    };
}

int CallController::bandwidthKbps() const
{
    return m_bandwidthKbps;
}

void CallController::setBandwidthKbps(int kbps)
{
    const int clamped = qBound(bandwidthMinKbps(), kbps, bandwidthMaxKbps());
    if (clamped == m_bandwidthKbps)
        return;
    m_bandwidthKbps = clamped;
    Q_EMIT qualityChanged();
    Q_EMIT bandwidthChanged();
    scheduleBandwidthApply();
}

int CallController::bandwidthMinKbps() const
{
    return 200;
}

int CallController::bandwidthMaxKbps() const
{
    return 4000;
}

QString CallController::bandwidthLabel() const
{
    const BandwidthProfile profile = BandwidthProfile::fromVideoBitrateKbps(m_bandwidthKbps);
    if (m_bandwidthKbps >= 1000) {
        return QStringLiteral("%1×%2 @ %3 fps · %4 Mbps")
            .arg(profile.width)
            .arg(profile.height)
            .arg(profile.fps)
            .arg(m_bandwidthKbps / 1000.0, 0, 'f', 1);
    }
    return QStringLiteral("%1×%2 @ %3 fps · %4 kbps")
        .arg(profile.width)
        .arg(profile.height)
        .arg(profile.fps)
        .arg(m_bandwidthKbps);
}

int CallController::bandwidthIndex() const
{
    return BandwidthProfile::fromVideoBitrateKbps(m_bandwidthKbps).tier;
}

void CallController::setBandwidthIndex(int index)
{
    setBandwidthKbps(bandwidthKbpsForIndex(index));
}

int CallController::bandwidthKbpsForIndex(int index)
{
    switch (index) {
    case 0:
        return 500;
    case 2:
        return 2500;
    case 3:
        return 4000;
    case 1:
    default:
        return 1200;
    }
}

void CallController::applyBandwidth()
{
    if (!m_engine)
        return;
    m_engine->setTargetVideoBitrate(m_bandwidthKbps * 1000);
}

void CallController::scheduleBandwidthApply()
{
    if (m_bandwidthTimer)
        m_bandwidthTimer->start();
    else {
        applyBandwidth();
        if (m_state == State::Watching)
            postChannelBandwidth();
        else
            postMediaState();
    }
}

void CallController::postChannelBandwidth()
{
    if (m_sessionId.isEmpty() || !m_session->loggedIn() || m_state != State::Watching)
        return;
    proto::Envelope env = EnvelopeFactory::request();
    auto *req = env.mutable_channel_bandwidth();
    req->set_channel_id(m_sessionId.toStdString());
    req->set_bandwidth_kbps(uint32_t(m_bandwidthKbps));
    m_network->post(env);
}

void CallController::selectChannelAudio(int index)
{
    if (m_state != State::Watching || index < 0 || index >= m_channelAudioChoices.size()
        || m_channelAudioIndex == index || !m_session->loggedIn()) return;
    auto env = EnvelopeFactory::request();
    auto *req = env.mutable_channel_bandwidth();
    req->set_channel_id(m_sessionId.toStdString());
    req->set_audio_choice(index + 1);
    m_network->post(env);
    m_channelAudioIndex = index;
    Q_EMIT channelChanged();
}

void CallController::refreshDevices()
{
    // A screen is never a fallback camera. Sharing requires an explicit action.
    m_videoSources.clear();
    for (SourceSpec cam : MediaSource::enumerateCameras()) {
        if (!cam.displayName.startsWith(QStringLiteral("Camera")))
            cam.displayName = QStringLiteral("Camera — %1")
                                  .arg(cam.displayName.isEmpty() ? cam.location : cam.displayName);
        m_videoSources.append(cam);
    }
    const auto inputs = MediaSource::enumerateMicrophones();
    const auto loopbacks = MediaSource::enumerateSystemAudio(inputs);
    const auto previousInput = m_microphones.value(m_microphoneIndex);
    m_microphones.clear();
    for (const auto &mic : inputs) {
        const bool loopback = std::any_of(loopbacks.cbegin(), loopbacks.cend(), [&](const auto &source) {
            return source.location == mic.location && source.format == mic.format;
        });
        if (!loopback)
            m_microphones.append(mic);
    }
    if (m_microphones.isEmpty())
        m_microphones.append(SourceSpec{});
    if (m_microphones.first().location.isEmpty())
        m_microphones.first().displayName = tr("No microphone");
    m_loopbackStart = m_microphones.size();
    m_microphones.append(loopbacks);

    m_speakerIds={QString()};
    m_speakerNames={tr("System default output")};

    if (m_videoIndex < 0 || m_videoIndex >= m_videoSources.size())
        m_videoIndex = 0;
    // Reordering a device list must never select a loopback by accident.
    m_microphoneIndex = 0;
    for (int i = 0; i < m_microphones.size(); ++i) {
        const auto &input = m_microphones.at(i);
        if (previousInput.format == input.format && previousInput.location == input.location) {
            m_microphoneIndex = i;
            break;
        }
    }
    m_speakerIndex=0;

    applySelectedDevices();
    Q_EMIT devicesChanged();
    Q_EMIT deviceSelectionChanged();
}

void CallController::applySelectedDevices()
{
    if (!m_engine)
        return;
    if (m_videoIndex >= 0 && m_videoIndex < m_videoSources.size())
        m_engine->setCamera(m_videoSources.at(m_videoIndex));
    if (m_microphoneIndex >= 0 && m_microphoneIndex < m_microphones.size())
        m_engine->setMicrophone(m_microphones.at(m_microphoneIndex));
    if (m_speakerIndex >= 0 && m_speakerIndex < m_speakerIds.size())
        m_engine->setSpeakerId(m_speakerIds.at(m_speakerIndex));
    m_engine->setMicEnabled(m_micEnabled);
    m_engine->setCameraEnabled(m_cameraEnabled);
    m_engine->setSpeakerEnabled(m_speakerEnabled);
    m_engine->setMicVolume(m_micVolume);
    m_engine->setSpeakerVolume(m_speakerVolume);
    applyBandwidth();
}

void CallController::callUser(qint64 userId, const QString &displayName, bool video)
{
    if (!m_session->loggedIn() || !userId) return;
    if (!m_owner) {
        for (auto *session : findChildren<CallController *>(Qt::FindDirectChildrenOnly))
            if (session->peerId() == userId) { Q_EMIT windowRequested(session); return; }
        if (peerId() == userId) { Q_EMIT windowRequested(this); return; }
        if (m_state != State::Idle || m_joining)
            return createSession()->callUser(userId,displayName,video);
    }

    setBandwidthKbps(m_session->defaultCallBitrateKbps());
    m_sessionId = Ids::uuid();
    m_peer = UserId(userId);
    m_peerName = displayName;
    m_video = video;

    proto::Envelope env = EnvelopeFactory::request();
    auto *inv = env.mutable_call_invite();
    inv->set_call_id(m_sessionId.toStdString());
    inv->set_from_user_id(m_session->userId());
    inv->set_to_user_id(m_peer);
    inv->set_kind(video ? proto::CALL_VIDEO : proto::CALL_AUDIO);
    setInitialMedia(true, video);
    auto *watcher = new QFutureWatcher<proto::Envelope>(this);
    const QString callId = m_sessionId;
    connect(watcher, &QFutureWatcher<proto::Envelope>::finished, this, [this, watcher, callId] {
        watcher->deleteLater();
        if (callId != m_sessionId || m_state != State::Outgoing)
            return;
        QString reason;
        try {
            const auto reply = watcher->result();
            if (reply.has_call_invite())
                return;
            reason = reply.has_error() ? QString::fromStdString(reply.error().message())
                                       : tr("Could not start the call.");
        } catch (const std::exception &ex) {
            reason = QString::fromUtf8(ex.what());
        }
        hangup();
        Q_EMIT errorOccurred(reason);
    });
    watcher->setFuture(m_network->request(env));
    QTimer::singleShot(45000, this, [this, callId] {
        if (m_state == State::Outgoing && m_sessionId == callId) {
            hangup();
            Q_EMIT errorOccurred(tr("No answer. Try calling again later."));
        }
    });

    m_participants->clear();
    proto::Participant local;
    local.mutable_user()->set_id(m_session->userId());
    local.mutable_user()->set_display_name(m_session->displayName().toStdString());
    local.set_audio_on(true);
    local.set_video_on(video);
    proto::Participant remote;
    remote.mutable_user()->set_id(m_peer);
    remote.mutable_user()->set_display_name(displayName.toStdString());
    remote.set_audio_on(true);
    remote.set_video_on(video);
    m_participants->setParticipants({local,remote},m_session->userId());

    setState(State::Outgoing);
}

void CallController::acceptCall()
{
    if (m_state != State::Incoming || m_sessionId.isEmpty())
        return;

    setBandwidthKbps(m_session->defaultCallBitrateKbps());
    proto::Envelope env = EnvelopeFactory::request();
    auto *ans = env.mutable_call_answer();
    ans->set_call_id(m_sessionId.toStdString());
    ans->set_accepted(true);
    m_network->post(env);

    applySelectedDevices();
    if (m_engine)
        m_engine->startSession(m_sessionId, true, m_cameraEnabled);
    flushPendingSignals();
    setState(State::InCall);
    postMediaState();
}

void CallController::rejectCall()
{
    if (m_state != State::Incoming || m_sessionId.isEmpty())
        return;
    proto::Envelope env = EnvelopeFactory::request();
    auto *ans = env.mutable_call_answer();
    ans->set_call_id(m_sessionId.toStdString());
    ans->set_accepted(false);
    m_network->post(env);
    finishCall(QStringLiteral("rejected"));
}

void CallController::hangup()
{
    if (m_state == State::Idle)
        return;

    if (m_state == State::InMeeting) {
        leaveMeeting();
        return;
    }
    if (m_state == State::Watching) {
        leaveChannel();
        return;
    }

    if (!m_sessionId.isEmpty() && m_session->loggedIn()) {
        proto::Envelope env = EnvelopeFactory::request();
        auto *h = env.mutable_call_hangup();
        h->set_call_id(m_sessionId.toStdString());
        h->set_reason("hangup");
        m_network->post(env);
    }
    finishCall(QStringLiteral("hangup"));
}

void CallController::finishCall(const QString &reason)
{
    if (m_engine)
        m_engine->stopSession();
    m_participants->clear();
    m_pendingSignals.clear();
    m_sessionId.clear();
    m_peer = 0;
    m_peerName.clear();
    if (m_screenSharing) {
        m_screenSharing = false;
        Q_EMIT screenSharingChanged();
    }
    setState(State::Idle);
    Q_EMIT callEnded(reason);
}

void CallController::setInitialMedia(bool audio, bool video)
{
    // Never broadcast a live device to a second room on entry.
    auto *owner = m_owner ? m_owner : this;
    bool other = owner != this && owner->m_state != State::Idle && owner->m_state != State::Watching;
    for (auto *s : owner->findChildren<CallController *>(Qt::FindDirectChildrenOnly))
        other |= s != this && s->m_state != State::Idle && s->m_state != State::Watching;
    m_micEnabled = audio && hasMicrophone() && !other;
    m_cameraEnabled = video && !other;
    Q_EMIT micEnabledChanged();
    Q_EMIT cameraEnabledChanged();
}

void CallController::setJoining(bool joining)
{
    if (joining && m_previewCapture) previewDevices(nullptr,false,false);
    if (m_joining == joining)
        return;
    m_joining = joining;
    if (!joining) m_creating = false;
    Q_EMIT joiningChanged();
}

void CallController::createMeeting(const QString &title, bool video, bool audio, qint64 group)
{
    if (!m_session->loggedIn() || joining()) return;
    if (!m_owner && m_state != State::Idle) return createSession()->createMeeting(title,video,audio,group);

    setBandwidthKbps(m_session->defaultMeetingBitrateKbps());
    m_video = video;
    setInitialMedia(audio, video);

    proto::Envelope env = EnvelopeFactory::request();
    auto *req = env.mutable_meeting_create();
    req->set_group_id(group);
    req->set_title(title.trimmed().toStdString());
    req->set_video(video);

    m_creating = true;
    setJoining(true);
    auto *watcher = new QFutureWatcher<proto::Envelope>(this);
    connect(watcher, &QFutureWatcher<proto::Envelope>::finished, this, [this, watcher, video] {
        watcher->deleteLater();
        if (!m_joining || !m_session->loggedIn())
            return;
        try {
            const proto::Envelope reply = watcher->result();
            if (reply.has_error()) {
                setJoining(false);
                Q_EMIT errorOccurred(QString::fromStdString(reply.error().message()));
                return;
            }
            if (reply.has_meeting_created()) {
                m_sessionId = QString::fromStdString(reply.meeting_created().meeting_id());
                m_meetingCode = QString::fromStdString(reply.meeting_created().code());
                Q_EMIT meetingChanged();
            }
            if (!reply.has_meeting_created()) setJoining(false);
            // MeetingJoined arrives as a separate event and starts media.
            Q_UNUSED(video)
        } catch (const std::exception &ex) {
            setJoining(false);
            Q_EMIT errorOccurred(QString::fromUtf8(ex.what()));
        }
    });
    watcher->setFuture(m_network->request(env, 15000));
}

void CallController::joinMeeting(const QString &code, bool audio, bool video)
{
    if (!m_session->loggedIn() || joining()) return;
    if (code.trimmed().isEmpty()) { Q_EMIT errorOccurred(tr("Enter a meeting code")); return; }
    if (!m_owner) {
        auto sessions = findChildren<CallController *>(Qt::FindDirectChildrenOnly);
        sessions.append(this);
        for (auto *s : sessions) {
            if (s->m_state == State::InMeeting && s->m_meetingCode.compare(code.trimmed(), Qt::CaseInsensitive) == 0) {
                Q_EMIT windowRequested(s);
                return;
            }
        }
    }
    if (!m_owner && m_state != State::Idle) return createSession()->joinMeeting(code,audio,video);
    setBandwidthKbps(m_session->defaultMeetingBitrateKbps());
    const QString trimmed = code.trimmed();
    if (trimmed.isEmpty()) {
        Q_EMIT errorOccurred(QStringLiteral("Enter a meeting code"));
        return;
    }

    m_video = video;
    setInitialMedia(audio, video);

    proto::Envelope env = EnvelopeFactory::request();
    auto *req = env.mutable_meeting_join();
    req->set_code(trimmed.toStdString());
    req->set_audio(m_micEnabled);
    req->set_video(video);

    setJoining(true);
    auto *watcher = new QFutureWatcher<proto::Envelope>(this);
    connect(watcher, &QFutureWatcher<proto::Envelope>::finished, this, [this, watcher, video, trimmed] {
        watcher->deleteLater();
        if (!m_joining || !m_session->loggedIn())
            return;
        setJoining(false);
        try {
            const proto::Envelope reply = watcher->result();
            if (reply.has_error()) {
                const auto error = reply.error().code();
                if (error == proto::ERR_BUSY || error == proto::ERR_NOT_FOUND || error == proto::ERR_INTERNAL)
                    Q_EMIT meetingJoinFailed(trimmed);
                Q_EMIT errorOccurred(QString::fromStdString(reply.error().message()));
                return;
            }
            if (reply.has_meeting_joined())
                enterMeeting(reply.meeting_joined(), video);
        } catch (const std::exception &ex) {
            Q_EMIT meetingJoinFailed(trimmed);
            Q_EMIT errorOccurred(QString::fromUtf8(ex.what()));
        }
    });
    watcher->setFuture(m_network->request(env, 15000));
}

void CallController::leaveMeeting()
{
    if (m_state != State::InMeeting && m_state != State::Idle)
        return;
    if (m_state == State::Idle)
        return;

    if (!m_sessionId.isEmpty() && m_session->loggedIn()) {
        proto::Envelope env = EnvelopeFactory::request();
        env.mutable_meeting_leave()->set_meeting_id(m_sessionId.toStdString());
        m_network->post(env);
    }
    if (m_engine)
        m_engine->stopSession();
    m_participants->clear();
    m_pendingSignals.clear();
    m_sessionId.clear();
    m_meetingCode.clear();
    m_meetingTitle.clear();
    m_meetingConversationId = 0;
    if (m_screenSharing) {
        m_screenSharing = false;
        Q_EMIT screenSharingChanged();
    }
    setState(State::Idle);
    Q_EMIT meetingChanged();
    Q_EMIT callEnded(QStringLiteral("left"));
}

void CallController::requestChannelPreview(const QString &id)
{
    if (!m_session->loggedIn() || id.isEmpty() || m_previewRequests.contains(id) || m_previewRequests.size()>=3) return;
    m_previewRequests.insert(id);
    auto request=EnvelopeFactory::request();
    request.mutable_channel_list_req()->set_preview_id(id.toStdString());
    auto *job=new QFutureWatcher<proto::Envelope>(this);
    connect(job,&QFutureWatcherBase::finished,this,[this,job,id,uid=m_session->userId()] {
        job->deleteLater();
        m_previewRequests.remove(id);
        if (!m_session->loggedIn() || uid!=m_session->userId()) return;
        QString url;
        try {
            const auto result=job->result();
            const auto &bytes=result.channel_list_res().preview_jpeg();
            if (!bytes.empty() && bytes.size()<=65536)
                url="data:image/jpeg;base64,"+QString::fromLatin1(QByteArray::fromStdString(bytes).toBase64());
        } catch (const std::exception &) { /* A thumbnail timeout must not interrupt playback. */ }
        Q_EMIT channelPreviewReady(id,url);
    });
    job->setFuture(m_network->request(request,5000));
}

void CallController::refreshChannels(const QString &openHandle)
{
    if (!m_session->loggedIn())
        return;

    proto::Envelope env = EnvelopeFactory::request();
    env.mutable_channel_list_req();

    auto *watcher = new QFutureWatcher<proto::Envelope>(this);
    connect(watcher, &QFutureWatcher<proto::Envelope>::finished, this, [this, watcher, openHandle, user=m_session->userId()] {
        watcher->deleteLater();
        try {
            const proto::Envelope reply = watcher->result();
            if (reply.has_error()) {
                Q_EMIT errorOccurred(QString::fromStdString(reply.error().message()));
                return;
            }
            if (!reply.has_channel_list_res() || user!=m_session->userId())
                return;
            m_channels.clear();
            readStations(reply.channel_list_res().directory());
            for (const auto &ch : reply.channel_list_res().channels())
                upsertChannelInfo(ch);
            Q_EMIT channelsChanged();
            if (!openHandle.isEmpty()) {
                for (const auto &entry:std::as_const(m_channels)) {
                    const auto channel=entry.toMap();
                    if (channel.value("handle").toString().compare(openHandle,Qt::CaseInsensitive)==0) {
                        joinChannel(channel.value("id").toString());
                        return;
                    }
                }
                Q_EMIT errorOccurred(tr("This live channel no longer exists."));
            }
        } catch (const std::exception &ex) {
            Q_EMIT errorOccurred(QString::fromUtf8(ex.what()));
        }
    });
    watcher->setFuture(m_network->request(env, 15000));
}

void CallController::joinChannel(const QString &channelId)
{
    if (!m_session->loggedIn() || joining()) return;
    if (channelId.trimmed().isEmpty()) return;
    if (!m_owner) {
        auto sessions = findChildren<CallController *>(Qt::FindDirectChildrenOnly);
        sessions.append(this);
        for (auto *s : sessions) {
            if (s->m_state == State::Watching && s->m_sessionId == channelId.trimmed()) {
                Q_EMIT windowRequested(s);
                return;
            }
        }
    }
    if (!m_owner && m_state != State::Idle) return createSession()->joinChannel(channelId);
    const QString id = channelId.trimmed();
    if (id.isEmpty())
        return;

    proto::Envelope env = EnvelopeFactory::request();
    auto *req = env.mutable_channel_join();
    req->set_channel_id(id.toStdString());
    req->set_bandwidth_kbps(uint32_t(bandwidthKbps()));

    setJoining(true);
    auto *watcher = new QFutureWatcher<proto::Envelope>(this);
    connect(watcher, &QFutureWatcher<proto::Envelope>::finished, this, [this, watcher] {
        watcher->deleteLater();
        if (!m_joining || !m_session->loggedIn())
            return;
        setJoining(false);
        try {
            const proto::Envelope reply = watcher->result();
            if (reply.has_error()) {
                Q_EMIT errorOccurred(QString::fromStdString(reply.error().message()));
                return;
            }
            if (reply.has_channel_joined())
                onChannelJoined(reply.channel_joined());
        } catch (const std::exception &ex) {
            Q_EMIT errorOccurred(QString::fromUtf8(ex.what()));
        }
    });
    watcher->setFuture(m_network->request(env, 15000));
}

bool CallController::recordingAllowed() const
{
    return m_state==State::InMeeting || m_state==State::InCall
        || (m_state==State::Watching && m_channelRecordable);
}

bool CallController::startRecording(QQuickItem *stage,const QString &directory)
{
    if (!recordingAllowed() || !m_session->loggedIn() || m_recorder.busy()) return false;
    if (m_state==State::Watching)
        return m_engine && m_recorder.start(nullptr,"Channel",m_channelVideo,m_channelAudio,directory);
    if (!stage || !stage->window() || !stage->isVisible()) return false;
    return m_recorder.start(stage,m_state==State::InCall ? "Call" : "Meeting",true,true,directory);
}

void CallController::stopRecording()
{
    m_recorder.stop();
}

void CallController::leaveChannel()
{
    if (m_state != State::Watching)
        return;

    if (!m_sessionId.isEmpty() && m_session->loggedIn()) {
        proto::Envelope env = EnvelopeFactory::request();
        env.mutable_channel_leave()->set_channel_id(m_sessionId.toStdString());
        m_network->post(env);
    }
    if (m_engine)
        m_engine->stopSession();
    m_participants->clear();
    m_pendingSignals.clear();
    m_sessionId.clear();
    m_channelName.clear();
    m_channelPublisher = 0;
    setState(State::Idle);
    Q_EMIT channelChanged();
    Q_EMIT callEnded(QStringLiteral("left-channel"));
}

void CallController::setChannelBandwidth(int bandwidthKbps)
{
    setBandwidthKbps(bandwidthKbps);
}

void CallController::attachVideoSink(qint64 userId, QVideoSink *sink)
{
    if (m_engine)
        // A synthetic publisher ID can exceed the integer precision of QML numbers.
        m_engine->attachRemoteSink(m_channelPublisher ? m_channelPublisher : UserId(userId), sink);
}

void CallController::detachVideoSink(qint64 userId)
{
    if (m_engine)
        m_engine->detachRemoteSink(m_channelPublisher ? m_channelPublisher : UserId(userId));
}

void CallController::previewDevices(QVideoSink *sink,bool video,bool audio)
{
    delete m_previewCapture;
    m_previewCapture=nullptr;
    if (m_previewLevel) { m_previewLevel=0; Q_EMIT previewLevelChanged(); }
    if (sink) sink->setVideoFrame({});
    const bool testMic=(m_state==State::InCall || m_state==State::InMeeting)
        && audio && !video && !m_micEnabled && !sink;
    if (!testMic && (m_state!=State::Idle || m_joining || !sink)) return;
    video=video && m_videoIndex>=0 && m_videoIndex<m_videoSources.size();
    audio=audio && hasMicrophone();
    if (!video && !audio) return;
    // Local capture only. No encoder, RTC transport, or microphone monitoring.
    auto *capture=m_previewCapture=new CaptureSource(this);
    capture->open(video ? m_videoSources.at(m_videoIndex) : SourceSpec{},
                  audio ? m_microphones.at(m_microphoneIndex) : SourceSpec{});
    capture->setVideoEnabled(video);
    capture->setAudioEnabled(audio);
    // DirectShow may reject a forced preview size or frame rate. Let the device choose its native mode.
    capture->setPreviewSink(sink);
    if (sink) connect(sink,&QObject::destroyed,capture,[this]{ previewDevices(nullptr,false,false); });
    if (testMic) {
        connect(capture,&CaptureSource::errorOccurred,this,[this,source=QPointer<CaptureSource>(capture)](const QString &message) {
            if (source && source==m_previewCapture) Q_EMIT errorOccurred(message);
        },Qt::QueuedConnection);
    } else connect(capture,&CaptureSource::errorOccurred,this,&CallController::previewError);
    if (audio) {
        auto *meter=new QTimer(capture);
        auto peak=std::make_shared<int>(0);
        connect(capture,&CaptureSource::audioFrame,capture,[peak](const FrameRef &frame){
            *peak=qMax(*peak,CallEngine::audioMeter(frame.get()));
        });
        connect(meter,&QTimer::timeout,capture,[this,peak]{
            if (m_previewLevel!=*peak) { m_previewLevel=*peak; Q_EMIT previewLevelChanged(); }
            *peak=0;
        });
        meter->start(90);
    }
    capture->start();
}

void CallController::attachPresentation(qint64 userId,QVideoSink *sink)
{
    if (!m_engine) return;
    if (UserId(userId)==m_session->userId()) m_engine->setScreenPreview(sink);
    else m_engine->attachScreenSink(UserId(userId),sink);
}

void CallController::attachLocalPreview(QVideoSink *sink)
{
    if (m_engine)
        m_engine->setLocalPreview(sink);
}

void CallController::onEvent(const proto::Envelope &envelope)
{
    switch (envelope.body_case()) {
    case proto::Envelope::kCallInvite:
        if (!m_owner) onCallInvite(envelope.call_invite());
        break;
    case proto::Envelope::kCallAnswer:
        onCallAnswer(envelope.call_answer());
        break;
    case proto::Envelope::kCallHangup:
        onCallHangup(envelope.call_hangup());
        break;
    case proto::Envelope::kRtcSignal:
        if (m_engine && m_engine->isActive())
            m_engine->applySignal(envelope.rtc_signal());
        else if ((m_joining || m_sessionId == QString::fromStdString(envelope.rtc_signal().session_id()))
                 && m_pendingSignals.size() < 256)
            m_pendingSignals.append(envelope.rtc_signal());
        break;
    case proto::Envelope::kMeetingCreated:
        if (!m_creating) break;
        m_sessionId = QString::fromStdString(envelope.meeting_created().meeting_id());
        m_meetingCode = QString::fromStdString(envelope.meeting_created().code());
        Q_EMIT meetingChanged();
        break;
    case proto::Envelope::kMeetingJoined:
        if (m_creating) {
            m_creating = false;
            onMeetingJoined(envelope.meeting_joined());
        }
        break;
    case proto::Envelope::kChannelJoined:
        if (m_joining) onChannelJoined(envelope.channel_joined());
        break;
    case proto::Envelope::kStationDirectory:
        if (m_session->loggedIn()) {
            readStations(envelope.station_directory());
            Q_EMIT channelsChanged();
        }
        break;
    case proto::Envelope::kChannelEvt:
        onChannelEvent(envelope.channel_evt());
        break;
    case proto::Envelope::kParticipantEvt:
        onParticipantEvent(envelope.participant_evt());
        break;
    case proto::Envelope::kError:
        Q_EMIT errorOccurred(QString::fromStdString(envelope.error().message()));
        break;
    default:
        break;
    }
}

void CallController::onCallInvite(const proto::CallInvite &invite)
{
    if (invite.to_user_id() != m_session->userId())
        return;
    if (m_state != State::Idle || m_joining) {
        if (!m_owner) createSession()->onCallInvite(invite);
        return;
    }

    m_sessionId = QString::fromStdString(invite.call_id());
    m_peer = invite.from_user_id();
    m_peerName = QString::fromStdString(invite.from_display_name()).trimmed();
    if (m_peerName.isEmpty())
        m_peerName = QStringLiteral("User %1").arg(m_peer);
    m_video = invite.kind() == proto::CALL_VIDEO;
    setInitialMedia(true, m_video);

    m_participants->clear();
    proto::Participant local;
    local.mutable_user()->set_id(m_session->userId());
    local.mutable_user()->set_display_name(m_session->displayName().toStdString());
    local.set_audio_on(true);
    local.set_video_on(m_video);
    proto::Participant remote;
    remote.mutable_user()->set_id(m_peer);
    remote.mutable_user()->set_display_name(m_peerName.toStdString());
    remote.set_audio_on(true);
    remote.set_video_on(m_video);
    m_participants->setParticipants({local,remote},m_session->userId());

    setState(State::Incoming);
    Q_EMIT incomingCall(m_peerName, m_video);
}

void CallController::onCallAnswer(const proto::CallAnswer &answer)
{
    if (QString::fromStdString(answer.call_id()) != m_sessionId)
        return;

    if (!answer.accepted()) {
        finishCall(QStringLiteral("declined"));
        return;
    }

    if (m_state == State::Outgoing) {
        setBandwidthKbps(m_session->defaultCallBitrateKbps());
        applySelectedDevices();
        if (m_engine)
            m_engine->startSession(m_sessionId, true, m_cameraEnabled);
        flushPendingSignals();
        setState(State::InCall);
        postMediaState();
    }
}

void CallController::onCallHangup(const proto::CallHangup &hangup)
{
    if (QString::fromStdString(hangup.call_id()) != m_sessionId)
        return;
    finishCall(QString::fromStdString(hangup.reason()));
}

void CallController::onMeetingJoined(const proto::MeetingJoined &joined)
{
    enterMeeting(joined, m_video);
}

void CallController::onChannelJoined(const proto::ChannelJoined &joined)
{
    if (!m_session->loggedIn())
        return;

    m_sessionId = QString::fromStdString(joined.session_id());
    if (m_sessionId.isEmpty())
        m_sessionId = QString::fromStdString(joined.channel_id());
    m_channelName = QString::fromStdString(joined.name());
    m_channelPublisher = joined.publisher_id();
    m_channelRecordable = joined.recording_allowed();
    // Older servers did not publish the media flags.
    m_channelVideo = joined.has_video() || !joined.has_audio();
    m_channelAudio = joined.has_audio();
    m_channelAudioIndex = 0;
    m_channelAudioChoices.clear();
    for (const auto &label : joined.audio_choices())
        m_channelAudioChoices.append(QString::fromStdString(label));
    setInitialMedia(false, false);

    proto::Participant publisher;
    publisher.mutable_user()->set_id(m_channelPublisher);
    publisher.mutable_user()->set_display_name(m_channelName.toStdString());
    publisher.set_audio_on(true);
    publisher.set_video_on(true);
    for (const auto &t : joined.tracks())
        *publisher.add_tracks() = t;

    m_participants->setParticipants({publisher}, m_session->userId());

    if (m_engine) {
        m_engine->startSession(m_sessionId, false, false);
        QList<proto::TrackInfo> tracks;
        for (const auto &t : joined.tracks())
            tracks.append(t);
        m_engine->setRemoteTracks(m_channelPublisher, tracks);
        flushPendingSignals();
    }

    setState(State::Watching);
    Q_EMIT channelChanged();
}

void CallController::onChannelEvent(const proto::ChannelEvt &event)
{
    const QString id = QString::fromStdString(event.channel().id());
    switch (event.change()) {
    case proto::ChannelEvt::ADDED:
    case proto::ChannelEvt::UPDATED:
        upsertChannelInfo(event.channel());
        if (m_state == State::Watching && m_sessionId == id) {
            m_channelName = QString::fromStdString(event.channel().name());
            const bool changed=m_channelVideo!=event.channel().has_video() || m_channelAudio!=event.channel().has_audio();
            m_channelRecordable=event.channel().recording_allowed();
            m_channelVideo=event.channel().has_video();
            m_channelAudio=event.channel().has_audio();
            if (recording() && (!m_channelRecordable || changed)) {
                stopRecording();
                Q_EMIT errorOccurred(!m_channelRecordable ? tr("The administrator disabled recording.") :
                                     tr("Recording stopped because the channel tracks changed."));
            }
            Q_EMIT recordingChanged();
            QStringList labels;
            for (const auto &label : event.channel().audio_choices())
                labels.append(QString::fromStdString(label));
            if (labels != m_channelAudioChoices) {
                m_channelAudioChoices = labels;
                m_channelAudioIndex = 0;
            }
            Q_EMIT channelChanged();
        }
        if (m_state == State::Watching && m_sessionId == id && !event.channel().running()) {
            leaveChannel();
            Q_EMIT errorOccurred(QStringLiteral("Channel went offline"));
        }
        break;
    case proto::ChannelEvt::REMOVED:
        removeChannelInfo(id);
        if (m_state == State::Watching && m_sessionId == id) {
            leaveChannel();
            Q_EMIT errorOccurred(QStringLiteral("Channel removed by server"));
        }
        break;
    default:
        break;
    }
    Q_EMIT channelsChanged();
}

void CallController::readStations(const proto::StationDirectory &directory)
{
    m_stations.clear();
    for (const auto &s:directory.stations())
        m_stations.append(QVariantMap{{"id",QString::fromStdString(s.id())},
                                      {"name",QString::fromStdString(s.name())},{"online",s.online()}});
}

void CallController::upsertChannelInfo(const proto::ChannelInfo &info)
{
    const QString id = QString::fromStdString(info.id());
    QVariantMap row;
    row.insert(QStringLiteral("id"), id);
    row.insert(QStringLiteral("name"), QString::fromStdString(info.name()));
    row.insert(QStringLiteral("running"), info.running());
    row.insert(QStringLiteral("hasVideo"), info.has_video());
    row.insert(QStringLiteral("hasAudio"), info.has_audio());
    row.insert(QStringLiteral("videoLabel"), QString::fromStdString(info.video_label()));
    row.insert(QStringLiteral("audioLabel"), QString::fromStdString(info.audio_label()));
    row.insert(QStringLiteral("viewers"), int(info.viewer_count()));
    row["stationId"]=QString::fromStdString(info.station_id());
    row["stationName"]=QString::fromStdString(info.station_name());
    row["handle"]=QString::fromStdString(info.handle());
    row.insert(QStringLiteral("bitrateKbps"), int(info.bitrate_kbps()));
    row["position"] = int(info.position());
    row["recordingAllowed"] = info.recording_allowed();

    for (int i = 0; i < m_channels.size(); ++i) {
        if (m_channels.at(i).toMap().value(QStringLiteral("id")).toString() == id) {
            m_channels.removeAt(i);
            break;
        }
    }
    auto pos = m_channels.begin();
    while (pos != m_channels.end() && pos->toMap()["position"].toUInt() <= info.position()) ++pos;
    m_channels.insert(pos,row);
}

void CallController::removeChannelInfo(const QString &channelId)
{
    for (int i = 0; i < m_channels.size(); ++i) {
        if (m_channels.at(i).toMap().value(QStringLiteral("id")).toString() == channelId) {
            m_channels.removeAt(i);
            return;
        }
    }
}

void CallController::onParticipantEvent(const proto::ParticipantEvt &event)
{
    if (m_sessionId.isEmpty() || QString::fromStdString(event.meeting_id()) != m_sessionId) {
        return;
    }

    const auto &p=event.participant();
    const auto user=p.user().id();
    if (user!=m_session->userId()) {
        if (event.change()!=proto::ParticipantEvt::LEFT && p.recording())
            m_recorders.insert(user,QString::fromStdString(p.user().display_name()));
        else m_recorders.remove(user);
        Q_EMIT recordingChanged();
    }
    switch (event.change()) {
    case proto::ParticipantEvt::JOINED:
    case proto::ParticipantEvt::UPDATED:
        if (user==m_session->userId()) break; // Local controls own local state, including rapid stop/start.
        m_participants->upsert(event.participant());
        if (m_engine) {
            QList<proto::TrackInfo> tracks;
            for (const auto &t : event.participant().tracks())
                tracks.append(t);
            m_engine->setRemoteTracks(event.participant().user().id(), tracks);
        }
        break;
    case proto::ParticipantEvt::LEFT:
        m_participants->remove(event.participant().user().id());
        if (m_engine)
            m_engine->forgetPublisher(event.participant().user().id());
        break;
    default:
        break;
    }
}

void CallController::setState(State state)
{
    if (m_previewCapture) previewDevices(nullptr,false,false);
    if (m_state == state)
        return;
    const bool opening = m_state == State::Idle && state != State::Idle;
    m_state = state;
    if (state==State::Idle) {
        if (m_localLevel) { m_localLevel=0; Q_EMIT localLevelChanged(); }
        stopRecording();
        m_recorders.clear();
        m_channelRecordable=false;
    }
    Q_EMIT recordingChanged();
    // Consent to share computer sound is scoped to this call.
    if (state == State::Idle && m_microphoneIndex >= m_loopbackStart)
        setMicrophoneIndex(0);
    Q_EMIT stateChanged();
    if (opening) Q_EMIT (m_owner ? m_owner : this)->windowRequested(this);
    Q_EMIT qualityChanged();
}

void CallController::flushPendingSignals()
{
    if (!m_engine || !m_engine->isActive())
        return;
    const auto pending = m_pendingSignals;
    m_pendingSignals.clear();
    for (const proto::RtcSignal &signal : pending) {
        if (QString::fromStdString(signal.session_id()) == m_sessionId)
            m_engine->applySignal(signal);
    }
}

void CallController::postMediaState()
{
    if (m_sessionId.isEmpty() || !m_session->loggedIn())
        return;
    if (m_state != State::InCall && m_state != State::InMeeting)
        return; // Watching uses ChannelBandwidth instead.
    proto::Envelope env = EnvelopeFactory::request();
    auto *state = env.mutable_media_state();
    state->set_session_id(m_sessionId.toStdString());
    state->set_audio_on(m_micEnabled || shareAudio());
    state->set_recording(recording());
    state->set_video_on(m_cameraEnabled);
    state->set_screen_on(m_screenSharing);
    state->set_bandwidth_kbps(uint32_t(bandwidthKbps()));
    m_network->post(env);
}

void CallController::enterMeeting(const proto::MeetingJoined &joined, bool video)
{
    if (!m_session->loggedIn())
        return;
    setJoining(false);

    const QString meetingId = QString::fromStdString(joined.meeting_id());
    if (m_state == State::InMeeting && m_sessionId == meetingId)
        return;

    m_sessionId = meetingId;
    m_meetingCode = QString::fromStdString(joined.code());
    m_meetingTitle = QString::fromStdString(joined.title());
    m_meetingConversationId = ConversationId(joined.conversation_id());
    m_video = video;
    setBandwidthKbps(m_session->defaultMeetingBitrateKbps());

    QList<proto::Participant> people;
    for (const auto &p : joined.participants()) {
        people.append(p);
        if (p.recording() && p.user().id()!=m_session->userId())
            m_recorders.insert(p.user().id(),QString::fromStdString(p.user().display_name()));
    }
    m_participants->setParticipants(people, m_session->userId());

    if (m_engine) {
        applySelectedDevices();
        applyBandwidth();
        m_engine->startSession(m_sessionId, true, video && m_cameraEnabled);
        for (const auto &p : joined.participants()) {
            if (p.user().id() == m_session->userId())
                continue;
            QList<proto::TrackInfo> tracks;
            for (const auto &t : p.tracks())
                tracks.append(t);
            m_engine->setRemoteTracks(p.user().id(), tracks);
        }
        flushPendingSignals();
    }

    setState(State::InMeeting);
    postMediaState();
    Q_EMIT meetingChanged();
}

} // namespace qm
