#include "LoginStore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#  include <dpapi.h>
#elif defined(QM_HAVE_LIBSECRET)
#  include <libsecret/secret.h>
#endif

namespace qm {

namespace {
#ifdef Q_OS_WIN
QByteArray protect(QByteArray &bytes, const QString &profile, bool encrypt)
{
    DATA_BLOB input{DWORD(bytes.size()), reinterpret_cast<BYTE *>(bytes.data())};
    auto salt = profile.toUtf8();
    DATA_BLOB entropy{DWORD(salt.size()), reinterpret_cast<BYTE *>(salt.data())};
    DATA_BLOB output{};
    const BOOL ok = encrypt
        ? CryptProtectData(&input, L"QtMeet sign-in", &entropy, nullptr, nullptr,
                           CRYPTPROTECT_UI_FORBIDDEN, &output)
        : CryptUnprotectData(&input, nullptr, &entropy, nullptr, nullptr,
                             CRYPTPROTECT_UI_FORBIDDEN, &output);
    if (!ok) return {};
    QByteArray result(reinterpret_cast<const char *>(output.pbData), output.cbData);
    SecureZeroMemory(output.pbData, output.cbData);
    LocalFree(output.pbData);
    return result;
}
#elif defined(QM_HAVE_LIBSECRET)
const SecretSchema loginSchema = {
    "org.qtmeet.Login", SECRET_SCHEMA_NONE,
    {{"profile", SECRET_SCHEMA_ATTRIBUTE_STRING}, {nullptr, SECRET_SCHEMA_ATTRIBUTE_STRING}}
};
#endif
} // namespace

bool LoginRecord::valid() const
{
    return !host.isEmpty() && port >= 1 && port <= 65535 && !username.isEmpty()
        && !password.isEmpty() && certificate.size() == 32;
}

void LoginStore::setProfile(const QString &configPath)
{
    auto path = QFileInfo(configPath).absoluteFilePath();
#ifdef Q_OS_WIN
    path = path.toCaseFolded();
#endif
    m_profile = QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex());
}

QString LoginStore::fileName() const
{
    const auto base = qEnvironmentVariable("QTMEET_DATA_DIR",
        QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation));
    return base + "/sign-in/" + m_profile + ".dat";
}

bool LoginStore::available() const
{
#if defined(Q_OS_WIN) || defined(QM_HAVE_LIBSECRET)
    return !m_profile.isEmpty();
#else
    return false;
#endif
}

bool LoginStore::load(LoginRecord &record) const
{
    record = {};
    if (!available()) return true;
    QByteArray bytes;
#ifdef Q_OS_WIN
    QFile file(fileName());
    if (!file.exists()) return true;
    if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024) return false;
    auto blob = file.readAll();
    bytes = protect(blob, m_profile, false);
#elif defined(QM_HAVE_LIBSECRET)
    GError *error = nullptr;
    auto *secret = secret_password_lookup_sync(&loginSchema, nullptr, &error,
                                               "profile", m_profile.toUtf8().constData(), nullptr);
    if (error) { g_error_free(error); return false; }
    if (!secret) return true;
    bytes = QByteArray(secret);
    secret_password_free(secret);
#endif
    const auto data = QJsonDocument::fromJson(bytes).object();
    bytes.fill(0);
    record = {data["host"].toString(), data["port"].toInt(), data["username"].toString(),
              data["password"].toString(), QByteArray::fromHex(data["certificate"].toString().toLatin1()),
              data["automatic"].toBool()};
    if (record.valid()) return true;
    record = {};
    return false;
}

bool LoginStore::save(const LoginRecord &record) const
{
    if (!available() || !record.valid()) return false;
    const QJsonObject data{{"host",record.host}, {"port",record.port}, {"username",record.username},
                           {"password",record.password}, {"automatic",record.automatic},
                           {"certificate",QString::fromLatin1(record.certificate.toHex())}};
    auto bytes = QJsonDocument(data).toJson(QJsonDocument::Compact);
#ifdef Q_OS_WIN
    const auto encrypted = protect(bytes, m_profile, true);
    bytes.fill(0);
    if (encrypted.isEmpty() || !QDir().mkpath(QFileInfo(fileName()).absolutePath())) return false;
    QSaveFile file(fileName());
    return file.open(QIODevice::WriteOnly) && file.write(encrypted) == encrypted.size() && file.commit();
#elif defined(QM_HAVE_LIBSECRET)
    const bool saved = secret_password_store_sync(&loginSchema, SECRET_COLLECTION_DEFAULT,
        "QtMeet sign-in", bytes.constData(), nullptr, nullptr, "profile", m_profile.toUtf8().constData(), nullptr);
    bytes.fill(0);
    return saved;
#else
    return false;
#endif
}

bool LoginStore::remove() const
{
    if (!available()) return true;
#ifdef Q_OS_WIN
    return !QFile::exists(fileName()) || QFile::remove(fileName());
#elif defined(QM_HAVE_LIBSECRET)
    GError *error = nullptr;
    secret_password_clear_sync(&loginSchema, nullptr, &error, "profile", m_profile.toUtf8().constData(), nullptr);
    if (error) { g_error_free(error); return false; }
#endif
    return true;
}

} // namespace qm
