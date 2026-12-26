#pragma once
#include <QRegularExpression>

#include "messages.pb.h"
#include <QVariantList>
#include <QImageReader>
#include <QBuffer>
#include <QUrl>

namespace qm {
inline bool prepareSpacePhoto(proto::SpaceRequest *req, const QUrl &file,double zoom=1,double x=.5,double y=.5)
{
    if (!file.isEmpty()) {
        const bool emoji=file.scheme()=="image" && file.host()=="emoji" && QRegularExpression("^/[0-9]{1,2}-[0-9]{1,2}$").match(file.path()).hasMatch();
        if (!file.isLocalFile() && !emoji) return false;
        QImageReader reader(emoji ? ":/emoji/tiles"+file.path()+".png" : file.toLocalFile());
        reader.setAutoTransform(true);
        const auto size=reader.size();
        if (!size.isValid() || qint64(size.width())*size.height()>64000000) {
            return false;
        }
        const auto full = reader.read();
        const int edge = int(qMin(full.width(),full.height())/qBound(1.,zoom,8.));
        if (!edge) return false;
        const auto image = full.copy(qRound(qBound(0.,x,1.)*(full.width()-edge)),qRound(qBound(0.,y,1.)*(full.height()-edge)),edge,edge)
                              .scaled(80,80,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
        QBuffer data;
        data.open(QIODevice::WriteOnly);
        if (image.isNull() || !image.copy((image.width()-80)/2,(image.height()-80)/2,80,80).save(&data,"PNG")) {
            return false;
        }
        req->set_photo(data.data().toStdString());
    }
    return true;
}

inline bool makeSpaceRequest(proto::SpaceRequest &r, const QString &action, qint64 id,
                             qint64 target, const QString &title, bool channel)
{
    proto::SpaceRequest::Action kind;
    if (!proto::SpaceRequest::Action_Parse(action.toStdString(), &kind)) return false;
    r.set_action(kind);
    r.set_id(id);
    r.set_target(target);
    r.set_title(title.toStdString());
    r.set_channel(channel);
    return true;
}

inline QVariantList spaceRows(const proto::SpaceList &list, qint64 me)
{
    auto people = [](const auto &entries) {
        QVariantList result;
        for (const auto &p : entries)
            result.append(QVariantMap{{"id",qint64(p.id())},{"name",QString::fromStdString(p.name())},
                                      {"username",QString::fromStdString(p.username())},{"writer",p.writer()},{"bot",p.bot()}});
        return result;
    };
    QVariantList rows;
    for (const auto &s : list.spaces()) {
        rows.append(QVariantMap{
            {"id",qint64(s.id())}, {"title",QString::fromStdString(s.title())}, {"channel",s.channel()},
            {"owner",qint64(s.owner())}, {"ownerName",QString::fromStdString(s.owner_name())},
            {"mine",me == qint64(s.owner())}, {"member",s.member()}, {"pending",s.pending()},
            {"writable",s.writable()}, {"archived",s.archived()}, {"count",int(s.count())},
            {"members",people(s.members())}, {"applicants",people(s.applicants())},
            {"handle",QString::fromStdString(s.handle())},{"hidden",s.private_space()},{"invited",s.invited()},{"parentGroup",qulonglong(s.parent_group())},
            {"picture",QString::fromStdString(s.picture())}, {"news",s.news()}, {"departing",s.departing()}, {"unread",int(s.unread())},
            {"preview",QString::fromStdString(s.preview())}, {"lastMs",qint64(s.last_ms())}
        });
    }
    return rows;
}
} // namespace qm
