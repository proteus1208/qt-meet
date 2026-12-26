#include <QSortFilterProxyModel>
#include <QTimeZone>
#include <QRegularExpression>
#include "ChatController.h"
#include "core/ComposerHighlighter.h"
#include <QQuickTextDocument>

#include <QFutureWatcher>
#include <QDate>
#include <QFileInfo>
#include <QAudioSource>
#include <QAudioDevice>
#include <QMediaDevices>
#include "core/VoiceWriter.h"
#include <QStandardPaths>
#include <QTimer>
#include <QClipboard>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QBuffer>
#include "core/LocalStore.h"
#include <QUrl>

#include "common/EnvelopeFactory.h"
#include "common/Ids.h"
#include "common/ChatSpaceModel.h"
#include "common/Logger.h"
#include "controllers/SessionController.h"
#include "core/FileTransfer.h"
#include "core/NetworkClient.h"
#include "models/ChatModel.h"
#include "models/ConversationModel.h"
#include "models/TransferModel.h"
#include "models/UserListModel.h"

namespace qm {

ChatController::ChatController(NetworkClient *network, SessionController *session, FileTransfer *files,
                               UserListModel *searchResults, ConversationModel *conversations,
                               ChatModel *messages, TransferModel *transfers, QObject *parent)
    : QObject(parent)
    , m_network(network)
    , m_session(session)
    , m_files(files)
    , m_searchResults(searchResults)
    , m_conversations(conversations)
    , m_messages(messages)
    , m_transfers(transfers)
{
    connect(m_files->store(), &LocalStore::indexChanged, this, &ChatController::sharedChanged);
    connect(m_files->store(), &LocalStore::previewReady, this, [this](const QString &key,const QUrl &url) {
        if (!m_meetings.contains(m_activeConversation)) Q_EMIT previewReady(key,url);
    });
    connect(this, &ChatController::activeConversationChanged, this, &ChatController::unreadChanged);
    connect(this, &ChatController::activeConversationChanged, this, &ChatController::sharedChanged);
    m_typingTimeout = new QTimer(this);
    m_typingTimeout->setInterval(300);
    connect(m_typingTimeout,&QTimer::timeout,this,[this] {
        bool changed=false;
        for (auto it=m_typists.begin();it!=m_typists.end();) {
            changed |= it->removeIf([](QHash<UserId,Typist>::iterator user){return user->deadline.hasExpired();})>0;
            if (it->isEmpty()) it=m_typists.erase(it);
            else ++it;
        }
        if (m_typists.isEmpty()) m_typingTimeout->stop();
        if (changed) Q_EMIT typingChanged();
    });
    connect(this,&ChatController::activeConversationChanged,this,&ChatController::typingChanged);
    connect(m_session,&SessionController::accountChanged,this,&ChatController::enforcePinLimit);
    auto *clock=new QTimer(this);
    connect(clock,&QTimer::timeout,this,[this] {
        if (!m_primary && m_session->loggedIn()) Q_EMIT presenceTimesChanged();
    });
    clock->start(30000);
    m_typingThrottle = new QTimer(this);
    m_typingThrottle->setSingleShot(true);
    m_searchDebounce = new QTimer(this);
    m_searchDebounce->setSingleShot(true);
    m_searchDebounce->setInterval(250);
    connect(m_searchDebounce, &QTimer::timeout, this, &ChatController::sendSearch);

    m_resend=new QTimer(this);
    m_resend->setSingleShot(true);
    connect(m_resend,&QTimer::timeout,this,&ChatController::sendPending);
    connect(this,&ChatController::outboxChanged,this,&ChatController::showPending);
    connect(m_network,&NetworkClient::postFailed,this,[this](quint64 seq,const QString &reason) {
        for (auto &item:m_outgoing) {
            if (item.sequence!=seq || !seq) continue;
            // A protocol rejection requires an explicit retry. A lost connection
            // instead leaves the original id queued for the next authenticated session.
            item.sequence=0;
            item.failure=reason.isEmpty()?tr("Message rejected"):reason;
            if (!m_meetings.contains(item.send.conversation_id())) m_files->store()->saveOutgoing(item);
            Q_EMIT outboxChanged();
            Q_EMIT errorOccurred(tr("Message not sent. %1").arg(reason));
            break;
        }
    });
    connect(m_network, &NetworkClient::envelopeReceived, this, &ChatController::onEvent);
    connect(m_messages, &ChatModel::hasMoreChanged, this, &ChatController::hasMoreMessagesChanged);
    connect(m_session, &SessionController::recentChat, this, [this](const proto::RecentChat &chat) {
        const auto &peer = chat.peer();
        m_names[peer.id()] = QString::fromStdString(peer.display_name());
        m_presence[peer.id()] = peer.presence();
        m_presenceTimes[QString::number(peer.id())]=qint64(peer.last_active_ms());
        Q_EMIT presenceTimesChanged();
        m_conversations->upsertFromMessage(chat.last_message(), m_names[peer.id()], peer.id(), false, chat.unread());
    });
    connect(m_files, &FileTransfer::failed, this, [this](const QString &, const QString &reason) {
        Q_EMIT errorOccurred(reason);
    });
    connect(m_files, &FileTransfer::downloaded, this, [this](const QString &, const QString &path) {
        Q_EMIT downloaded(path);
    });
    auto *birthdayCheck=new QTimer(this);
    birthdayCheck->setInterval(15*60*1000);
    connect(birthdayCheck,&QTimer::timeout,this,[this] {
        if (!m_primary && m_session->loggedIn()) personal("LIST");
    });
    birthdayCheck->start();
    m_refreshSpaces = new QTimer(this);
    m_refreshSpaces->setSingleShot(true);
    connect(m_session,&SessionController::accountChanged,this,[this] {
        const bool writer=m_session->account().value("permissions").toMap().value("is_admin").toBool();
        if (writer!=m_newsWriter && !m_primary) m_refreshSpaces->start(100);
        m_newsWriter=writer;
    });
    connect(m_refreshSpaces,&QTimer::timeout,this,[this] { spaceAction("LIST"); });
    connect(m_session, &SessionController::sessionChanged, this, [this] {
        if (m_primary) return;
        if (m_session->loggedIn()) {
            m_files->store()->open(m_session->serverHost() + ":" + QString::number(m_session->serverPort()),
                                   m_session->userId());
            m_files->setHttpAccess(m_session->httpBaseUrl(), m_session->sessionToken());
            m_outgoing=m_files->store()->outgoing();
            Q_EMIT outboxChanged();
            if (!m_outgoing.isEmpty()) m_resend->start(0);
            m_important=m_files->store()->preferences("important").value("chats").toStringList();
            m_mentioned=m_files->store()->preferences("mentions").value("rooms").toStringList();
            m_contacts=m_files->store()->preferences("contacts");
            m_pins=m_files->store()->preferences("pins").value("order").toStringList();
            enforcePinLimit();
            m_conversations->order(m_pins);
            Q_EMIT personalChanged();
            personal("LIST");
            spaceAction("LIST");
            return;
        }
        finishVoice(false);
        ++m_spaceSession;
        ++m_chatSearch;
        m_refreshSpaces->stop();
        m_spaces.clear();
        Q_EMIT spacesChanged();
        m_searchDebounce->stop();
        m_latestSearchSeq = 0;
        m_names.clear();
        m_resend->stop();
        m_outgoing.clear();
        Q_EMIT outboxChanged();
        m_mentioned.clear();
        m_important.clear();
        m_huddles.clear();
        Q_EMIT huddlesChanged();
        m_contacts.clear();
        m_pins.clear();
        m_blocked.clear();
        m_cutoffs.clear();
        m_birthday.clear();
        Q_EMIT personalChanged();
        m_presence.clear();
        m_presenceTimes.clear();
        m_typists.clear();
        m_typingTimeout->stop();
        m_typingThrottle->stop();
        m_sentTyping=false;
        Q_EMIT presenceTimesChanged();
        Q_EMIT typingChanged();
        m_meetings.clear();
        m_searchResults->clear();
        m_conversations->clear();
        m_messages->clear();
        m_files->setHttpAccess({}, {});
        m_files->store()->close();
        openConversationWith(0, {});
    });

    connect(m_files, &FileTransfer::uploaded, this,
            [this](const QString &, const proto::ChatAttachment &attachment,
                   ConversationId conversation, UserId peer) {
                if (m_primary || !m_session->loggedIn())
                    return;
                // A file response may already be on the wire when the panel closes.
                if (m_meetings.contains(conversation) && m_meetings.value(conversation).isNull()) return;
                const auto destination = space(conversation);
                if (!destination.isEmpty() && !destination.value("writable").toBool()) {
                    Q_EMIT errorOccurred(tr("You no longer have permission to post here."));
                    return;
                }
                proto::ChatSend send;
                send.set_conversation_id(conversation);
                send.set_to_user_id(peer);
                *send.mutable_attachment()=attachment;
                enqueue(std::move(send));
            });
}

void ChatController::styleComposer(QObject *document,const QVariantList &tiles,const QColor &link)
{
    const auto quick=qobject_cast<QQuickTextDocument *>(document);
    if (!quick || !quick->textDocument()) return;
    ComposerHighlighter::apply(quick->textDocument(),tiles,link);
}

QObject *ChatController::createPanel(QObject *window)
{
    if (!window) return nullptr;
    auto *messages = new ChatModel;
    auto *conversations = new ConversationModel;
    auto *panel = new ChatController(m_network,m_session,m_files,m_searchResults,
                                     conversations,messages,m_transfers,this);
    panel->m_primary = this;
    connect(this,&ChatController::outboxChanged,panel,&ChatController::showPending);
    messages->setParent(panel);
    conversations->setParent(panel);
    panel->m_names = m_names;
    panel->m_presence = m_presence;
    connect(window,&QObject::destroyed,panel,&QObject::deleteLater);
    connect(panel,&ChatController::visibleThreadChanged,this,[panel,this] {
        if (panel->m_thread && panel->m_activeConversation) {
            markRead(panel->m_activeConversation);
            Q_EMIT unreadChanged();
        }
    });
    return panel;
}

QAbstractItemModel *ChatController::searchResults() const
{
    return m_searchResults;
}

QAbstractItemModel *ChatController::folderChats(const QVariantList &ids)
{
    auto *proxy=findChild<QSortFilterProxyModel *>("chatFolder",Qt::FindDirectChildrenOnly);
    if (!proxy) {
        proxy=new QSortFilterProxyModel(this);
        proxy->setObjectName("chatFolder");
        proxy->setFilterRole(ConversationModel::ConversationIdRole);
        proxy->setSourceModel(m_conversations);
    }
    QStringList keys;
    for (const auto &id:ids) keys.append(QString::number(id.toULongLong()));
    proxy->setFilterRegularExpression("^(?:"+keys.join('|')+")$");
    return proxy;
}

QAbstractItemModel *ChatController::conversations() const
{
    return m_conversations;
}

QAbstractItemModel *ChatController::messages() const
{
    return m_messages;
}

QAbstractItemModel *ChatController::transfers() const
{
    return m_transfers;
}

qint64 ChatController::activePeerId() const
{
    return qint64(m_activePeer);
}

qint64 ChatController::activeConversationId() const
{
    return qint64(m_activeConversation);
}

QString ChatController::activePeerName() const
{
    return m_activePeerName;
}

int ChatController::activePeerPresence() const
{
    return int(m_activePeerPresence);
}

bool ChatController::hasMoreMessages() const
{
    return m_messages && m_messages->hasMore();
}

QVariantMap ChatController::space(ConversationId id) const
{
    if (id) for (const auto &row : m_spaces)
        if (row.toMap().value("id").toULongLong() == id) return row.toMap();
    return {};
}

void ChatController::spaceAction(const QString &action, qint64 id, qint64 target,
                                 const QString &title, bool channel,const QString &handle,bool hidden, const QStringList &invitees,qint64 parentGroup)
{
    if (m_primary || !m_session->loggedIn()) return;
    auto env = EnvelopeFactory::request();
    if (!makeSpaceRequest(*env.mutable_space_request(),action,id,target,title,channel)) return;
    auto *req=env.mutable_space_request();
    req->set_handle(handle.toStdString());
    req->set_private_space(hidden);
    req->set_parent_group(parentGroup);
    for (const auto &name:invitees) req->add_invitees(name.toStdString());
    if (action=="INVITE") req->set_invite_username(title.toStdString());
    sendSpaceRequest(env);
}

int ChatController::checkIdentity(const QString &title,const QString &handle,qint64 id,bool multi)
{
    const int ticket=++m_lookupTicket;
    auto env=EnvelopeFactory::request();
    auto *req=env.mutable_space_request();
    req->set_action(proto::SpaceRequest::CHECK_ID);
    req->set_title(title.toStdString());
    req->set_handle(handle.toStdString());
    req->set_id(id);
    req->set_check_multi_group(multi);
    auto *w=new QFutureWatcher<proto::Envelope>(this);
    connect(w,&QFutureWatcherBase::finished,this,[this,w,ticket,session=m_spaceSession] {
        w->deleteLater();
        if (session!=m_spaceSession) return;
        QString problem=tr("Unable to check availability.");
        try {
            const auto reply=w->result();
            if (reply.has_space_list()) problem.clear();
            else if (reply.has_error()) problem=QString::fromStdString(reply.error().message());
        } catch (const std::exception &) {}
        Q_EMIT identityChecked(ticket,problem);
    });
    w->setFuture(m_network->request(env));
    return ticket;
}

int ChatController::findInvitees(const QString &query)
{
    const int ticket=++m_lookupTicket;
    auto env=EnvelopeFactory::request();
    env.mutable_user_search_req()->set_query(query.left(80).toStdString());
    env.mutable_user_search_req()->set_limit(16);
    auto *w=new QFutureWatcher<proto::Envelope>(this);
    connect(w,&QFutureWatcherBase::finished,this,[this,w,ticket,session=m_spaceSession] {
        w->deleteLater();
        if (session!=m_spaceSession) return;
        QVariantList rows;
        try {
            const auto reply=w->result();
            for (const auto &u:reply.user_search_res().users()) {
                if (u.id()==m_session->userId() || u.id()==m_session->account().value("adminId").toULongLong()) continue;
                rows.append(QVariantMap{{"id",qulonglong(u.id())},{"name",QString::fromStdString(u.display_name())},
                                        {"username",QString::fromStdString(u.username())}});
            }
        } catch (const std::exception &) {}
        Q_EMIT inviteesFound(ticket,rows);
    });
    w->setFuture(m_network->request(env));
    return ticket;
}

void ChatController::spacePhoto(qint64 id, const QUrl &file)
{
    if (m_primary || !m_session->loggedIn() || !space(id).value("mine").toBool()) return;
    auto env = EnvelopeFactory::request();
    auto *req = env.mutable_space_request();
    req->set_action(proto::SpaceRequest::PHOTO);
    req->set_id(id);
    if (!prepareSpacePhoto(req,file)) {
        Q_EMIT spaceError(tr("Select a readable image under 64 megapixels."));
        return;
    }
    sendSpaceRequest(env);
}

void ChatController::sendSpaceRequest(const proto::Envelope &env)
{
    auto *watcher = new QFutureWatcher<proto::Envelope>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,session=m_spaceSession,action=env.space_request().action()] {
        watcher->deleteLater();
        if (session != m_spaceSession || !m_session->loggedIn()) return;
        try {
            const auto reply = watcher->result();
            if (reply.has_space_list()) {
                updateSpaces(reply.space_list());
                if (action==proto::SpaceRequest::PROFILE || action==proto::SpaceRequest::INVITE)
                    Q_EMIT spaceSaved(QString::fromStdString(proto::SpaceRequest::Action_Name(action)));
                if (reply.space_list().created()) Q_EMIT spaceCreated(reply.space_list().created());
            } else {
                Q_EMIT spaceError(reply.has_error() ? QString::fromStdString(reply.error().message())
                                                    : tr("Could not load groups and channels."));
            }
        } catch (const std::exception &ex) {
            Q_EMIT spaceError(QString::fromUtf8(ex.what()));
        }
    });
    watcher->setFuture(m_network->request(env));
}

void ChatController::updateSpaces(const proto::SpaceList &list)
{
    const auto previous = activeSpace();
    const auto rows = spaceRows(list,m_session->userId());
    if (rows == m_spaces) return;
    m_spaces = rows;
    m_conversations->syncSpaces(rows);
    const auto current = activeSpace();
    if (!previous.isEmpty() && !current.value("member").toBool()) {
        openConversationWith(0,{});
    } else if (previous != current && !current.isEmpty()) {
        m_activePeerName = current.value("title").toString();
        Q_EMIT activeConversationChanged();
    }
    Q_EMIT spacesChanged();
}

bool ChatController::canSend() const
{
    const auto current = activeSpace();
    return canRead() && !m_blocked.contains(QString::number(m_activePeer)) && (current.isEmpty() || current.value("writable").toBool());
}

bool ChatController::canRead() const
{
    return m_session && m_session->loggedIn()
           && (m_activeConversation != 0 || m_activePeer != 0);
}

int ChatController::activeUnread() const
{
    return m_conversations->unread(m_activeConversation);
}

void ChatController::markRead(ConversationId id)
{
    if (!id) return;
    m_conversations->markRead(id);
    // Direct chats receive their conversation id asynchronously in the history reply.
    if (m_mentioned.removeAll(QString::number(id)))
        m_files->store()->savePreferences("mentions",{{"rooms",m_mentioned}});
}

void ChatController::setVisibleThread(QObject *thread)
{
    if (thread == m_thread) return;
    if (!thread) setTyping(false);
    m_thread = thread;
    acknowledge();
    if (m_thread && !m_searchAnchor) markRead(m_activeConversation);
    Q_EMIT visibleThreadChanged();
    Q_EMIT unreadChanged();
}

QUrl ChatController::pasteImage()
{
    if (!canSend()) return {};
    const auto image = QGuiApplication::clipboard()->image();
    if (image.isNull()) return {};
    const auto url = m_files->store()->stage(image);
    if (url.isEmpty()) Q_EMIT errorOccurred(tr("Unable to prepare the pasted image."));
    return url;
}

void ChatController::discardDraft(const QUrl &url) { m_files->store()->discard(url); }

QUrl ChatController::attachmentUrl(const QString &id) const { return m_files->attachmentUrl(id); }

LocalStore *ChatController::previewStore()
{
    if (!m_meetings.contains(m_activeConversation)) return m_files->store();
    if (!m_roomPreviews) {
        m_roomPreviews=new LocalStore(this);
        m_roomPreviews->openTemporaryPreviews();
        connect(m_roomPreviews,&LocalStore::previewReady,this,&ChatController::previewReady);
    }
    return m_roomPreviews;
}

QUrl ChatController::voiceNote(const QString &id)
{
    return previewStore()->voiceNote(id,attachmentUrl(id));
}

QUrl ChatController::videoPoster(const QString &id)
{
    return previewStore()->videoPoster(id,attachmentUrl(id));
}

QUrl ChatController::preview(const QString &id)
{
    return previewStore()->preview(id, attachmentUrl(id));
}

QVariantList ChatController::shared(const QString &kind, int limit) const
{
    return m_files->store()->shared(m_activeConversation, kind, limit);
}

void ChatController::clearFinished()
{
    m_transfers->removeFinished();
}

void ChatController::cancelTransfer(const QString &id)
{
    m_files->cancel(id);
}

int ChatController::voiceDuration() const
{
    return m_writer ? m_writer->duration() : m_voiceLength;
}

QVariantList ChatController::voiceLevels() const
{
    return m_writer ? m_writer->waveform() : m_voicePeaks;
}

void ChatController::startVoice()
{
    if (!canSend() || m_writer || m_voiceReady) return;
    const auto device=QMediaDevices::defaultAudioInput();
    if (device.isNull()) {
        Q_EMIT errorOccurred(tr("No microphone found. Connect an input device to record a voice message."));
        return;
    }
    m_voiceDraft=m_files->store()->voiceDraft();
    auto writer=std::make_shared<VoiceWriter>();
    if (!writer->open(m_voiceDraft.toLocalFile(),device.preferredFormat())) {
        writer.reset();
        m_files->store()->discard(m_voiceDraft);
        m_voiceDraft=QUrl();
        Q_EMIT errorOccurred(tr("Could not create an audio draft."));
        return;
    }
    m_writer=std::move(writer);
    m_capture=new QAudioSource(device,device.preferredFormat(),this);
    m_input=m_capture->start();
    if (!m_input) {
        finishVoice(false);
        Q_EMIT errorOccurred(tr("Check microphone permissions and the selected Windows input device."));
        return;
    }
    connect(m_capture,&QAudioSource::stateChanged,this,[this](QtAudio::State state) {
        if (state==QtAudio::StoppedState && m_capture && m_capture->error()!=QtAudio::NoError) {
            finishVoice(false);
            Q_EMIT errorOccurred(tr("Microphone disconnected or unavailable."));
        }
    });
    connect(m_input,&QIODevice::readyRead,this,[this] {
        if (!m_input || !m_writer) return;
        const auto previous=voiceDuration();
        if (!m_writer->append(m_input->readAll())) {
            finishVoice(false);
            Q_EMIT errorOccurred(tr("Failed to write the voice message."));
            return;
        }
        if (voiceDuration()>=VoiceWriter::limitMs) stopVoice();
        else if (previous/50!=voiceDuration()/50) Q_EMIT voiceChanged();
    });
    Q_EMIT voiceChanged();
}

void ChatController::stopVoice()
{
    if (!m_writer) return;
    m_capture->disconnect(this);
    if (m_input) m_input->disconnect(this);
    m_input=nullptr;
    m_capture->stop();
    m_capture->deleteLater();
    m_capture=nullptr;
    m_voiceLength=m_writer->duration();
    m_voicePeaks=m_writer->waveform();
    m_voiceReady=m_voiceLength>=200 && m_writer->finish();
    m_writer.reset();
    if (!m_voiceReady) {
        const bool tooShort=m_voiceLength<200;
        finishVoice(false);
        Q_EMIT errorOccurred(tooShort ? tr("Hold the microphone to record a voice message.") : tr("Could not finish the voice recording."));
    } else Q_EMIT voiceChanged();
}

void ChatController::finishVoice(bool send)
{
    if (m_voiceDraft.isEmpty()) return;
    if (m_capture) {
        m_capture->disconnect(this);
        if (m_input) m_input->disconnect(this);
        m_input=nullptr;
        m_capture->stop();
        m_capture->deleteLater();
        m_capture=nullptr;
    }
    m_writer.reset();
    const auto draft=m_voiceDraft;
    const bool ready=send && m_voiceReady && canSend();
    m_voiceDraft=QUrl();
    m_voiceReady=false;
    m_voiceLength=0;
    m_voicePeaks.clear();
    Q_EMIT voiceChanged();
    if (ready) sendFile(draft);
    else m_files->store()->discard(draft);
}

bool ChatController::saveContact(qint64 peer, const QVariantMap &details)
{
    if (peer<=0 || !m_session->loggedIn() || peer==qint64(m_session->userId())) return false;
    auto next=m_contacts;
    const auto key=QString::number(peer);
    if (details.isEmpty()) next.remove(key);
    else {
        const auto alias=details.value("name").toString().trimmed().left(80);
        if (alias.isEmpty()) return false;
        next.insert(key,QVariantMap{{"name",alias},{"address",details.value("address").toString().trimmed().left(300)},
                                    {"note",details.value("note").toString().trimmed().left(2000)}});
    }
    if (!m_files->store()->savePreferences("contacts",next)) return false;
    m_contacts=next;
    searchUsers(m_searchQuery);
    Q_EMIT personalChanged();
    if (peer==qint64(m_activePeer)) {
        m_activePeerName=nameForUser(peer);
        Q_EMIT activeConversationChanged();
    }
    return true;
}

void ChatController::movePin(qint64 conversation,int position)
{
    if (conversation<=0 || !m_session->loggedIn()) return;
    const auto key=QString::number(conversation);
    auto pins=m_pins;
    const int limit=m_session->account().value("pinLimit",3).toInt();
    if (position>=0 && !pins.contains(key) && limit>=0 && pins.size()>=limit) {
        Q_EMIT errorOccurred(tr("Your plan allows %1 pinned chats.").arg(limit));
        return;
    }
    pins.removeAll(key);
    if (position>=0) pins.insert(qMin(position,int(pins.size())),key);
    if (!m_files->store()->savePreferences("pins",{{"order",pins}})) {
        Q_EMIT errorOccurred(tr("Could not save the pinned chats."));
        return;
    }
    m_pins=pins;
    m_conversations->order(pins);
    Q_EMIT personalChanged();
}

void ChatController::personal(const QString &action, qint64 peer, bool both, const QString &date)
{
    proto::PersonalRequest::Action kind;
    if (!m_session->loggedIn() || !proto::PersonalRequest::Action_Parse(action.toStdString(),&kind)) return;
    auto env=EnvelopeFactory::request();
    auto *req=env.mutable_personal_request();
    req->set_action(kind);
    req->set_peer(peer);
    req->set_both(both);
    req->set_birthday(date.toStdString());
    m_network->post(env);
}

void ChatController::applyPersonal(const proto::PersonalState &state)
{
    if (m_primary) return;
    m_birthday=QString::fromStdString(state.birthday());
    const auto wasBlocked=m_blocked.contains(QString::number(m_activePeer));
    m_blocked.clear();
    for (auto id : state.blocked()) m_blocked.append(QString::number(id));
    if (wasBlocked!=m_blocked.contains(QString::number(m_activePeer))) Q_EMIT activeConversationChanged();
    for (const auto &cut : state.cleared()) {
        const auto id=cut.conversation();
        QPair<MessageId,bool> value{cut.through(),cut.removed()};
        if (m_cutoffs.contains(id) && m_cutoffs.value(id)==value) continue;
        m_cutoffs.insert(id,value);
        Q_EMIT searchInvalidated();
        m_files->store()->clearShared(id,cut.through());
        const bool applied=m_conversations->clearThrough(id,cut.through(),cut.removed());
        if (applied && cut.removed() && m_pins.contains(QString::number(id))) movePin(id,-1);
        if (m_activeConversation==id) {
            if (applied && cut.removed()) openConversationWith(0,{});
            else openHistory(id,m_activePeerName);
        }
        Q_EMIT unreadChanged();
    }
    Q_EMIT personalChanged();
    const auto today=QDate::currentDate().toString(Qt::ISODate);
    auto reminded=m_files->store()->preferences("birthdayReminders");
    if (reminded.value("date")!=today) reminded={{"date",today}};
    QStringList names;
    for (auto user : state.birthdays_today()) {
        const auto key=QString::number(user);
        if (reminded.contains(key)) continue;
        const auto found=state.birthday_names().find(user);
        if (!m_names.contains(user) && found==state.birthday_names().end()) continue;
        names.append(m_names.contains(user) ? nameForUser(user) : QString::fromStdString(found->second));
        reminded.insert(key,true);
    }
    if (!names.isEmpty()) {
        m_files->store()->savePreferences("birthdayReminders",reminded);
        Q_EMIT incomingMessage(tr("Birthdays today"),names.join(", "));
    }
}

QString ChatController::nameForUser(qint64 id) const
{
    if (id && id==qint64(m_session->userId())) return m_session->displayName();
    auto alias=m_contacts.value(QString::number(id)).toMap().value("name").toString();
    if (!alias.isEmpty()) return alias;
    return m_names.value(UserId(id), tr("User %1").arg(id));
}

QVariantList ChatController::matchingChats(const QString &term,bool channelsOnly) const
{
    auto query=term.trimmed();
    if (query.startsWith('#') || query.startsWith('@')) query.remove(0,1);
    QVariantList rows;
    if (query.isEmpty() && !channelsOnly) return rows;
    const auto number=query.toULongLong();
    auto add=[&](QVariantMap map) {
        const auto id=map["chat"].toULongLong();
        if (number && id==number) rows.prepend(map);
        else if (map["title"].toString().contains(query,Qt::CaseInsensitive) || map["handle"].toString().contains(query,Qt::CaseInsensitive)) rows.append(map);
    };
    for (const auto &entry : m_spaces) {
        const auto room=entry.toMap();
        if (channelsOnly && !room.value("channel").toBool()) continue;
        add({{"chat",room.value("id")},{"handle",room.value("handle")},{"title",room.value("title")},{"picture",room.value("picture")},
             {"member",room.value("member")},{"pending",room.value("pending")},{"count",room.value("count")},
             {"kind",room.value("channel").toBool() ? "channel" : "group"}});
    }
    if (!channelsOnly) {
        for (int i=0;i<m_conversations->rowCount();++i) {
            const auto index=m_conversations->index(i);
            if (!index.data(ConversationModel::SpaceKindRole).toString().isEmpty()) continue;
            const auto peer=index.data(ConversationModel::PeerUserIdRole).toLongLong();
            add({{"chat",index.data(ConversationModel::ConversationIdRole)},{"peer",peer},
                 {"title",peer ? nameForUser(peer) : index.data(ConversationModel::TitleRole).toString()},
                 {"kind",peer ? "personal" : "meeting"},{"member",true}});
        }
    }
    return rows;
}

void ChatController::searchMessages(const QString &term,qint64 room,bool mine,qint64 before)
{
    const auto serial=++m_chatSearch;
    if (!m_session->loggedIn() || (term.trimmed().isEmpty() && !mine)) {
        Q_EMIT matchesReady({},0,{});
        return;
    }
    auto env=EnvelopeFactory::request();
    auto *request=env.mutable_chat_search_req();
    request->set_query(term.trimmed().left(128).toStdString());
    request->set_conversation_id(room);
    request->set_before_message_id(before);
    request->set_mine(mine);
    auto *watcher=new QFutureWatcher<proto::Envelope>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,serial] {
        watcher->deleteLater();
        if (serial!=m_chatSearch || !m_session->loggedIn()) return;
        try {
            const auto reply=watcher->result();
            if (reply.has_chat_search_res()) {
                const auto &res=reply.chat_search_res();
                QVariantList hits;
                for (const auto &h : res.hits()) {
                    const auto peer=h.peer_id();
                    QString title=QString::fromStdString(h.title());
                    if (peer && m_contacts.contains(QString::number(peer))) title=nameForUser(peer);
                    if (title.isEmpty()) title=m_meetings.value(h.conversation_id(),tr("Meeting chat"));
                    hits.append(QVariantMap{{"id",qint64(h.message_id())},{"chat",qint64(h.conversation_id())},
                        {"peer",qint64(peer)},{"title",title},{"kind",QString::fromStdString(h.kind())},
                        {"author",QString::fromStdString(h.author())},{"body",QString::fromStdString(h.snippet())},
                        {"sent",qint64(h.timestamp_ms())}});
                }
                Q_EMIT matchesReady(hits,qint64(res.next_before()),{});
                return;
            }
        } catch (const std::exception &) {}
        Q_EMIT matchesReady({},0,tr("Could not search messages. Try again."));
    });
    watcher->setFuture(m_network->request(env));
}

void ChatController::openMatch(const QVariantMap &hit)
{
    const auto room=hit.value("chat").toULongLong();
    const auto message=hit.value("id").toULongLong();
    if (!room || !message) return;
    const auto current=space(room);
    if (!current.isEmpty() && !current.value("member").toBool()) return;
    m_activePeer=hit.value("peer").toULongLong();
    const auto title=hit.value("title").toString();
    if (m_activePeer && !m_names.contains(m_activePeer)) m_names[m_activePeer]=title;
    if (hit.value("kind").toString()=="meeting") m_meetings[room]=title;
    m_activePeerPresence=m_presence.value(m_activePeer,proto::PRESENCE_OFFLINE);
    m_matchTerm=hit.value("term").toString().trimmed().left(128);
    openHistory(room,title,message);
}

void ChatController::returnToLatest()
{
    if (m_searchAnchor) openHistory(m_activeConversation,m_activePeerName);
}

void ChatController::searchUsers(const QString &query)
{
    m_latestSearchSeq = 0;
    m_searchQuery = query.trimmed();
    m_searchDebounce->start();
}

void ChatController::sendSearch()
{
    if (!m_session->loggedIn())
        return;

    proto::Envelope env = EnvelopeFactory::request();
    if (env.seq() == 0)
        env.set_seq(EnvelopeFactory::nextSeq());
    auto *req = env.mutable_user_search_req();
    req->set_query(m_searchQuery.toStdString());
    req->set_limit(50);

    const quint64 seq = env.seq();
    m_latestSearchSeq = seq;

    auto *watcher = new QFutureWatcher<proto::Envelope>(this);
    connect(watcher, &QFutureWatcher<proto::Envelope>::finished, this, [this, watcher, seq] {
        watcher->deleteLater();
        if (seq != m_latestSearchSeq)
            return;

        proto::Envelope reply;
        try {
            reply = watcher->result();
        } catch (const std::exception &ex) {
            Q_EMIT errorOccurred(QString::fromUtf8(ex.what()));
            return;
        }
        if (!reply.has_user_search_res())
            return;

        QList<proto::UserInfo> users;
        users.reserve(reply.user_search_res().users_size());
        for (const proto::UserInfo &user : reply.user_search_res().users()) {
            m_names[user.id()] = QString::fromStdString(user.display_name());
            m_presence[user.id()] = user.presence();
            m_presenceTimes[QString::number(user.id())]=qint64(user.last_active_ms());
            if (m_activePeer == user.id() && m_activePeerPresence != user.presence()) {
                m_activePeerPresence = user.presence();
                Q_EMIT activePeerPresenceChanged();
            }
            users.append(user);
        }
        Q_EMIT presenceTimesChanged();
        // Locally named contacts stay searchable even if the directory limit
        // excludes the account or the conversation no longer has messages.
        QSet<quint64> present;
        for (const auto &user:users) present.insert(user.id());
        for (auto it=m_contacts.cbegin();it!=m_contacts.cend();++it) {
            const auto id=it.key().toULongLong();
            const auto details=it.value().toMap();
            const auto title=details["name"].toString();
            if (!id || present.contains(id) || !(title+" "+details["address"].toString()).contains(m_searchQuery,Qt::CaseInsensitive)) continue;
            proto::UserInfo user;
            user.set_id(id);
            user.set_display_name(title.toStdString());
            user.set_presence(m_presence.value(id));
            users.append(user);
        }
        QHash<quint64,qint64> recent;
        for (int i=0;i<m_conversations->rowCount();++i) {
            const auto idx=m_conversations->index(i);
            const auto peer=idx.data(ConversationModel::PeerUserIdRole).toULongLong();
            if (peer) recent.insert(peer,idx.data(ConversationModel::LastTimestampRole).toLongLong());
        }
        std::stable_sort(users.begin(),users.end(),[&recent](const auto &a,const auto &b){
            return recent.value(a.id())>recent.value(b.id());
        });
        m_searchResults->setUsers(users);
    });
    watcher->setFuture(m_network->request(env));
}

void ChatController::openConversationWith(qint64 userId, const QString &displayName)
{
    m_activePeer = UserId(userId);
    if (m_activePeer && !m_names.contains(m_activePeer))
        m_names[m_activePeer] = displayName;
    m_activePeerPresence = m_presence.value(m_activePeer, proto::PRESENCE_OFFLINE);
    openHistory(0, userId ? nameForUser(userId) : displayName);
}

void ChatController::openConversation(qint64 conversationId, const QString &title)
{
    const auto current = space(conversationId);
    if (!current.isEmpty() && !current.value("member").toBool()) return;
    m_activePeer = 0;
    m_activePeerPresence = proto::PRESENCE_OFFLINE;
    const QString name = title.trimmed().isEmpty() ? tr("Meeting chat") : title.trimmed();
    if (!current.isEmpty()) {
        openHistory(ConversationId(conversationId),current.value("title").toString());
        return;
    }
    m_meetings[conversationId] = name;
    if (m_primary && m_primary->m_meetings.value(conversationId).isNull()) {
        m_primary->m_meetings[conversationId] = name;
        connect(this,&QObject::destroyed,m_primary,[owner=m_primary,conversationId] {
            if (!owner->m_meetings.contains(conversationId)) return;
            // Keep only the closed ID until logout. Ignore delayed events without
            // retaining a title, messages or attachments. A rejoin restores the title.
            owner->m_meetings[conversationId]=QString();
            owner->releaseMeetingTransfers(conversationId);
            const auto removed=owner->m_outgoing.removeIf([conversationId](const auto &item) {
                return item.send.conversation_id()==ConversationId(conversationId);
            });
            // The dying panel is still connected to this signal until QObject finishes teardown.
            if (removed) QMetaObject::invokeMethod(owner,&ChatController::outboxChanged,Qt::QueuedConnection);
        });
    }
    openHistory(ConversationId(conversationId), name);
}

void ChatController::openHistory(ConversationId conversation, const QString &title,MessageId anchor)
{
    if (conversation!=m_activeConversation && m_meetings.contains(m_activeConversation))
        releaseMeetingTransfers(m_activeConversation);
    if (m_roomPreviews && conversation!=m_activeConversation) {
        delete m_roomPreviews;
        m_roomPreviews=nullptr;
    }
    finishVoice(false);
    setTyping(false);
    ++m_mentionRequest;
    m_mentions.clear();
    Q_EMIT mentionsChanged();
    ++m_historyRequest;
    m_loadingHistory=false;
    m_searchAnchor=anchor;
    m_hasNewer=bool(anchor);
    if (!anchor) m_matchTerm.clear();
    m_activePeerName = title;
    m_activeConversation = conversation;
    if (conversation && !space(conversation).isEmpty() && !space(conversation)["channel"].toBool()) {
        auto query=EnvelopeFactory::event();
        query.mutable_huddle()->set_group_id(conversation);
        m_network->post(query);
    }
    if (m_mentioned.removeAll(QString::number(conversation))) {
        m_files->store()->savePreferences("mentions",{{"rooms",m_mentioned}});
        Q_EMIT unreadChanged();
    }
    ++m_pinRequest;
    m_messagePins.clear();
    Q_EMIT messagePinsChanged();
    m_messages->clear();
    m_messages->setContext(m_activeConversation, m_session->userId());
    Q_EMIT activeConversationChanged();
    Q_EMIT activePeerPresenceChanged();
    if (canRead()) {
        showPending();
        requestHistory(0);
    }
}

void ChatController::toggleImportant(const QString &key)
{
    if (!QRegularExpression("^[pc][1-9][0-9]*$").match(key).hasMatch()) return;
    auto next=m_important;
    if (!next.removeAll(key)) next.append(key);
    if (!m_files->store()->savePreferences("important",{{"chats",next}})) return;
    m_important=next;
    Q_EMIT personalChanged();
}

int ChatController::roomUnread(qint64 id) const { return m_conversations->unread(id); }

void ChatController::resolveMention(const QString &name)
{
    if (name.isEmpty() || name.size()>64) return;
    auto env=EnvelopeFactory::request();
    env.mutable_user_search_req()->set_query(name.toStdString());
    env.mutable_user_search_req()->set_limit(100);
    auto *job=new QFutureWatcher<proto::Envelope>(this);
    connect(job,&QFutureWatcherBase::finished,this,[this,job,name,session=m_spaceSession] {
        job->deleteLater();
        if (!m_session->loggedIn() || session!=m_spaceSession || m_session->locked()) return;
        try {
            const auto result=job->result();
            for (const auto &u:result.user_search_res().users()) {
                if (!QString::fromStdString(u.username()).compare(name,Qt::CaseInsensitive)) {
                    Q_EMIT mentionFound(u.id(),QString::fromStdString(u.display_name()),int(u.presence()));
                    return;
                }
            }
        } catch (const std::exception &) {}
        Q_EMIT errorOccurred(tr("This account is unavailable."));
    });
    job->setFuture(m_network->request(env));
}

void ChatController::findMentions(const QString &query)
{
    const auto token = ++m_mentionRequest;
    m_mentions.clear();
    Q_EMIT mentionsChanged();
    if (!canSend()) return;
    auto env = EnvelopeFactory::request();
    env.mutable_user_search_req()->set_query(query.toStdString());
    env.mutable_user_search_req()->set_limit(10);
    auto *watcher = new QFutureWatcher<proto::Envelope>(this);
    connect(watcher, &QFutureWatcher<proto::Envelope>::finished, this, [this, watcher, token] {
        watcher->deleteLater();
        if (token != m_mentionRequest || watcher->isCanceled()) return;
        try {
            const auto reply = watcher->result();
            for (const auto &user : reply.user_search_res().users())
                m_mentions.append(QVariantMap{{"id",qint64(user.id())},{"name", QString::fromStdString(user.display_name())},
                                             {"username", QString::fromStdString(user.username())}});
            Q_EMIT mentionsChanged();
        } catch (const std::exception &) { /* best-effort completion */ }
    });
    watcher->setFuture(m_network->request(env));
}

void ChatController::copyText(const QString &text)
{
    QGuiApplication::clipboard()->setText(text);
}

void ChatController::react(qint64 id, const QString &emoji)
{
    action(proto::ChatAction::REACT, id, emoji);
}

void ChatController::action(proto::ChatAction::Kind kind, MessageId id, const QString &reaction)
{
    if (!m_activeConversation || !m_session->loggedIn()) return;
    if (kind!=proto::ChatAction::READ && !canSend()) {
        const auto room=activeSpace();
        if (kind!=proto::ChatAction::REACT || !room.value("channel").toBool()
            || !room.value("member").toBool() || room.value("archived").toBool()) return;
    }
    auto env = EnvelopeFactory::request();
    auto *a = env.mutable_chat_action();
    a->set_conversation_id(m_activeConversation);
    a->set_kind(kind);
    if (kind==proto::ChatAction::EDIT) a->set_replacement_text(reaction.toStdString());
    else if (!reaction.isEmpty()) a->set_reaction(reaction.toStdString());
    a->set_message_id(id);
    m_network->post(env);
}

void ChatController::acknowledge()
{
    if (m_thread && !m_searchAnchor) {
        const auto id = m_messages->newestIncoming();
        if (id) action(proto::ChatAction::READ, id);
    }
}

void ChatController::requestPins(quint64 generation,MessageId before,QVariantList pins)
{
    auto env=EnvelopeFactory::request();
    auto *req=env.mutable_chat_history_req();
    req->set_conversation_id(m_activeConversation);
    req->set_before_message_id(before);
    req->set_pins_only(true);
    auto *watcher=new QFutureWatcher<proto::Envelope>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,generation,pins=std::move(pins)]() mutable {
        watcher->deleteLater();
        if (generation!=m_pinRequest) return;
        try {
            const auto reply=watcher->result();
            if (reply.has_chat_history_res()) receivePins(reply.chat_history_res(),generation,std::move(pins));
        } catch (const std::exception &) { Q_EMIT errorOccurred(tr("Could not refresh pinned messages.")); }
    });
    watcher->setFuture(m_network->request(env));
}

void ChatController::receivePins(const proto::ChatHistoryRes &page,quint64 generation,QVariantList pins)
{
    if (page.conversation_id()!=m_activeConversation || generation!=m_pinRequest) return;
    for (const auto &pin:page.pins())
        pins.append(QVariantMap{{"id",qint64(pin.id())},{"by",qint64(pin.pinned_by())},
                                {"preview",QString::fromStdString(pin.preview())}});
    if (page.more_pins() && page.pins_size()) {
        requestPins(generation,page.pins(page.pins_size()-1).id(),std::move(pins));
        return;
    }
    if (pins.size()>1 && !m_meetings.contains(m_activeConversation)) {
        const auto order=m_files->store()->preferences("pins/"+QString::number(m_activeConversation)).value("order").toStringList();
        QHash<QString,int> ranks;
        for (int i=0;i<order.size();++i) ranks.insert(order[i],i);
        if (!ranks.isEmpty()) std::stable_sort(pins.begin(),pins.end(),[&ranks](const QVariant &x,const QVariant &y) {
            return ranks.value(x.toMap()["id"].toString(),-1)<ranks.value(y.toMap()["id"].toString(),-1);
        });
    }
    m_messagePins=std::move(pins);
    Q_EMIT messagePinsChanged();
}

void ChatController::moveMessagePin(int from,int to)
{
    if (!m_activeConversation || from<0 || from>=m_messagePins.size() || to<0 || to>=m_messagePins.size() || from==to) return;
    auto pins=m_messagePins;
    pins.move(from,to);
    QStringList order;
    for (const auto &pin:pins) order.append(pin.toMap()["id"].toString());
    if (!m_meetings.contains(m_activeConversation) && !m_files->store()->savePreferences("pins/"+QString::number(m_activeConversation),{{"order",order}})) {
        Q_EMIT errorOccurred(tr("Could not save pinned message order."));
        return;
    }
    auto env=EnvelopeFactory::request();
    auto *action=env.mutable_chat_action();
    action->set_conversation_id(m_activeConversation);
    action->set_kind(proto::ChatAction::PIN_ORDER);
    for (const auto &pin:pins) {
        const auto entry=pin.toMap();
        if (entry["by"].toULongLong()==m_session->userId()) action->add_pin_order(entry["id"].toULongLong());
    }
    if (action->pin_order_size()) m_network->post(env);
    m_messagePins=std::move(pins);
    Q_EMIT messagePinsChanged();
}

void ChatController::visitPin(qint64 id)
{
    if (id<=0 || !canRead()) return;
    if (m_messages->rowForMessage(id)>=0) { Q_EMIT pinnedHere(id); return; }
    m_matchTerm.clear();
    openHistory(m_activeConversation,m_activePeerName,MessageId(id));
}

void ChatController::pinMessage(qint64 id, bool pin)
{
    const int limit=m_session->account().value("pinLimit",3).toInt();
    if (pin && limit>=0
        && std::count_if(m_messagePins.cbegin(),m_messagePins.cend(),[this](const QVariant &m) {
            return m.toMap()["by"].toULongLong()==m_session->userId();
        })>=limit) {
        Q_EMIT errorOccurred(tr("Your plan allows %1 pinned messages per chat.").arg(limit));
        return;
    }
    action(pin ? proto::ChatAction::PIN : proto::ChatAction::UNPIN, id);
}

bool ChatController::editMessage(qint64 id,const QString &text)
{
    if (!canSend() || id<=0 || text.trimmed().isEmpty() || !m_session->loggedIn()) return false;
    if (text.toUtf8().size()>8192) {
        Q_EMIT errorOccurred(tr("The edited message exceeds 8192 bytes."));
        return false;
    }
    action(proto::ChatAction::EDIT,MessageId(id),text);
    return true;
}

void ChatController::deleteMessage(qint64 id)
{
    action(proto::ChatAction::DELETE_MESSAGE, id);
}

void ChatController::enforcePinLimit()
{
    if (m_primary || m_pins.isEmpty()) return;
    const int cap=m_session->account().value("pinLimit",-1).toInt();
    if (cap<0 || m_pins.size()<=cap) return;
    m_pins=m_pins.mid(0,cap);
    m_files->store()->savePreferences("pins",{{"order",m_pins}});
    m_conversations->order(m_pins);
    Q_EMIT personalChanged();
}

QVariantMap ChatController::typingByRoom() const
{
    QVariantMap result;
    for (auto it=m_typists.cbegin();it!=m_typists.cend();++it)
        result[QString::number(it.key())]=it->size()==1 ? it->cbegin()->name : tr("%1 users").arg(it->size());
    return result;
}

QString ChatController::typingName() const
{
    return typingByRoom().value(QString::number(m_activeConversation)).toString();
}

void ChatController::stopTyping(ConversationId room,UserId user)
{
    auto it=m_typists.find(room);
    if (it==m_typists.end() || !it->remove(user)) return;
    if (it->isEmpty()) m_typists.erase(it);
    if (m_typists.isEmpty()) m_typingTimeout->stop();
    Q_EMIT typingChanged();
}

void ChatController::setTyping(bool active)
{
    if (active && !m_typingThrottle->isActive() && m_activeConversation) {
        m_sentTyping=true;
        action(proto::ChatAction::TYPING);
        m_typingThrottle->start(1500);
    } else if (!active && m_sentTyping) {
        m_sentTyping=false;
        action(proto::ChatAction::STOP_TYPING);
        m_typingThrottle->stop();
    }
}

QVariantMap ChatController::outbox() const
{
    QVariantMap result;
    for (const auto &item:m_outgoing) {
        const auto &send=item.send;
        const QString key=send.to_user_id() ? "p"+QString::number(send.to_user_id()) : "c"+QString::number(send.conversation_id());
        const auto body=send.has_attachment()?send.attachment().name():send.text();
        result.insert(key,QVariantMap{{"body",QString::fromStdString(body).simplified()},
                                     {"failed",!item.failure.isEmpty()},{"stamp",item.created}});
    }
    return result;
}

void ChatController::enqueue(proto::ChatSend send)
{
    if (m_primary) return m_primary->enqueue(std::move(send));
    send.set_client_msg_id(Ids::uuid().toStdString());
    QueuedMessage item;
    item.send=std::move(send);
    item.created=QDateTime::currentMSecsSinceEpoch();
    if (!m_meetings.contains(item.send.conversation_id()) && !m_files->store()->saveOutgoing(item))
        Q_EMIT errorOccurred(tr("Cannot save the pending message locally. Keep this session open until it sends."));
    m_outgoing.append(item);
    Q_EMIT outboxChanged();
    sendPending();
}

void ChatController::sendPending()
{
    if (!m_session->loggedIn() || m_primary) return;
    const auto now=QDateTime::currentMSecsSinceEpoch();
    qint64 next=0;
    for (auto &item:m_outgoing) {
        if (!item.failure.isEmpty()) continue;
        if (item.nextTry<=now) {
            auto env=EnvelopeFactory::request();
            *env.mutable_chat_send()=item.send;
            item.sequence=env.seq();
            item.nextTry=now+qMin(60000,5000 << qMin(item.attempts,4));
            ++item.attempts;
            m_network->post(env);
        }
        if (!next || item.nextTry<next) next=item.nextTry;
    }
    if (next) m_resend->start(int(qBound(qint64(1),next-now,qint64(60000))));
    else m_resend->stop();
}

void ChatController::showPending()
{
    if (!canRead() || m_hasNewer) return;
    const auto &queue=m_primary ? m_primary->m_outgoing : m_outgoing;
    for (const auto &item:queue) {
        const auto &send=item.send;
        if ((m_activeConversation && m_activeConversation==send.conversation_id())
            || (m_activePeer && m_activePeer==send.to_user_id()))
            m_messages->appendLocal(send,item.created,item.failure);
    }
}

void ChatController::removePending(const QString &id)
{
    for (int i=0;i<m_outgoing.size();++i) {
        if (m_outgoing.at(i).send.client_msg_id()!=id.toStdString()) continue;
        m_files->store()->removeOutgoing(id);
        m_outgoing.removeAt(i);
        if (m_outgoing.isEmpty()) m_resend->stop();
        Q_EMIT outboxChanged();
        break;
    }
}

void ChatController::confirmed(const proto::ChatEvt &message)
{
    auto *owner=m_primary ? m_primary : this;
    if (message.from_user_id()!=m_session->userId() || message.client_msg_id().empty() || owner->m_outgoing.isEmpty()) return;
    owner->removePending(QString::fromStdString(message.client_msg_id()));
}

void ChatController::retryMessage(const QString &id)
{
    if (!canSend()) return;
    auto *owner=m_primary ? m_primary : this;
    for (auto &item:owner->m_outgoing) {
        if (item.failure.isEmpty() || item.send.client_msg_id()!=id.toStdString()) continue;
        item.failure.clear();
        item.nextTry=0;
        item.attempts=0;
        if (!m_meetings.contains(item.send.conversation_id())) m_files->store()->saveOutgoing(item);
        Q_EMIT owner->outboxChanged();
        owner->sendPending();
        break;
    }
}

void ChatController::discardFailed(const QString &id)
{
    if (m_primary) return m_primary->discardFailed(id);
    for (const auto &item:m_outgoing) {
        if (item.failure.isEmpty() || item.send.client_msg_id()!=id.toStdString()) continue;
        removePending(id);
        m_messages->reject(id);
        for (auto *panel:findChildren<ChatController *>(Qt::FindDirectChildrenOnly)) panel->m_messages->reject(id);
        break;
    }
}

void ChatController::sendText(const QString &text, qint64 replyId)
{
    const QString trimmed=text.trimmed();
    if (trimmed.isEmpty() || !canSend()) return;
    returnToLatest();
    proto::ChatSend send;
    send.set_conversation_id(m_activeConversation);
    send.set_to_user_id(m_activePeer);
    send.set_text(trimmed.toStdString());
    if (replyId>0) send.set_reply_to_id(replyId);
    setTyping(false);
    enqueue(std::move(send));
}

void ChatController::sendFile(const QUrl &localFile)
{
    if (!canSend())
        return;
    const QString path = localFile.isLocalFile() ? localFile.toLocalFile() : localFile.toString();
    if (path.isEmpty())
        return;
    returnToLatest();
    const auto transfer=m_files->upload(path, m_activeConversation, m_activePeer);
    if (m_meetings.contains(m_activeConversation)) m_transfers->markTemporary(transfer,m_activeConversation);
}

void ChatController::loadMore()
{
    if (!canRead() || !m_messages->hasMore())
        return;

    requestHistory(m_messages->oldestMessageId());
}

void ChatController::loadNewer()
{
    if (!m_hasNewer || !m_messages->rowCount()) return;
    const auto last=m_messages->index(m_messages->rowCount()-1).data(ChatModel::MessageIdRole).toULongLong();
    if (last) requestHistory(0,last);
}

void ChatController::browseHistory(qint64 root,qint64 before)
{
    if (!m_activeConversation || root<0 || before<0) return;
    auto env=EnvelopeFactory::request();
    auto *req=env.mutable_chat_history_req();
    req->set_conversation_id(m_activeConversation);
    req->set_thread_root(root);
    req->set_before_message_id(before);
    req->set_limit(100);
    req->set_calendar(!root);
    if (!root) {
        // New Windows zone names can precede Qt's IANA mapping. In that case
        // preserve the local day instead of letting the server group by UTC.
        auto zone=QTimeZone::systemTimeZoneId();
        const auto now=QDateTime::currentDateTime();
        const QTimeZone local(zone);
        if (!local.isValid() || local.offsetFromUtc(now)!=now.offsetFromUtc())
            zone=QTimeZone(now.offsetFromUtc()).id();
        req->set_timezone(zone.toStdString());
    }
    auto *watcher=new QFutureWatcher<proto::Envelope>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,root,before,room=m_activeConversation,generation=++m_browseRequest] {
        watcher->deleteLater();
        if (generation!=m_browseRequest || room!=m_activeConversation) return;
        try {
            const auto reply=watcher->result();
            if (reply.has_chat_history_res()) {
                const auto &res=reply.chat_history_res();
                if (!root) {
                    QVariantMap dates;
                    for (const auto &date:res.dates()) dates[QString::fromStdString(date.first)]=qint64(date.second);
                    Q_EMIT calendarReady(dates);
                } else {
                    QVariantList rows;
                    for (const auto &m:res.messages())
                        rows.append(QVariantMap{{"id",qint64(m.message_id())},{"author",QString::fromStdString(m.from_display_name())},
                            {"body",QString::fromStdString(m.text())},{"attachment",QString::fromStdString(m.attachment().name())},
                            {"deleted",m.deleted()},{"sent",qint64(m.timestamp_ms())},{"parentId",qint64(m.reply_to_id())}});
                    Q_EMIT threadReady(root,rows,res.has_more(),before);
                }
                return;
            }
        } catch (const std::exception &) {}
        if (root) Q_EMIT threadReady(root,{},false,before);
        Q_EMIT errorOccurred(tr("Could not load the conversation."));
    });
    watcher->setFuture(m_network->request(env));
}

void ChatController::requestHistory(MessageId before, MessageId after)
{
    if (m_loadingHistory && (before || after)) return;
    m_loadingHistory=true;
    proto::Envelope env = EnvelopeFactory::request();
    auto *req = env.mutable_chat_history_req();
    req->set_conversation_id(m_activeConversation);
    req->set_peer_user_id(m_activePeer);
    req->set_before_message_id(before);
    if (after) req->set_after_message_id(after);
    else if (!before && m_searchAnchor) req->set_around_message_id(m_searchAnchor);
    req->set_limit(before || after ? 100 : 50);

    auto *watcher = new QFutureWatcher<proto::Envelope>(this);
    connect(watcher, &QFutureWatcher<proto::Envelope>::finished, this,
            [this, watcher, request = ++m_historyRequest, before, after] {
        watcher->deleteLater();
        if (request != m_historyRequest)
            return;
        m_loadingHistory=false;
        try {
            const auto reply = watcher->result();
            if (!reply.has_chat_history_res()) {
                Q_EMIT errorOccurred(tr("Could not load the conversation."));
                return;
            }
            const auto &res = reply.chat_history_res();
            m_activeConversation = res.conversation_id();
            m_messages->setContext(m_activeConversation, m_session->userId());
            if (!before && !after) receivePins(res,++m_pinRequest);
            QList<proto::ChatEvt> messages;
            for (const auto &message : res.messages()) {
                if (!message.from_display_name().empty())
                    m_names[message.from_user_id()] = QString::fromStdString(message.from_display_name());
                messages.append(message);
            }
            if (!before && !after && m_searchAnchor && std::none_of(messages.cbegin(),messages.cend(),
                    [this](const auto &m){ return !m.deleted() && m.message_id()==m_searchAnchor; })) {
                Q_EMIT errorOccurred(tr("This message is no longer available."));
                returnToLatest();
                return;
            }
            if (!m_meetings.contains(m_activeConversation)) m_files->store()->index(messages);
            for (const auto &message:messages) {
                if (message.from_user_id()!=m_session->userId() || message.client_msg_id().empty()) continue;
                const auto &queue=m_primary ? m_primary->m_outgoing : m_outgoing;
                if (queue.isEmpty()) break;
                confirmed(message);
            }
            if (!before) m_hasNewer=res.has_newer();
            if (after) {
                for (const auto &message:messages) m_messages->appendOrConfirm(message);
                showPending();
                Q_EMIT activeConversationChanged();
                return;
            }
            m_messages->prependHistory(messages, res.has_more());
            showPending();
            if (m_thread && !m_searchAnchor) {
                markRead(m_activeConversation);
                if (!before) acknowledge();
                Q_EMIT unreadChanged();
            }
            if (!before) {
                Q_EMIT activeConversationChanged();
                Q_EMIT historyReady();
            }
        } catch (const std::exception &ex) {
            Q_EMIT errorOccurred(QString::fromUtf8(ex.what()));
        }
    });
    watcher->setFuture(m_network->request(env));
}

void ChatController::releaseMeetingTransfers(ConversationId room)
{
    // Finished downloads belong to the user. Drop their rows and cancel only
    // transfers still in flight for this meeting, leaving other sessions alone.
    const auto ids=m_transfers->takeTemporary(room);
    for (const auto &id:ids) m_files->cancel(id);
}

void ChatController::downloadNotice(const QString &asset,const QString &name)
{
    const auto url=m_session->noticeUrl(asset);
    if (!url.isEmpty()) m_files->downloadUrl(url,name,{});
}

void ChatController::downloadAttachment(const QString &fileId, const QString &name)
{
    if (fileId.isEmpty())
        return;
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    const auto transfer=m_files->download(fileId, name, dir);
    if (m_meetings.contains(m_activeConversation)) m_transfers->markTemporary(transfer,m_activeConversation);
}

void ChatController::onEvent(const proto::Envelope &envelope)
{
    if (!m_session->loggedIn())
        return;
    switch (envelope.body_case()) {
    case proto::Envelope::kHuddle: {
        if (m_primary) break;
        const auto &h=envelope.huddle();
        const auto key=QString::number(h.message_id());
        if (!h.members()) m_huddles.remove(key);
        else m_huddles[key]=QVariantMap{{"code",QString::fromStdString(h.code())},
            {"count",int(h.members())},{"level",int(h.level())},{"tick",++m_pulse}};
        Q_EMIT huddlesChanged();
        break;
    }
    case proto::Envelope::kPersonalState:
        applyPersonal(envelope.personal_state());
        break;
    case proto::Envelope::kSpacesChanged:
        if (!m_primary && !m_refreshSpaces->isActive()) m_refreshSpaces->start(100);
        break;
    case proto::Envelope::kChatAction: {
        const auto &a = envelope.chat_action();
        using A = proto::ChatAction;
        if (a.kind()==A::EDIT || a.kind() == A::DELETE_MESSAGE || a.kind()==A::ATTACHMENT_EXPIRED) {
            if (a.conversation_id()==m_activeConversation) Q_EMIT threadChanged();
            proto::ChatEvt deleted;
            deleted.set_message_id(a.message_id());
            deleted.set_conversation_id(a.conversation_id());
            deleted.set_deleted(a.kind()==A::DELETE_MESSAGE);
            if (!deleted.deleted()) deleted.set_text(a.replacement_text());
            if (!m_primary && !m_meetings.contains(a.conversation_id())) m_files->store()->index({deleted});
            m_conversations->deleted(a.conversation_id(), a.message_id(), QString::fromStdString(deleted.text()));
            Q_EMIT searchInvalidated();
        }
        if (a.kind()==A::TYPING || a.kind()==A::STOP_TYPING) {
            if (a.actor_id()==m_session->userId()) break;
            if (a.kind()==A::STOP_TYPING) stopTyping(a.conversation_id(),a.actor_id());
            else {
                auto &room=m_typists[a.conversation_id()];
                auto name=QString::fromStdString(a.actor_name());
                if (name.isEmpty()) name=nameForUser(a.actor_id());
                const bool changed=!room.contains(a.actor_id()) || room.value(a.actor_id()).name!=name;
                room.insert(a.actor_id(),Typist{name,QDeadlineTimer(3800)});
                if (!m_typingTimeout->isActive()) m_typingTimeout->start();
                if (changed) Q_EMIT typingChanged();
            }
            break;
        }
        if (a.conversation_id() != m_activeConversation) break;
        {
            m_messages->apply(a);
            if (a.kind()==A::PIN || a.kind()==A::UNPIN || ((a.kind()==A::EDIT || a.kind()==A::DELETE_MESSAGE || a.kind()==A::ATTACHMENT_EXPIRED)
                && !m_messagePins.isEmpty())) requestPins(++m_pinRequest);
            if (a.kind()==A::PIN && a.actor_id()==m_session->userId()) Q_EMIT pinnedHere(a.message_id());
            if (a.kind() == A::DELETE_MESSAGE) Q_EMIT messageDeleted(a.message_id());
        }
        break;
    }
    case proto::Envelope::kPresenceEvt:
        if (!m_primary) onPresence(envelope.presence_evt());
        break;
    case proto::Envelope::kChatEvt:
        onChatEvent(envelope.chat_evt());
        break;
    default:
        break;
    }
}

void ChatController::onChatEvent(const proto::ChatEvt &message)
{
    const UserId me = m_session->userId();
    const UserId from = message.from_user_id();
    const bool fromMe = from == me;
    if (fromMe) confirmed(message);
    if (message.reply_to_id() && message.conversation_id()==m_activeConversation) Q_EMIT threadChanged();
    const ConversationId conv = message.conversation_id();
    if (m_meetings.contains(conv) && m_meetings.value(conv).isNull()) return;

    if (!message.from_display_name().empty())
        m_names[from] = QString::fromStdString(message.from_display_name());
    const bool multi = !message.space_title().empty() || m_meetings.contains(conv);
    const UserId peer = multi ? 0 : (fromMe ? message.to_user_id() : from);
    const bool inActive = !m_hasNewer && (conv == m_activeConversation
                          || (!m_activeConversation && m_activePeer && peer == m_activePeer));
    stopTyping(conv,from);
    if (!fromMe && !m_primary && !message.deleted() && !m_blocked.contains(QString::number(from)))
        Q_EMIT messageArrived();
    if (m_primary && !inActive) return;
    const QString title = inActive ? m_activePeerName
                                   : !message.space_title().empty() ? QString::fromStdString(message.space_title())
                                   : multi ? m_meetings.value(conv) : nameForUser(qint64(peer));
    if (inActive) {
        if (m_activeConversation == 0 && conv != 0) {
            m_activeConversation = conv;
            Q_EMIT activeConversationChanged();
        }
        m_messages->setContext(m_activeConversation, me);
        m_messages->appendOrConfirm(message);
        if (!fromMe) acknowledge();
        if (m_thread && conv != 0)
            markRead(conv);
    }

    const bool temporary=m_meetings.contains(conv);
    if (!m_primary && !temporary) m_files->store()->index({message});
    bool readElsewhere = false;
    if (!m_primary) {
        for (auto *panel : findChildren<ChatController *>(Qt::FindDirectChildrenOnly))
            readElsewhere |= panel->m_thread && (panel->m_activeConversation == conv
                || (!panel->m_activeConversation && peer && panel->m_activePeer == peer));
    }
    const bool unread = !fromMe && !readElsewhere && !(inActive && m_thread);
    if (!m_primary && peer && !m_searchResults->moveToFront(peer) && m_searchQuery.isEmpty())
        m_searchDebounce->start();
    // Each session panel owns its own unread state, independent of Recents.
    if (m_primary || !temporary)
        m_conversations->upsertFromMessage(message, peer ? m_names.value(peer,title) : title, peer, unread);

    if (unread && !m_primary && !temporary && !m_session->loginName().isEmpty()) {
        const auto body=QString::fromStdString(message.text());
        const auto key=QString::number(conv);
        if (body.contains('@') && !m_mentioned.contains(key) &&
            QRegularExpression("(?<![\\w.])@"+QRegularExpression::escape(m_session->loginName())+"(?![\\w-])",
                               QRegularExpression::CaseInsensitiveOption).match(body).hasMatch()) {
            m_mentioned.append(key);
            m_files->store()->savePreferences("mentions",{{"rooms",m_mentioned}});
        }
    }
    if (inActive || unread) Q_EMIT unreadChanged();
    if (unread) {
        const auto body = message.has_attachment() ? tr("Attachment · %1").arg(
            QString::fromStdString(message.attachment().name())) : QString::fromStdString(message.text());
        Q_EMIT incomingMessage(multi ? title + " · " + nameForUser(from) : title, body, conv, peer, title);
    }
}

void ChatController::onPresence(const proto::PresenceEvt &presence)
{
    const UserId user = presence.user_id();
    m_presence[user] = presence.presence();
    m_presenceTimes[QString::number(user)]=qint64(presence.last_active_ms());
    if (presence.last_active_ms()<0)
        for (const auto room:m_typists.keys()) stopTyping(room,user);
    Q_EMIT presenceTimesChanged();
    if (user != 0 && user == m_activePeer && m_activePeerPresence != presence.presence()) {
        m_activePeerPresence = presence.presence();
        Q_EMIT activePeerPresenceChanged();
    }
    if (m_searchResults->updatePresence(user, presence.presence()))
        return;

    if (presence.presence() != proto::PRESENCE_OFFLINE && user != m_session->userId()
        && m_session->loggedIn()) {
        m_searchDebounce->start();
    }
}

} // namespace qm
