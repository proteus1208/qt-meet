#pragma once

#include <QString>
#include <QByteArray>

namespace qm {

struct LoginRecord
{
    QString host;
    int port = 0;
    QString username;
    QString password;
    QByteArray certificate;
    bool automatic = false;
    bool valid() const;
};

// One remembered login per client configuration. Never put secrets in client.ini.
class LoginStore
{
public:
    void setProfile(const QString &configPath);
    bool available() const;
    bool load(LoginRecord &record) const;
    bool save(const LoginRecord &record) const;
    bool remove() const;

private:
    QString m_profile;
    QString fileName() const;
};

} // namespace qm
