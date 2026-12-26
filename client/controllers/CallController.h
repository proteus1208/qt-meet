#pragma once

#include <QAbstractItemModel>
#include <QCapturableWindow>
#include <QList>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVideoSink>

#include "common/Ids.h"
#include "core/DesktopShare.h"
#include "core/SessionRecorder.h"
#include "media/MediaTypes.h"
#include "messages.pb.h"

namespace qm {

class CaptureSource;
class CallEngine;
class NetworkClient;
class ParticipantModel;
class SessionController;

/// Aim: call and meeting state machine for QML: invite / accept / hang up a 1:1 call,
/// create a meeting (get code) or join one by code, toggle mic / camera / speaker,
/// pick devices, share screen, bind video tiles.
class CallController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool joining READ joining NOTIFY joiningChanged)
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
    Q_PROPERTY(bool savingRecording READ savingRecording NOTIFY recordingChanged)
    Q_PROPERTY(bool recordingAllowed READ recordingAllowed NOTIFY recordingChanged)
    Q_PROPERTY(QString recordingPeers READ recordingPeers NOTIFY recordingChanged)
    Q_PROPERTY(bool channelVideo READ channelVideo NOTIFY channelChanged)
    Q_PROPERTY(QAbstractItemModel *participants READ participants CONSTANT)
    Q_PROPERTY(QString meetingCode READ meetingCode NOTIFY meetingChanged)
    Q_PROPERTY(QString meetingTitle READ meetingTitle NOTIFY meetingChanged)
    Q_PROPERTY(qint64 meetingConversationId READ meetingConversationId NOTIFY meetingChanged)
    Q_PROPERTY(QStringList channelAudioChoices MEMBER m_channelAudioChoices NOTIFY channelChanged)
    Q_PROPERTY(int channelAudioIndex MEMBER m_channelAudioIndex NOTIFY channelChanged)
    Q_PROPERTY(QString channelId READ channelId NOTIFY channelChanged)
    Q_PROPERTY(QString channelName READ channelName NOTIFY channelChanged)
    Q_PROPERTY(QVariantList streamingServers READ streamingServers NOTIFY channelsChanged)
    Q_PROPERTY(QVariantList channels READ channels NOTIFY channelsChanged)
    Q_PROPERTY(QString peerName READ peerName NOTIFY stateChanged)
    Q_PROPERTY(qint64 peerId READ peerId NOTIFY stateChanged)
    Q_PROPERTY(int previewLevel MEMBER m_previewLevel NOTIFY previewLevelChanged)
    Q_PROPERTY(int localLevel MEMBER m_localLevel NOTIFY localLevelChanged)
    Q_PROPERTY(bool micEnabled READ micEnabled WRITE setMicEnabled NOTIFY micEnabledChanged)
    Q_PROPERTY(bool videoCall READ videoCall NOTIFY stateChanged)
    Q_PROPERTY(bool cameraEnabled READ cameraEnabled WRITE setCameraEnabled NOTIFY cameraEnabledChanged)
    Q_PROPERTY(bool speakerEnabled READ speakerEnabled WRITE setSpeakerEnabled NOTIFY speakerEnabledChanged)
    Q_PROPERTY(qm::DesktopShare *desktopShare READ desktopShare CONSTANT)
    Q_PROPERTY(int shareMode READ shareMode WRITE setShareMode NOTIFY shareModeChanged)
    Q_PROPERTY(bool shareAudio READ shareAudio WRITE setShareAudio NOTIFY shareAudioChanged)
    Q_PROPERTY(int firstComputerInput MEMBER m_loopbackStart NOTIFY devicesChanged)
    Q_PROPERTY(bool outputAsInput READ outputAsInput NOTIFY deviceSelectionChanged)
    Q_PROPERTY(bool canExcludeCallAudio READ canExcludeCallAudio CONSTANT)
    Q_PROPERTY(bool excludesCallAudio READ excludesCallAudio WRITE setExcludeCallAudio NOTIFY shareAudioChanged)
    Q_PROPERTY(QString shareTarget READ shareTarget NOTIFY screenSharingChanged)
    Q_PROPERTY(bool screenSharing READ screenSharing WRITE setScreenSharing NOTIFY screenSharingChanged)
    Q_PROPERTY(qreal micVolume READ micVolume WRITE setMicVolume NOTIFY micVolumeChanged)
    Q_PROPERTY(qreal speakerVolume READ speakerVolume WRITE setSpeakerVolume NOTIFY speakerVolumeChanged)
    Q_PROPERTY(QStringList videoDevices READ videoDevices NOTIFY devicesChanged)
    Q_PROPERTY(QStringList cameraDevices READ videoDevices NOTIFY devicesChanged)
    Q_PROPERTY(bool hasMicrophone READ hasMicrophone NOTIFY deviceSelectionChanged)
    Q_PROPERTY(QStringList microphoneDevices READ microphoneDevices NOTIFY devicesChanged)
    Q_PROPERTY(QStringList speakerDevices READ speakerDevices NOTIFY devicesChanged)
    Q_PROPERTY(int videoIndex READ videoIndex WRITE setVideoIndex NOTIFY deviceSelectionChanged)
    Q_PROPERTY(int cameraIndex READ videoIndex WRITE setVideoIndex NOTIFY deviceSelectionChanged)
    Q_PROPERTY(int microphoneIndex READ microphoneIndex WRITE setMicrophoneIndex NOTIFY deviceSelectionChanged)
    Q_PROPERTY(int speakerIndex READ speakerIndex WRITE setSpeakerIndex NOTIFY deviceSelectionChanged)
    Q_PROPERTY(bool automaticQuality READ automaticQuality WRITE setAutomaticQuality NOTIFY qualityChanged)
    Q_PROPERTY(QVariantMap quality READ quality NOTIFY qualityChanged)
    Q_PROPERTY(int bandwidthKbps READ bandwidthKbps WRITE setBandwidthKbps NOTIFY bandwidthChanged)
    Q_PROPERTY(int bandwidthMinKbps READ bandwidthMinKbps CONSTANT)
    Q_PROPERTY(int bandwidthMaxKbps READ bandwidthMaxKbps CONSTANT)
    Q_PROPERTY(QString bandwidthLabel READ bandwidthLabel NOTIFY bandwidthChanged)
    Q_PROPERTY(int bandwidthIndex READ bandwidthIndex WRITE setBandwidthIndex NOTIFY bandwidthChanged)

public:
    enum class State { Idle, Outgoing, Incoming, InCall, InMeeting, Watching };
    Q_ENUM(State)

    CallController(NetworkClient *network, SessionController *session, CallEngine *engine,
                   ParticipantModel *participants, QObject *parent = nullptr);

    State               state() const;
    bool recording() const { return m_recorder.active(); }
    bool savingRecording() const { return !recording() && m_recorder.busy(); }
    bool channelVideo() const { return m_channelVideo; }
    bool recordingAllowed() const;
    QString recordingPeers() const { return QStringList(m_recorders.values()).join(", "); }
    Q_INVOKABLE bool startRecording(QQuickItem *stage, const QString &directory={});
    Q_INVOKABLE void stopRecording();
    QAbstractItemModel *participants() const;
    QString             meetingCode() const;
    QString             meetingTitle() const;
    qint64              meetingConversationId() const;
    QString             channelName() const;
    QVariantList        channels() const;
    QVariantList        streamingServers() const { return m_stations; }
    QString             peerName() const;
    qint64              peerId() const;
    bool                micEnabled() const;
    void                setMicEnabled(bool enabled);
    bool                cameraEnabled() const;
    void                setCameraEnabled(bool enabled);
    bool                speakerEnabled() const;
    void                setSpeakerEnabled(bool enabled);
    bool                screenSharing() const;
    bool shareAudio() const;
    bool canExcludeCallAudio() const;
    bool excludesCallAudio() const;
    void setExcludeCallAudio(bool enabled);
    bool outputAsInput() const { return m_microphoneIndex>=m_loopbackStart; }
    void setShareAudio(bool enabled);
    void                setScreenSharing(bool enabled);
    int shareMode() const { return m_shareMode; }
    void setShareMode(int mode);
    QString shareTarget() const { return m_shareTarget; }
    Q_INVOKABLE QStringList listShareWindows();
    Q_INVOKABLE QCapturableWindow shareWindowAt(int source) const;
    DesktopShare *desktopShare() { return &m_desktop; }
    Q_INVOKABLE void startSharing(int source);
    Q_INVOKABLE void startDesktopSharing(const QString &type, int index);
    qreal               micVolume() const;
    void                setMicVolume(qreal volume);
    qreal               speakerVolume() const;
    void                setSpeakerVolume(qreal volume);

    QStringList videoDevices() const;
    bool        videoCall() const { return m_video; }
    bool        hasMicrophone() const;
    QStringList microphoneDevices() const;
    QStringList speakerDevices() const;
    int         videoIndex() const;
    void        setVideoIndex(int index);
    int         microphoneIndex() const;
    void        setMicrophoneIndex(int index);
    int         speakerIndex() const;
    void        setSpeakerIndex(int index);

    bool automaticQuality() const { return m_automaticQuality; }
    void setAutomaticQuality(bool enabled);
    QVariantMap quality() const;
    int     bandwidthKbps() const;
    void    setBandwidthKbps(int kbps);
    int     bandwidthMinKbps() const;
    int     bandwidthMaxKbps() const;
    QString bandwidthLabel() const;
    int     bandwidthIndex() const;
    void    setBandwidthIndex(int index);

    bool joining() const;
    Q_INVOKABLE void refreshDevices();
    Q_INVOKABLE void callUser(qint64 userId, const QString &displayName, bool video);
    Q_INVOKABLE void acceptCall();
    Q_INVOKABLE void rejectCall();
    Q_INVOKABLE void hangup();

    Q_INVOKABLE void createMeeting(const QString &title, bool video, bool audio = true, qint64 group = 0);
    Q_INVOKABLE void joinMeeting(const QString &code, bool audio, bool video);
    Q_INVOKABLE void leaveMeeting();

    QString channelId() const { return m_sessionId; }
    Q_INVOKABLE void refreshChannels(const QString &openHandle = {});
    Q_INVOKABLE void requestChannelPreview(const QString &id);
    Q_SIGNAL void channelPreviewReady(const QString &id,const QString &url);
    Q_INVOKABLE void joinChannel(const QString &channelId);
    Q_INVOKABLE void leaveChannel();
    Q_INVOKABLE void selectChannelAudio(int index);
    Q_INVOKABLE void setChannelBandwidth(int bandwidthKbps);

    Q_INVOKABLE void attachVideoSink(qint64 userId, QVideoSink *sink);
    Q_INVOKABLE void detachVideoSink(qint64 userId);
    Q_INVOKABLE void previewDevices(QVideoSink *sink,bool video,bool audio);
    Q_INVOKABLE void attachLocalPreview(QVideoSink *sink);
    Q_INVOKABLE void attachPresentation(qint64 userId,QVideoSink *sink);

Q_SIGNALS:
    void windowRequested(QObject *session);
    void stateChanged();
    void recordingChanged();
    void recordingSaved(const QString &path);
    void joiningChanged();
    void meetingJoinFailed(const QString &code);
    void meetingChanged();
    void channelChanged();
    void channelsChanged();
    void previewLevelChanged();
    void previewError(const QString &message);
    void localLevelChanged();
    void micEnabledChanged();
    void cameraEnabledChanged();
    void speakerEnabledChanged();
    void screenSharingChanged();
    void shareAudioChanged();
    void shareModeChanged();
    void micVolumeChanged();
    void speakerVolumeChanged();
    void devicesChanged();
    void deviceSelectionChanged();
    void bandwidthChanged();
    void qualityChanged();
    void incomingCall(const QString &callerName, bool video);
    void callEnded(const QString &reason);
    void errorOccurred(const QString &message);

private:
    CallController *createSession();
    CallController *m_owner = nullptr;
    bool m_creating = false;
    void onEvent(const proto::Envelope &envelope);
    void onCallInvite(const proto::CallInvite &invite);
    void onCallAnswer(const proto::CallAnswer &answer);
    void onCallHangup(const proto::CallHangup &hangup);
    void onMeetingJoined(const proto::MeetingJoined &joined);
    void onChannelJoined(const proto::ChannelJoined &joined);
    void onChannelEvent(const proto::ChannelEvt &event);
    void onParticipantEvent(const proto::ParticipantEvt &event);
    void setState(State state);
    void finishCall(const QString &reason);
    void setInitialMedia(bool audio, bool video);
    void setJoining(bool joining);
    bool m_joining = false;
    void flushPendingSignals();
    void postMediaState();
    void enterMeeting(const proto::MeetingJoined &joined, bool video);
    void applySelectedDevices();
    void applyBandwidth();
    void postChannelBandwidth();
    void scheduleBandwidthApply();
    void upsertChannelInfo(const proto::ChannelInfo &info);
    void removeChannelInfo(const QString &channelId);
    static int bandwidthKbpsForIndex(int index);

    NetworkClient     *m_network = nullptr;
    SessionController *m_session = nullptr;
    SessionRecorder m_recorder;
    bool m_channelRecordable=false, m_channelVideo=false, m_channelAudio=false;
    QMap<UserId,QString> m_recorders;
    CallEngine        *m_engine = nullptr;
    ParticipantModel  *m_participants = nullptr;
    State              m_state = State::Idle;
    QString            m_sessionId;           // call_id, meeting_id, or channel_id
    QString            m_meetingCode;
    QString            m_meetingTitle;
    ConversationId     m_meetingConversationId = 0;
    QString            m_channelName;
    QStringList        m_channelAudioChoices;
    int                m_channelAudioIndex = 0;
    void readStations(const proto::StationDirectory &directory);
    QVariantList       m_stations;
    QVariantList       m_channels;
    QSet<QString> m_previewRequests;
    UserId             m_channelPublisher = 0;
    QString            m_peerName;
    UserId             m_peer = 0;
    bool               m_video = true;
    CaptureSource *m_previewCapture=nullptr;
    int m_previewLevel=0;
    int                m_localLevel = 0;
    bool               m_micEnabled = true;
    bool               m_cameraEnabled = true;
    bool               m_speakerEnabled = true;
    bool               m_screenSharing = false;
    int                m_shareMode = 0;
    QString            m_shareTarget;
    QList<QCapturableWindow> m_shareWindows;
    DesktopShare m_desktop;
    qreal              m_micVolume = 1.0;
    qreal              m_speakerVolume = 1.0;
    QList<SourceSpec>  m_videoSources;   // cameras + optional screen capture
    QList<SourceSpec>  m_microphones;
    int                m_loopbackStart = 0;
    QStringList        m_speakerIds;
    QStringList        m_speakerNames;
    int                m_videoIndex = 0;
    int                m_microphoneIndex = 0;
    int                m_speakerIndex = 0;
    bool               m_automaticQuality = true;
    int                m_bandwidthKbps = 1200;
    QTimer            *m_bandwidthTimer = nullptr;
    QList<proto::RtcSignal> m_pendingSignals;
};

} // namespace qm
