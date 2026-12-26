#include "MessagingBridge.hpp"
#include "core/SqliteTransaction.hpp"
#include "media/MediaStorage.hpp"
#include "models.h"
#include "modeler/TModeler.h"

#include <QDateTime>
#include <QCoreApplication>
#include <QTimer>
#include <QLockFile>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QUrl>
#include <QVariantMap>
#include <QDebug>

#include <algorithm>
#include <any>
#include <chrono>
#include <string>
#include <QHash>
#include <QSet>
#include <QUuid>

namespace {

QString textValue(const BaseField &field)
{
    const std::any value = field.getValue();

    if (!value.has_value())
        return {};

    if (const auto *v = std::any_cast<std::string>(&value))
        return QString::fromStdString(*v);

    if (const auto *v = std::any_cast<QString>(&value))
        return *v;

    return {};
}

int intValue(const BaseField &field)
{
    try {
        const std::any value = field.getValue();

        if (!value.has_value())
            return 0;

        if (const auto *v = std::any_cast<int>(&value))
            return *v;

        if (const auto *v = std::any_cast<long>(&value))
            return static_cast<int>(*v);

        if (const auto *v = std::any_cast<long long>(&value))
            return static_cast<int>(*v);

        return 0;
    } catch (const std::bad_any_cast &) {
        return 0;
    }
}

bool boolValue(const BaseField &field)
{
    const std::any value = field.getValue();

    if (!value.has_value())
        return false;

    if (const auto *v = std::any_cast<bool>(&value))
        return *v;

    if (const auto *v = std::any_cast<int>(&value))
        return *v != 0;

    return false;
}

int relationId(const BaseField &field)
{
    return intValue(field);
}

std::chrono::system_clock::time_point nowTime()
{
    return std::chrono::system_clock::now();
}

std::chrono::system_clock::time_point timeFromMilliseconds(qint64 ms)
{
    return std::chrono::system_clock::time_point(
        std::chrono::milliseconds(ms));
}

qint64 timeToMilliseconds(const BaseField &field)
{
    const QString value = textValue(field);

    if (value.isEmpty())
        return QDateTime::currentMSecsSinceEpoch();

    QDateTime date = QDateTime::fromString(value, Qt::ISODateWithMs);

    if (!date.isValid())
        date = QDateTime::fromString(value, Qt::ISODate);

    if (date.isValid())
        return date.toMSecsSinceEpoch();

    bool ok = false;
    const qint64 numeric = value.toLongLong(&ok);

    return ok ? numeric : QDateTime::currentMSecsSinceEpoch();
}

// Horodatage strict : 0 si absent ou illisible, afin de ne jamais inventer
// une date de lecture ou de publication.
qint64 strictTimestamp(const BaseField &field)
{
    const QString value = textValue(field);
    if (value.isEmpty())
        return 0;

    QDateTime date = QDateTime::fromString(value, Qt::ISODateWithMs);
    if (!date.isValid())
        date = QDateTime::fromString(value, Qt::ISODate);
    if (date.isValid())
        return date.toMSecsSinceEpoch();

    bool ok = false;
    const qint64 numeric = value.toLongLong(&ok);
    return ok ? numeric : 0;
}

int userIdFromProfile(const Profile &profile)
{
    return relationId(profile.user);
}

struct UserSummary {
    QString displayName;
    QString avatar;
};

QString resolveMediaAvatar(int mediaId, const QString &fallback)
{
    if (mediaId > 0) {
        try {
            auto media = Media::tms.getByKey(mediaId);
            if (!media.isNull()) {
                const QString stored = textValue(media.storagePath);
                const QString local =
                    Ngoma::MediaStorage::localPathOf(stored);
                const QFileInfo info(local);
                if (!stored.isEmpty() && !local.isEmpty() &&
                    info.exists() && info.isFile() && info.isReadable())
                    return stored;
            }
        } catch (...) {
        }
    }
    return fallback;
}

QHash<int, UserSummary> loadUserSummaries()
{
    QHash<int, UserSummary> summaries;

    auto users = User::tms.all();
    for (size_t i = 0; i < users.size(); ++i) {
        const auto &user = users.get(i);
        const int id = user.key().get();
        if (id <= 0)
            continue;
        UserSummary s;
        const QString name = textValue(user.name);
        s.displayName = name.isEmpty() ? QStringLiteral("Utilisateur %1").arg(id) : name;
        summaries.insert(id, s);
    }

    auto profiles = Profile::tms.all();
    for (size_t i = 0; i < profiles.size(); ++i) {
        const auto &profile = profiles.get(i);
        const int userId = relationId(profile.user);
        if (userId <= 0)
            continue;
        UserSummary s = summaries.value(userId);
        const QString display = textValue(profile.displayName);
        if (!display.isEmpty())
            s.displayName = display;
        s.avatar = resolveMediaAvatar(relationId(profile.avatarMedia), textValue(profile.avatar));
        summaries.insert(userId, s);
    }

    return summaries;
}

QString displayNameForUser(int userId)
{
    const auto summaries = loadUserSummaries();
    if (summaries.contains(userId) && !summaries.value(userId).displayName.isEmpty())
        return summaries.value(userId).displayName;

    return QStringLiteral("Utilisateur %1").arg(userId);
}

void rollbackConversation(int conversationId)
{
    if (conversationId <= 0)
        return;

    try {
        auto members = ConversationMember::tms.all();
        for (size_t i = 0; i < members.size(); ++i) {
            auto member = members.get(i);
            if (relationId(member.conversation) == conversationId)
                member.del();
        }
        auto conversation = Conversation::tms.getByKey(conversationId);
        if (conversation.key().get() > 0)
            conversation.del();
    } catch (...) {
    }
}

bool isDirectType(const QString &type)
{
    return type.isEmpty() || type == QStringLiteral("direct");
}

bool userExists(int id)
{
    if (id <= 0)
        return false;

    try {
        auto user = User::tms.getByKey(id);
        return user.key().get() == id && boolValue(user.active);
    } catch (...) {
        return false;
    }
}

// Lien Message -> Media sans modification du schéma SQLite v7 :
// le texte persisté porte un jeton stable en tête, le reste est la légende.
const QString ATTACHMENT_PREFIX = QStringLiteral("[[ngoma:attachment:");
const QString ATTACHMENT_SUFFIX = QStringLiteral("]]");

QString attachmentToken(int mediaId)
{
    return ATTACHMENT_PREFIX + QString::number(mediaId) + ATTACHMENT_SUFFIX;
}

struct ParsedMessageText {
    int mediaId = 0;
    QString caption;
};

ParsedMessageText parseMessageText(const QString &raw)
{
    if (!raw.startsWith(ATTACHMENT_PREFIX))
        return {0, raw};

    const int end = raw.indexOf(ATTACHMENT_SUFFIX, ATTACHMENT_PREFIX.size());
    if (end < 0)
        return {0, raw};

    bool ok = false;
    const int mediaId = raw.mid(ATTACHMENT_PREFIX.size(),
                                end - ATTACHMENT_PREFIX.size()).toInt(&ok);
    if (!ok || mediaId <= 0)
        return {0, raw};

    return {mediaId, raw.mid(end + ATTACHMENT_SUFFIX.size()).trimmed()};
}

QString composeMessageText(int mediaId, const QString &caption)
{
    const QString cleanCaption = caption.trimmed();
    return attachmentToken(mediaId) +
           (cleanCaption.isEmpty() ? QString() : QStringLiteral(" ") + cleanCaption);
}

QVariantMap serializeAttachment(int mediaId, int expectedOwnerId)
{
    QVariantMap attachment;
    if (mediaId <= 0)
        return attachment;

    try {
        auto media = Media::tms.getByKey(mediaId);
        if (media.key().get() != mediaId ||
            relationId(media.owner) != expectedOwnerId)
            return attachment;

        const QString storagePath = Ngoma::MediaStorage::localPathOf(
            textValue(media.storagePath));
        const QFileInfo fileInfo(storagePath);
        const bool exists = !storagePath.isEmpty() &&
                            fileInfo.exists() && fileInfo.isFile() &&
                            fileInfo.isReadable();

        attachment["id"] = mediaId;
        attachment["fileName"] = textValue(media.fileName);
        attachment["storagePath"] = textValue(media.storagePath);
        attachment["mimeType"] = textValue(media.mimeType);
        attachment["mediaType"] = textValue(media.mediaType);
        attachment["sizeBytes"] = intValue(media.sizeBytes);
        attachment["exists"] = exists;
    } catch (...) {
        return {};
    }

    return attachment;
}

using ngoma::SqliteTransaction;

} // namespace


MessagingBridge::MessagingBridge(QObject *parent,
                                   const QString &databasePath)
    : QObject(parent)
{
    startDatabaseWatcher(databasePath);

    // Les opérations locales émettent déjà ces signaux après leurs écritures.
    // On synchronise alors la version pour éviter un rafraîchissement doublon.
    connect(this, &MessagingBridge::messagesChanged,
            this, &MessagingBridge::synchronizeDatabaseVersion);
    connect(this, &MessagingBridge::conversationsChanged,
            this, &MessagingBridge::synchronizeDatabaseVersion);

    m_presenceDirectory =
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        + QStringLiteral("/presence");

    m_presenceTimer = new QTimer(this);
    m_presenceTimer->setInterval(1000);
    connect(m_presenceTimer, &QTimer::timeout,
            this, &MessagingBridge::checkPresenceChanges);
    m_presenceTimer->start();
}

MessagingBridge::~MessagingBridge()
{
    if (m_watchTimer)
        m_watchTimer->stop();

    if (m_presenceTimer)
        m_presenceTimer->stop();

    delete m_presenceLock;
    m_presenceLock = nullptr;

    if (!m_watchConnectionName.isEmpty()) {
        if (m_watchDatabase.isValid() && m_watchDatabase.isOpen())
            m_watchDatabase.close();

        m_watchDatabase = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_watchConnectionName);
    }
}

void MessagingBridge::startDatabaseWatcher(const QString &databasePath)
{
    QString path = databasePath.trimmed();

    if (path.isEmpty()) {
        const QString directory =
            QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
            + QStringLiteral("/db");

        path = QDir(directory).filePath(
            QStringLiteral("ngoma-%1.db").arg(NGOMA_DB_VERSION));
    }

    if (!QFileInfo::exists(path)) {
        qWarning().noquote()
            << "[NGoma] Surveillance SQLite ignorée : base introuvable :" << path;
        return;
    }

    m_watchConnectionName =
        QStringLiteral("ngoma-watch-%1")
            .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));

    m_watchDatabase =
        QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                  m_watchConnectionName);
    m_watchDatabase.setDatabaseName(path);
    m_watchDatabase.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));

    if (!m_watchDatabase.open()) {
        qWarning().noquote()
            << "[NGoma] Impossible d'ouvrir la surveillance SQLite :"
            << m_watchDatabase.lastError().text();

        m_watchDatabase = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_watchConnectionName);
        m_watchConnectionName.clear();
        return;
    }

    if (!readDatabaseVersion(&m_lastDataVersion)) {
        qWarning() << "[NGoma] Impossible de lire PRAGMA data_version.";
        m_watchDatabase.close();
        m_watchDatabase = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_watchConnectionName);
        m_watchConnectionName.clear();
        return;
    }

    m_watchTimer = new QTimer(this);
    m_watchTimer->setInterval(400);

    connect(m_watchTimer, &QTimer::timeout,
            this, &MessagingBridge::checkDatabaseChanges);

    m_watchTimer->start();

    qInfo().noquote()
        << "[NGoma] Surveillance inter-instance activée (400 ms).";
}

bool MessagingBridge::readDatabaseVersion(qint64 *version)
{
    if (!version || !m_watchDatabase.isOpen())
        return false;

    QSqlQuery query(m_watchDatabase);
    if (!query.exec(QStringLiteral("PRAGMA data_version")) ||
        !query.next()) {
        return false;
    }

    *version = query.value(0).toLongLong();
    return true;
}

void MessagingBridge::synchronizeDatabaseVersion()
{
    qint64 version = -1;
    if (readDatabaseVersion(&version))
        m_lastDataVersion = version;
}

void MessagingBridge::checkDatabaseChanges()
{
    qint64 currentVersion = -1;
    if (!readDatabaseVersion(&currentVersion))
        return;

    if (m_lastDataVersion < 0) {
        m_lastDataVersion = currentVersion;
        return;
    }

    if (currentVersion == m_lastDataVersion)
        return;

    m_lastDataVersion = currentVersion;

    if (m_currentUserId <= 0)
        return;

    emit conversationsChanged();
    emit messagesChanged();
}

int MessagingBridge::currentUserId() const
{
    return m_currentUserId;
}

QString MessagingBridge::lastError() const
{
    return m_lastError;
}

void MessagingBridge::setError(const QString &message)
{
    if (m_lastError == message)
        return;

    m_lastError = message;
    emit lastErrorChanged();
}

void MessagingBridge::clearError()
{
    setError({});
}

void MessagingBridge::setCurrentUserId(int userId)
{
    if (userId < 0)
        userId = 0;

    if (userId > 0 && !userExists(userId)) {
        setError(QStringLiteral("Utilisateur invalide ou désactivé."));
        userId = 0;
    }

    if (m_currentUserId == userId)
        return;

    m_currentUserId = userId;
    clearError();

    updatePresenceSession();

    emit currentUserChanged();
}

void MessagingBridge::updatePresenceSession()
{
    delete m_presenceLock;
    m_presenceLock = nullptr;
    m_lastOnlineUsers.clear();

    if (m_currentUserId <= 0)
        return;

    QDir directory(m_presenceDirectory);
    if (!directory.exists() && !directory.mkpath(QStringLiteral("."))) {
        qWarning() << "[NGoma] Impossible de créer le dossier de présence.";
        return;
    }

    const QString lockPath = directory.filePath(
        QStringLiteral("user-%1-%2.lock")
            .arg(m_currentUserId)
            .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));

    m_presenceLock = new QLockFile(lockPath);

    if (!m_presenceLock->tryLock(0)) {
        qWarning() << "[NGoma] Impossible d'activer la présence :"
                   << m_presenceLock->error();
        delete m_presenceLock;
        m_presenceLock = nullptr;
        return;
    }

    m_lastOnlineUsers = onlinePeerUsers();
}

bool MessagingBridge::isUserOnline(int userId) const
{
    if (userId <= 0)
        return false;

    const QDir directory(m_presenceDirectory);
    const QString pattern = QStringLiteral("user-%1-*.lock").arg(userId);
    const QStringList files = directory.entryList(
        QStringList{pattern}, QDir::Files);

    for (const QString &file : files) {
        QLockFile candidate(directory.filePath(file));

        if (!candidate.tryLock(0)) {
            if (candidate.error() == QLockFile::LockFailedError)
                return true;

            continue;
        }

        // Le verrou était abandonné : le fichier est obsolète.
        candidate.unlock();
        QFile::remove(directory.filePath(file));
    }

    return false;
}

QSet<int> MessagingBridge::onlinePeerUsers() const
{
    QSet<int> peers;

    if (m_currentUserId <= 0)
        return peers;

    QSet<int> directConversations;
    auto conversations = Conversation::tms.all();

    for (size_t i = 0; i < conversations.size(); ++i) {
        const auto &conversation = conversations.get(i);
        const QString type = textValue(conversation.type);

        if (type == QStringLiteral("direct"))
            directConversations.insert(conversation.key().get());
    }

    QSet<int> peerCandidates;
    auto members = ConversationMember::tms.all();

    for (size_t i = 0; i < members.size(); ++i) {
        const auto &member = members.get(i);
        const int conversationId = relationId(member.conversation);
        const int userId = relationId(member.user);

        if (!directConversations.contains(conversationId))
            continue;

        if (userId == m_currentUserId) {
            // Cette conversation appartient bien à l'utilisateur connecté.
            continue;
        }

        peerCandidates.insert(userId);
    }

    // Ne retenir que les utilisateurs partageant réellement une conversation
    // directe avec l'utilisateur courant.
    for (int peerId : peerCandidates) {
        bool sharesConversation = false;

        for (size_t i = 0; i < members.size(); ++i) {
            const auto &member = members.get(i);

            if (relationId(member.user) == m_currentUserId &&
                directConversations.contains(
                    relationId(member.conversation))) {
                const int conversationId = relationId(member.conversation);

                for (size_t j = 0; j < members.size(); ++j) {
                    const auto &other = members.get(j);

                    if (relationId(other.conversation) == conversationId &&
                        relationId(other.user) == peerId) {
                        sharesConversation = true;
                        break;
                    }
                }
            }

            if (sharesConversation)
                break;
        }

        if (sharesConversation && isUserOnline(peerId))
            peers.insert(peerId);
    }

    return peers;
}

void MessagingBridge::checkPresenceChanges()
{
    if (m_currentUserId <= 0 || !m_presenceLock)
        return;

    const QSet<int> currentOnlineUsers = onlinePeerUsers();

    if (currentOnlineUsers != m_lastOnlineUsers) {
        m_lastOnlineUsers = currentOnlineUsers;
        emit messagesChanged();
    }
}

bool MessagingBridge::requireAuthenticatedUser()
{
    if (m_currentUserId <= 0 || !userExists(m_currentUserId)) {
        setError(QStringLiteral("Vous devez être connecté pour utiliser la messagerie."));
        return false;
    }

    return true;
}

int MessagingBridge::findMember(int conversationId, int userId)
{
    auto members = ConversationMember::tms.all();

    for (size_t i = 0; i < members.size(); ++i) {
        const auto &member = members.get(i);

        if (relationId(member.conversation) == conversationId &&
            relationId(member.user) == userId) {
            return member.key().get();
        }
    }

    return 0;
}

bool MessagingBridge::isConversationMember(int conversationId)
{
    return findMember(conversationId, m_currentUserId) > 0;
}

bool MessagingBridge::ensureMember(int conversationId, int userId)
{
    if (findMember(conversationId, userId) > 0)
        return true;

    try {
        auto conversation = Conversation::tms.getByKey(conversationId);
        auto user = User::tms.getByKey(userId);

        if (conversation.key().get() <= 0 || user.key().get() <= 0)
            return false;

        ConversationMember member;
        member.conversation = conversation;
        member.user = user;
        member.joinedAt = nowTime();
        member.lastReadAt = nowTime();
        member.unread = 0;
        member.pinned = false;
        member.muted = false;
        member.archived = false;
        member.role = std::string("member");

        return member.create() > 0;
    } catch (const std::exception &e) {
        setError(QString::fromUtf8(e.what()));
        return false;
    } catch (...) {
        setError(QStringLiteral("Impossible d'ajouter le membre à la conversation."));
        return false;
    }
}


// ============================================================
// CONVERSATIONS
// ============================================================

QVariantList MessagingBridge::loadConversations()
{
    QVariantList result;

    if (!requireAuthenticatedUser())
        return result;

    const auto summaries = loadUserSummaries();
    auto allMembers = ConversationMember::tms.all();

    QSet<int> seenConversations;
    QHash<int, QList<int>> membersByConv;
    for (size_t i = 0; i < allMembers.size(); ++i) {
        const auto &m = allMembers.get(i);
        const int cid = relationId(m.conversation);
        const int uid = relationId(m.user);
        if (cid > 0 && uid > 0)
            membersByConv[cid].append(uid);
    }

    for (size_t i = 0; i < allMembers.size(); ++i) {
        const auto &member = allMembers.get(i);

        if (relationId(member.user) != m_currentUserId)
            continue;

        const int conversationId = relationId(member.conversation);

        if (conversationId <= 0 || seenConversations.contains(conversationId))
            continue;

        seenConversations.insert(conversationId);

        try {
            auto conversation = Conversation::tms.getByKey(conversationId);

            if (conversation.key().get() <= 0)
                continue;

            QString conversationType = textValue(conversation.type);
            if (conversationType.isEmpty())
                conversationType = QStringLiteral("direct");

            const QList<int> participants = membersByConv.value(conversationId);
            int peerUserId = 0;
            QString peerAvatar;
            QString title = textValue(conversation.title);

            if (conversationType == QStringLiteral("direct")) {
                for (int uid : participants) {
                    if (uid != m_currentUserId) {
                        peerUserId = uid;
                        break;
                    }
                }
                if (peerUserId > 0 && summaries.contains(peerUserId)) {
                    const UserSummary peer = summaries.value(peerUserId);
                    if (!peer.displayName.isEmpty())
                        title = peer.displayName;
                    peerAvatar = peer.avatar;
                }
            }

            QVariantMap item;
            item["id"] = conversationId;
            item["title"] = title;
            item["peerUserId"] = peerUserId;
            item["peerAvatar"] = peerAvatar;
            item["memberCount"] = participants.size();
            item["createdBy"] = relationId(conversation.createdBy);
            item["updatedAt"] = timeToMilliseconds(conversation.updatedAt);
            item["lastReadAt"] = strictTimestamp(member.lastReadAt);
            item["unread"] = intValue(member.unread);
            item["pinned"] = boolValue(member.pinned);
            item["muted"] = boolValue(member.muted);
            item["archived"] = boolValue(member.archived);
            item["type"] = conversationType;
            item["description"] = textValue(conversation.description);
            item["isPublic"] = boolValue(conversation.isPublic);
            item["onlyAdminsCanPost"] =
                boolValue(conversation.onlyAdminsCanPost);

            QString role = textValue(member.role);
            if (role.isEmpty())
                role = QStringLiteral("member");
            item["role"] = role;

            if (role == QStringLiteral("owner") ||
                role == QStringLiteral("admin")) {
                item["inviteCode"] = textValue(conversation.inviteCode);
            }

            result.append(item);
        } catch (...) {
            continue;
        }
    }

    std::sort(result.begin(), result.end(),
              [](const QVariant &a, const QVariant &b) {
                  const QVariantMap ma = a.toMap();
                  const QVariantMap mb = b.toMap();
                  const bool pa = ma.value("pinned").toBool();
                  const bool pb = mb.value("pinned").toBool();
                  if (pa != pb)
                      return pa;
                  return ma.value("updatedAt").toLongLong() >
                         mb.value("updatedAt").toLongLong();
              });

    return result;
}

int MessagingBridge::createDirectConversation(int targetUserId)
{
    if (!requireAuthenticatedUser())
        return 0;

    if (targetUserId <= 0) {
        setError(QStringLiteral("Destinataire invalide."));
        return 0;
    }

    if (targetUserId == m_currentUserId) {
        setError(QStringLiteral("Vous ne pouvez pas créer une conversation avec vous-même."));
        return 0;
    }

    if (!userExists(targetUserId)) {
        setError(QStringLiteral("Utilisateur introuvable ou désactivé."));
        return 0;
    }

    // Prévenir toute conversation directe en double entre les deux mêmes utilisateurs.
    auto members = ConversationMember::tms.all();
    QHash<int, QSet<int>> membersByConv;

    for (size_t i = 0; i < members.size(); ++i) {
        const auto &member = members.get(i);
        const int cid = relationId(member.conversation);
        const int uid = relationId(member.user);
        if (cid > 0 && uid > 0)
            membersByConv[cid].insert(uid);
    }

    for (auto it = membersByConv.cbegin(); it != membersByConv.cend(); ++it) {
        const QSet<int> &set = it.value();
        if (set.size() != 2 || !set.contains(m_currentUserId) || !set.contains(targetUserId))
            continue;

        try {
            auto conv = Conversation::tms.getByKey(it.key());
            if (conv.key().get() > 0 && isDirectType(textValue(conv.type))) {
                clearError();
                emit conversationsChanged();
                return it.key();
            }
        } catch (...) {
            continue;
        }
    }

    int conversationId = 0;

    try {
        auto creator = User::tms.getByKey(m_currentUserId);
        const QString title = displayNameForUser(targetUserId);

        Conversation conversation;
        conversation.title = title.toStdString();
        conversation.createdAt = nowTime();
        conversation.updatedAt = nowTime();
        conversation.type = std::string("direct");
        conversation.description = std::string{};
        conversation.createdBy = creator;
        conversation.inviteCode = std::string{};
        conversation.isPublic = false;
        conversation.onlyAdminsCanPost = false;

        if (conversation.create() <= 0) {
            setError(QStringLiteral("Impossible de créer la conversation."));
            return 0;
        }

        conversationId = conversation.key().get();

        if (conversationId <= 0 ||
            !ensureMember(conversationId, m_currentUserId) ||
            !ensureMember(conversationId, targetUserId)) {
            rollbackConversation(conversationId);
            setError(QStringLiteral("Impossible d'ajouter les participants à la conversation."));
            return 0;
        }

        clearError();
        emit conversationsChanged();
        return conversationId;
    } catch (const std::exception &e) {
        rollbackConversation(conversationId);
        setError(QString::fromUtf8(e.what()));
        return 0;
    } catch (...) {
        rollbackConversation(conversationId);
        setError(QStringLiteral("Erreur lors de la création de la conversation."));
        return 0;
    }
}

int MessagingBridge::createConversation(const QString &title)
{
    if (!requireAuthenticatedUser())
        return 0;

    const QString cleanTitle = title.trimmed();

    if (cleanTitle.isEmpty()) {
        setError(QStringLiteral("Le nom de la conversation est obligatoire."));
        return 0;
    }

    int targetUserId = 0;

    // Recherche d'un autre utilisateur correspondant au nom demandé.
    auto profiles = Profile::tms.all();

    for (size_t i = 0; i < profiles.size(); ++i) {
        const auto &profile = profiles.get(i);
        const int uid = userIdFromProfile(profile);

        if (uid == m_currentUserId || uid <= 0)
            continue;

        if (textValue(profile.displayName).compare(
                cleanTitle, Qt::CaseInsensitive) == 0 && userExists(uid)) {
            targetUserId = uid;
            break;
        }
    }

    if (targetUserId > 0)
        return createDirectConversation(targetUserId);

    setError(QStringLiteral("Aucun contact valide trouvé pour ce nom."));
    return 0;
}



// ============================================================
// GROUPES ET CANAUX
// ============================================================

int MessagingBridge::createGroup(
    const QString &name,
    const QString &description,
    const QVariantList &memberIds)
{
    if (!requireAuthenticatedUser())
        return 0;

    const QString cleanName = name.trimmed();
    if (cleanName.isEmpty()) {
        setError(QStringLiteral("Le nom du groupe est obligatoire."));
        return 0;
    }

    // Valider tous les identifiants avant de créer le groupe.
    QSet<int> selectedUsers;
    for (const QVariant &value : memberIds) {
        bool ok = false;
        const int id = value.toInt(&ok);

        if (!ok || id <= 0 || id == m_currentUserId)
            continue;

        if (!userExists(id)) {
            setError(QStringLiteral("Un participant est invalide ou désactivé."));
            return 0;
        }

        selectedUsers.insert(id);
    }

    QString txError;
    try {
        SqliteTransaction transaction(&txError);
        if (!transaction.isActive()) {
            setError(txError);
            return 0;
        }

        auto creator = User::tms.getByKey(m_currentUserId);

        Conversation conversation;
        conversation.title = cleanName.toStdString();
        conversation.description = description.trimmed().toStdString();
        conversation.type = std::string("group");
        conversation.createdBy = creator;
        conversation.createdAt = nowTime();
        conversation.updatedAt = nowTime();
        conversation.inviteCode =
            QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
        conversation.isPublic = false;
        conversation.onlyAdminsCanPost = false;

        if (conversation.create() <= 0) {
            transaction.rollback();
            setError(QStringLiteral("Impossible de créer le groupe."));
            return 0;
        }

        const int id = conversation.key().get();

        if (id <= 0 || !ensureMember(id, m_currentUserId)) {
            transaction.rollback();
            setError(QStringLiteral("Impossible d'ajouter le propriétaire au groupe."));
            return 0;
        }

        const int ownerMemberId = findMember(id, m_currentUserId);
        if (ownerMemberId <= 0) {
            transaction.rollback();
            setError(QStringLiteral("Impossible d'initialiser le propriétaire."));
            return 0;
        }

        auto owner = ConversationMember::tms.getByKey(ownerMemberId);
        owner.role = std::string("owner");
        if (owner.update() <= 0) {
            transaction.rollback();
            setError(QStringLiteral("Impossible d'initialiser le rôle du propriétaire."));
            return 0;
        }

        for (int userId : selectedUsers) {
            if (!ensureMember(id, userId)) {
                transaction.rollback();
                setError(QStringLiteral("Un participant n'a pas pu être ajouté."));
                return 0;
            }
        }

        if (!transaction.commit()) {
            setError(txError);
            return 0;
        }

        clearError();
        emit conversationsChanged();
        return id;
    } catch (const std::exception &e) {
        setError(QString::fromUtf8(e.what()));
        return 0;
    } catch (...) {
        setError(txError.isEmpty()
                     ? QStringLiteral("Erreur pendant la création du groupe.")
                     : txError);
        return 0;
    }
}

int MessagingBridge::createChannel(
    const QString &name,
    const QString &description,
    bool isPublic)
{
    if (!requireAuthenticatedUser())
        return 0;

    const QString cleanName = name.trimmed();
    if (cleanName.isEmpty()) {
        setError(QStringLiteral("Le nom du canal est obligatoire."));
        return 0;
    }

    QString txError;
    try {
        SqliteTransaction transaction(&txError);
        if (!transaction.isActive()) {
            setError(txError);
            return 0;
        }

        auto creator = User::tms.getByKey(m_currentUserId);

        Conversation channel;
        channel.title = cleanName.toStdString();
        channel.description = description.trimmed().toStdString();
        channel.type = std::string("channel");
        channel.createdBy = creator;
        channel.createdAt = nowTime();
        channel.updatedAt = nowTime();
        channel.inviteCode =
            QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
        channel.isPublic = isPublic;
        channel.onlyAdminsCanPost = true;

        if (channel.create() <= 0) {
            transaction.rollback();
            setError(QStringLiteral("Impossible de créer le canal."));
            return 0;
        }

        const int id = channel.key().get();

        if (id <= 0 || !ensureMember(id, m_currentUserId)) {
            transaction.rollback();
            setError(QStringLiteral("Impossible d'ajouter le propriétaire au canal."));
            return 0;
        }

        const int memberId = findMember(id, m_currentUserId);
        if (memberId <= 0) {
            transaction.rollback();
            setError(QStringLiteral("Impossible d'initialiser le propriétaire."));
            return 0;
        }

        auto owner = ConversationMember::tms.getByKey(memberId);
        owner.role = std::string("owner");
        if (owner.update() <= 0) {
            transaction.rollback();
            setError(QStringLiteral("Impossible d'initialiser le rôle du propriétaire."));
            return 0;
        }

        if (!transaction.commit()) {
            setError(txError);
            return 0;
        }

        clearError();
        emit conversationsChanged();
        return id;
    } catch (const std::exception &e) {
        setError(QString::fromUtf8(e.what()));
        return 0;
    } catch (...) {
        setError(txError.isEmpty()
                     ? QStringLiteral("Erreur pendant la création du canal.")
                     : txError);
        return 0;
    }
}

QVariantList MessagingBridge::groupMembers(int conversationId)
{
    QVariantList result;

    if (!requireAuthenticatedUser())
        return result;

    if (!isConversationMember(conversationId)) {
        setError(QStringLiteral("Conversation inaccessible."));
        return result;
    }

    try {
        auto conversation = Conversation::tms.getByKey(conversationId);
        const QString type = textValue(conversation.type);

        if (type != QStringLiteral("group") &&
            type != QStringLiteral("channel")) {
            setError(QStringLiteral("Cette conversation n'est pas un groupe ou un canal."));
            return result;
        }

        auto members = ConversationMember::tms.all();
        const auto summaries = loadUserSummaries();

        for (size_t i = 0; i < members.size(); ++i) {
            const auto &member = members.get(i);

            if (relationId(member.conversation) != conversationId)
                continue;

            const int userId = relationId(member.user);
            const UserSummary summary = summaries.value(userId);
            QVariantMap item;
            item["id"] = userId;
            item["name"] = summary.displayName.isEmpty()
                ? QStringLiteral("Utilisateur %1").arg(userId)
                : summary.displayName;
            item["avatar"] = summary.avatar;

            QString role = textValue(member.role);
            item["role"] = role.isEmpty()
                ? QStringLiteral("member") : role;

            result.append(item);
        }

        clearError();
    } catch (...) {
        setError(QStringLiteral("Impossible de charger les membres."));
    }

    return result;
}

bool MessagingBridge::addConversationMember(
    int conversationId, int userId)
{
    if (!requireAuthenticatedUser())
        return false;

    if (!userExists(userId)) {
        setError(QStringLiteral("Utilisateur invalide ou désactivé."));
        return false;
    }

    try {
        auto conversation = Conversation::tms.getByKey(conversationId);
        const QString type = textValue(conversation.type);

        if (type != QStringLiteral("group") &&
            type != QStringLiteral("channel")) {
            setError(QStringLiteral("Cette opération est réservée aux groupes et canaux."));
            return false;
        }

        const int currentMemberId = findMember(conversationId, m_currentUserId);
        if (currentMemberId <= 0) {
            setError(QStringLiteral("Vous ne faites pas partie de cette conversation."));
            return false;
        }

        auto currentMember =
            ConversationMember::tms.getByKey(currentMemberId);
        const QString role = textValue(currentMember.role);

        if (role != QStringLiteral("owner") &&
            role != QStringLiteral("admin")) {
            setError(QStringLiteral("Seuls les administrateurs peuvent ajouter des membres."));
            return false;
        }

        if (!ensureMember(conversationId, userId)) {
            setError(QStringLiteral("Impossible d'ajouter ce membre."));
            return false;
        }

        clearError();
        emit conversationsChanged();
        return true;
    } catch (...) {
        setError(QStringLiteral("Erreur lors de l'ajout du membre."));
        return false;
    }
}

bool MessagingBridge::removeConversationMember(
    int conversationId, int userId)
{
    if (!requireAuthenticatedUser())
        return false;

    if (userId == m_currentUserId) {
        setError(QStringLiteral("Utilisez l'action quitter pour sortir de la conversation."));
        return false;
    }

    try {
        auto conversation = Conversation::tms.getByKey(conversationId);
        const QString type = textValue(conversation.type);

        if (type != QStringLiteral("group") &&
            type != QStringLiteral("channel")) {
            setError(QStringLiteral("Cette opération est réservée aux groupes et canaux."));
            return false;
        }

        const int currentId = findMember(conversationId, m_currentUserId);
        const int targetId = findMember(conversationId, userId);

        if (currentId <= 0 || targetId <= 0) {
            setError(QStringLiteral("Membre introuvable."));
            return false;
        }

        auto current = ConversationMember::tms.getByKey(currentId);
        auto target = ConversationMember::tms.getByKey(targetId);

        const QString currentRole = textValue(current.role);
        const QString targetRole = textValue(target.role);

        if (currentRole != QStringLiteral("owner") &&
            currentRole != QStringLiteral("admin")) {
            setError(QStringLiteral("Action réservée aux administrateurs."));
            return false;
        }

        if (targetRole == QStringLiteral("owner")) {
            setError(QStringLiteral("Le propriétaire ne peut pas être retiré."));
            return false;
        }

        if (targetRole == QStringLiteral("admin") &&
            currentRole != QStringLiteral("owner")) {
            setError(QStringLiteral("Seul le propriétaire peut retirer un administrateur."));
            return false;
        }

        if (target.del() <= 0) {
            setError(QStringLiteral("Impossible de retirer ce membre."));
            return false;
        }
        clearError();
        emit conversationsChanged();
        return true;
    } catch (...) {
        setError(QStringLiteral("Impossible de retirer ce membre."));
        return false;
    }
}

bool MessagingBridge::setMemberRole(
    int conversationId, int userId, const QString &role)
{
    if (!requireAuthenticatedUser())
        return false;

    if (role != QStringLiteral("admin") &&
        role != QStringLiteral("member")) {
        setError(QStringLiteral("Rôle demandé invalide."));
        return false;
    }

    try {
        const int currentId = findMember(conversationId, m_currentUserId);
        const int targetId = findMember(conversationId, userId);

        if (currentId <= 0 || targetId <= 0) {
            setError(QStringLiteral("Membre introuvable."));
            return false;
        }

        auto current = ConversationMember::tms.getByKey(currentId);
        auto target = ConversationMember::tms.getByKey(targetId);

        if (textValue(current.role) != QStringLiteral("owner")) {
            setError(QStringLiteral("Seul le propriétaire peut modifier les rôles."));
            return false;
        }

        if (textValue(target.role) == QStringLiteral("owner")) {
            setError(QStringLiteral("Le rôle du propriétaire ne peut pas être modifié ici."));
            return false;
        }

        target.role = role.toStdString();
        if (target.update() <= 0) {
            setError(QStringLiteral("Impossible de modifier le rôle."));
            return false;
        }

        clearError();
        emit conversationsChanged();
        return true;
    } catch (...) {
        setError(QStringLiteral("Impossible de modifier le rôle."));
        return false;
    }
}

bool MessagingBridge::transferOwnership(int conversationId, int newOwnerId)
{
    if (!requireAuthenticatedUser())
        return false;

    if (newOwnerId <= 0 || newOwnerId == m_currentUserId) {
        setError(QStringLiteral("Nouveau propriétaire invalide."));
        return false;
    }

    if (!userExists(newOwnerId)) {
        setError(QStringLiteral("Utilisateur cible invalide ou désactivé."));
        return false;
    }

    try {
        auto conversation = Conversation::tms.getByKey(conversationId);
        const QString type = textValue(conversation.type);
        if (type != QStringLiteral("group") && type != QStringLiteral("channel")) {
            setError(QStringLiteral("Action réservée aux groupes et canaux."));
            return false;
        }

        const int currentId = findMember(conversationId, m_currentUserId);
        const int targetId = findMember(conversationId, newOwnerId);
        if (currentId <= 0 || targetId <= 0) {
            setError(QStringLiteral("Membre introuvable."));
            return false;
        }

        auto current = ConversationMember::tms.getByKey(currentId);
        auto target = ConversationMember::tms.getByKey(targetId);

        if (textValue(current.role) != QStringLiteral("owner")) {
            setError(QStringLiteral("Seul le propriétaire peut transférer la propriété."));
            return false;
        }

        target.role = std::string("owner");
        if (target.update() <= 0) {
            setError(QStringLiteral("Impossible de transférer la propriété."));
            return false;
        }

        current.role = std::string("admin");
        if (current.update() <= 0) {
            target.role = std::string("member");
            target.update();
            setError(QStringLiteral("Impossible de mettre à jour l'ancien propriétaire."));
            return false;
        }

        clearError();
        emit conversationsChanged();
        return true;
    } catch (...) {
        setError(QStringLiteral("Erreur lors du transfert de propriété."));
        return false;
    }
}

bool MessagingBridge::leaveConversation(int conversationId)
{
    if (!requireAuthenticatedUser())
        return false;

    try {
        auto conversation = Conversation::tms.getByKey(conversationId);
        const QString type = textValue(conversation.type);

        if (type != QStringLiteral("group") &&
            type != QStringLiteral("channel")) {
            setError(QStringLiteral("Cette action est réservée aux groupes et canaux."));
            return false;
        }

        const int memberId = findMember(conversationId, m_currentUserId);
        if (memberId <= 0) {
            setError(QStringLiteral("Vous ne faites pas partie de cette conversation."));
            return false;
        }

        auto member = ConversationMember::tms.getByKey(memberId);

        if (textValue(member.role) == QStringLiteral("owner")) {
            setError(QStringLiteral("Le propriétaire doit transférer son rôle avant de quitter."));
            return false;
        }

        if (member.del() <= 0) {
            setError(QStringLiteral("Impossible de quitter la conversation."));
            return false;
        }
        clearError();
        emit conversationsChanged();
        emit messagesChanged();
        return true;
    } catch (...) {
        setError(QStringLiteral("Impossible de quitter la conversation."));
        return false;
    }
}

bool MessagingBridge::removeConversationFromMyList(int conversationId)
{
    if (!requireAuthenticatedUser())
        return false;

    if (conversationId <= 0) {
        setError(QStringLiteral("Conversation invalide."));
        return false;
    }

    QString txError;
    try {
        auto conversation = Conversation::tms.getByKey(conversationId);
        if (conversation.key().get() <= 0) {
            setError(QStringLiteral("Conversation introuvable."));
            return false;
        }

        const QString type = textValue(conversation.type);
        if (!isDirectType(type))
            return leaveConversation(conversationId);

        const int memberId = findMember(conversationId, m_currentUserId);
        if (memberId <= 0) {
            setError(QStringLiteral("Vous ne faites pas partie de cette conversation."));
            return false;
        }

        SqliteTransaction transaction(&txError);
        if (!transaction.isActive()) {
            setError(txError);
            return false;
        }

        auto member = ConversationMember::tms.getByKey(memberId);
        if (member.del() <= 0) {
            transaction.rollback();
            setError(QStringLiteral("Impossible de retirer la conversation."));
            return false;
        }

        // Si aucun membre ne reste, nettoyer la conversation et ses messages.
        int remaining = 0;
        auto allMembers = ConversationMember::tms.all();
        for (size_t i = 0; i < allMembers.size(); ++i) {
            if (relationId(allMembers.get(i).conversation) == conversationId)
                ++remaining;
        }

        if (remaining == 0) {
            QSet<int> messageIds;
            auto messages = Message::tms.all();
            for (size_t i = 0; i < messages.size(); ++i) {
                if (relationId(messages.get(i).conversation) == conversationId)
                    messageIds.insert(messages.get(i).key().get());
            }
            auto reactions = Reaction::tms.all();
            for (size_t i = 0; i < reactions.size(); ++i) {
                auto reaction = reactions.get(i);
                if (messageIds.contains(relationId(reaction.message)) &&
                    reaction.del() <= 0) {
                    transaction.rollback();
                    setError(QStringLiteral("Impossible de supprimer les réactions de cette conversation."));
                    return false;
                }
            }
            for (size_t i = 0; i < messages.size(); ++i) {
                auto msg = messages.get(i);
                if (relationId(msg.conversation) == conversationId &&
                    msg.del() <= 0) {
                    transaction.rollback();
                    setError(QStringLiteral("Impossible de supprimer les messages de cette conversation."));
                    return false;
                }
            }
            if (conversation.del() <= 0) {
                transaction.rollback();
                setError(QStringLiteral("Impossible de supprimer la conversation."));
                return false;
            }
        }

        if (!transaction.commit()) {
            setError(txError);
            return false;
        }

        clearError();
        emit conversationsChanged();
        emit messagesChanged();
        return true;
    } catch (...) {
        setError(txError.isEmpty()
                     ? QStringLiteral("Impossible de retirer cette conversation.")
                     : txError);
        return false;
    }
}


bool MessagingBridge::deleteConversation(int conversationId)
{
    if (!requireAuthenticatedUser())
        return false;

    if (conversationId <= 0) {
        setError(QStringLiteral("Conversation invalide."));
        return false;
    }

    QString txError;
    try {
        auto conversation = Conversation::tms.getByKey(conversationId);

        if (conversation.key().get() <= 0) {
            setError(QStringLiteral("Conversation introuvable."));
            return false;
        }

        const QString type = textValue(conversation.type);

        if (type != QStringLiteral("group") &&
            type != QStringLiteral("channel")) {
            setError(QStringLiteral(
                "Seuls les groupes et les canaux peuvent être supprimés."));
            return false;
        }

        const int memberId = findMember(conversationId, m_currentUserId);

        if (memberId <= 0) {
            setError(QStringLiteral("Accès refusé."));
            return false;
        }

        auto member = ConversationMember::tms.getByKey(memberId);

        if (textValue(member.role) != QStringLiteral("owner")) {
            setError(QStringLiteral(
                "Seul le propriétaire peut supprimer cette conversation."));
            return false;
        }

        SqliteTransaction transaction(&txError);
        if (!transaction.isActive()) {
            setError(txError);
            return false;
        }

        QSet<int> messageIds;

        auto messages = Message::tms.all();

        for (size_t i = 0; i < messages.size(); ++i) {
            const auto &message = messages.get(i);

            if (relationId(message.conversation) == conversationId)
                messageIds.insert(message.key().get());
        }

        auto reactions = Reaction::tms.all();

        for (size_t i = 0; i < reactions.size(); ++i) {
            auto reaction = reactions.get(i);

            if (messageIds.contains(relationId(reaction.message)) &&
                reaction.del() <= 0) {
                transaction.rollback();
                setError(QStringLiteral("Impossible de supprimer les réactions de cette conversation."));
                return false;
            }
        }

        for (size_t i = 0; i < messages.size(); ++i) {
            auto message = messages.get(i);

            if (relationId(message.conversation) == conversationId &&
                message.del() <= 0) {
                transaction.rollback();
                setError(QStringLiteral("Impossible de supprimer les messages de cette conversation."));
                return false;
            }
        }

        auto members = ConversationMember::tms.all();

        for (size_t i = 0; i < members.size(); ++i) {
            auto conversationMember = members.get(i);

            if (relationId(conversationMember.conversation) == conversationId &&
                conversationMember.del() <= 0) {
                transaction.rollback();
                setError(QStringLiteral("Impossible de supprimer les participants de cette conversation."));
                return false;
            }
        }

        if (conversation.del() <= 0) {
            transaction.rollback();
            setError(QStringLiteral("Impossible de supprimer la conversation."));
            return false;
        }

        if (!transaction.commit()) {
            setError(txError);
            return false;
        }

        clearError();
        emit conversationsChanged();
        emit messagesChanged();
        return true;

    } catch (const std::exception &e) {
        setError(txError.isEmpty()
                     ? QString::fromUtf8(e.what())
                     : txError + QStringLiteral(" (") +
                           QString::fromUtf8(e.what()) + QStringLiteral(")"));
        return false;
    } catch (...) {
        setError(txError.isEmpty()
                     ? QStringLiteral("Erreur lors de la suppression de la conversation.")
                     : txError);
        return false;
    }
}

int MessagingBridge::joinByInvite(const QString &inviteCode)
{
    if (!requireAuthenticatedUser())
        return 0;

    const QString code = inviteCode.trimmed();
    if (code.isEmpty()) {
        setError(QStringLiteral("Code d'invitation vide."));
        return 0;
    }

    try {
        auto conversations = Conversation::tms.all();

        for (size_t i = 0; i < conversations.size(); ++i) {
            const auto &conversation = conversations.get(i);

            if (textValue(conversation.inviteCode) != code)
                continue;

            const QString type = textValue(conversation.type);
            if (type != QStringLiteral("group") &&
                type != QStringLiteral("channel")) {
                continue;
            }

            const int id = conversation.key().get();

            if (!ensureMember(id, m_currentUserId)) {
                setError(QStringLiteral("Impossible de rejoindre cette conversation."));
                return 0;
            }

            clearError();
            emit conversationsChanged();
            return id;
        }

        setError(QStringLiteral("Code d'invitation invalide."));
        return 0;
    } catch (...) {
        setError(QStringLiteral("Erreur lors de l'utilisation du code d'invitation."));
        return 0;
    }
}

bool MessagingBridge::updateConversationInfo(
    int conversationId,
    const QString &name,
    const QString &description,
    bool onlyAdminsCanPost)
{
    if (!requireAuthenticatedUser())
        return false;

    try {
        const int memberId = findMember(conversationId, m_currentUserId);
        if (memberId <= 0) {
            setError(QStringLiteral("Conversation inaccessible."));
            return false;
        }

        auto member = ConversationMember::tms.getByKey(memberId);
        const QString role = textValue(member.role);

        if (role != QStringLiteral("owner") &&
            role != QStringLiteral("admin")) {
            setError(QStringLiteral("Modification réservée aux administrateurs."));
            return false;
        }

        auto conversation = Conversation::tms.getByKey(conversationId);
        const QString type = textValue(conversation.type);

        if (type != QStringLiteral("group") &&
            type != QStringLiteral("channel")) {
            setError(QStringLiteral("Cette conversation ne peut pas être modifiée ainsi."));
            return false;
        }

        const QString cleanName = name.trimmed();
        if (cleanName.isEmpty()) {
            setError(QStringLiteral("Le nom est obligatoire."));
            return false;
        }

        conversation.title = cleanName.toStdString();
        conversation.description = description.trimmed().toStdString();
        conversation.onlyAdminsCanPost = onlyAdminsCanPost;
        conversation.updatedAt = nowTime();
        if (conversation.update() <= 0) {
            setError(QStringLiteral("Impossible de modifier les informations."));
            return false;
        }

        clearError();
        emit conversationsChanged();
        return true;
    } catch (...) {
        setError(QStringLiteral("Impossible de modifier les informations."));
        return false;
    }
}

// ============================================================
// MESSAGES
// ============================================================

QVariantList MessagingBridge::loadMessages()
{
    QVariantList result;

    if (!requireAuthenticatedUser())
        return result;

    QSet<int> allowedConversations;
    QHash<int, qint64> lastReadByConversation;
    QSet<int> seenMessages;

    auto members = ConversationMember::tms.all();

    for (size_t i = 0; i < members.size(); ++i) {
        const auto &member = members.get(i);

        if (relationId(member.user) == m_currentUserId) {
            const int cid = relationId(member.conversation);
            allowedConversations.insert(cid);
            lastReadByConversation.insert(cid, strictTimestamp(member.lastReadAt));
        }
    }

    QSet<int> deletedMessages;
    auto allMessageRows = Message::tms.all();
    for (size_t i = 0; i < allMessageRows.size(); ++i) {
        if (boolValue(allMessageRows.get(i).deleted))
            deletedMessages.insert(allMessageRows.get(i).key().get());
    }

    QHash<int, QVariantMap> reactions;

    auto allReactions = Reaction::tms.all();

    for (size_t i = 0; i < allReactions.size(); ++i) {
        const auto &reaction = allReactions.get(i);

        // Un message supprimé ne doit exposer aucune réaction.
        if (deletedMessages.contains(relationId(reaction.message)))
            continue;

        const int messageId = relationId(reaction.message);
        const QString emoji = textValue(reaction.emoji);

        if (messageId <= 0 || emoji.isEmpty())
            continue;

        QVariantMap counts = reactions.value(messageId);
        counts[emoji] = counts.value(emoji).toInt() + 1;
        reactions.insert(messageId, counts);
    }

    auto messages = Message::tms.all();

    for (size_t i = 0; i < messages.size(); ++i) {
        const auto &message = messages.get(i);
        const int messageId = message.key().get();

        const int conversationId = relationId(message.conversation);

        if (!allowedConversations.contains(conversationId) ||
            seenMessages.contains(messageId))
            continue;

        seenMessages.insert(messageId);

        const int authorId = relationId(message.author);
        const QString rawText = textValue(message.text);
        const ParsedMessageText parsed = parseMessageText(rawText);
        const QVariantMap attachment =
            serializeAttachment(parsed.mediaId, authorId);

        QVariantMap item;
        item["id"] = messageId;
        item["conversationId"] = conversationId;
        item["authorId"] = authorId;
        item["text"] = attachment.isEmpty() ? rawText : parsed.caption;
        item["attachment"] = attachment;
        item["time"] = timeToMilliseconds(message.time);
        item["edited"] = boolValue(message.edited);
        item["deleted"] = boolValue(message.deleted);
        item["replyToId"] = relationId(message.replyTo);
        item["reactions"] = reactions.value(message.key().get());

        // État de lecture personnel déduit uniquement de lastReadAt persisté.
        // Aucune confirmation de lecture n'est inventée pour ses propres messages
        // ni lorsque la date de lecture est absente ou illisible.
        QString readState;
        const qint64 messageTime = strictTimestamp(message.time);
        const qint64 lastReadAt = lastReadByConversation.value(conversationId, 0);
        if (!boolValue(message.deleted) &&
            relationId(message.author) != m_currentUserId &&
            messageTime > 0 && lastReadAt > 0) {
            readState = messageTime > lastReadAt
                            ? QStringLiteral("unread")
                            : QStringLiteral("read");
        }
        item["readState"] = readState;

        result.append(item);
    }

    return result;
}

QVariantList MessagingBridge::searchMessages(const QString &query)
{
    QVariantList result;
    const QString needle = query.trimmed();

    // Recherche vide : aucun résultat (ne pas exposer toute la messagerie).
    if (needle.isEmpty() || !requireAuthenticatedUser())
        return result;

    QHash<int, QString> conversationTitles;
    const QVariantList conversations = loadConversations();
    for (const QVariant &entry : conversations) {
        const QVariantMap conv = entry.toMap();
        conversationTitles.insert(conv.value("id").toInt(),
                                  conv.value("title").toString());
    }

    const auto summaries = loadUserSummaries();
    QSet<int> seenMessages;

    // loadMessages() applique déjà le filtre d'appartenance et déduplique les
    // messages ; la comparaison en mémoire évite toute interpolation SQL.
    const QVariantList messages = loadMessages();
    for (const QVariant &entry : messages) {
        QVariantMap message = entry.toMap();
        const int messageId = message.value("id").toInt();

        if (messageId <= 0 || seenMessages.contains(messageId) ||
            message.value("deleted").toBool())
            continue;

        if (!message.value("text").toString().contains(
                needle, Qt::CaseInsensitive))
            continue;

        seenMessages.insert(messageId);

        const int conversationId = message.value("conversationId").toInt();
        const int authorId = message.value("authorId").toInt();
        const UserSummary author = summaries.value(authorId);

        message["conversationTitle"] =
            conversationTitles.value(conversationId, QString::number(conversationId));
        message["authorName"] = author.displayName.isEmpty()
                                    ? QStringLiteral("Utilisateur %1").arg(authorId)
                                    : author.displayName;

        result.append(message);
    }

    std::sort(result.begin(), result.end(),
              [](const QVariant &a, const QVariant &b) {
                  const QVariantMap ma = a.toMap();
                  const QVariantMap mb = b.toMap();
                  const qint64 ta = ma.value("time").toLongLong();
                  const qint64 tb = mb.value("time").toLongLong();
                  if (ta != tb)
                      return ta > tb;
                  return ma.value("id").toInt() > mb.value("id").toInt();
              });

    return result;
}

bool MessagingBridge::addMessage(int conversationId,
                                 int authorId,
                                 const QString &text,
                                 int replyToId)
{
    if (!requireAuthenticatedUser())
        return false;

    if (authorId != m_currentUserId) {
        setError(QStringLiteral("Vous ne pouvez pas envoyer un message au nom d'un autre utilisateur."));
        return false;
    }

    const QString cleanText = text.trimmed();

    if (cleanText.isEmpty()) {
        setError(QStringLiteral("Le message ne peut pas être vide."));
        return false;
    }

    if (!isConversationMember(conversationId)) {
        setError(QStringLiteral("Vous ne faites pas partie de cette conversation."));
        return false;
    }

    QString txError;
    try {
        auto conversation = Conversation::tms.getByKey(conversationId);

        if (boolValue(conversation.onlyAdminsCanPost)) {
            const int memberId = findMember(conversationId, m_currentUserId);
            if (memberId <= 0) {
                setError(QStringLiteral("Membre introuvable."));
                return false;
            }

            auto member = ConversationMember::tms.getByKey(memberId);
            const QString role = textValue(member.role);

            if (role != QStringLiteral("owner") &&
                role != QStringLiteral("admin")) {
                setError(QStringLiteral("Seuls les administrateurs peuvent publier ici."));
                return false;
            }
        }

        SqliteTransaction transaction(&txError);
        if (!transaction.isActive()) {
            setError(txError);
            return false;
        }

        auto author = User::tms.getByKey(m_currentUserId);

        Message message;
        message.conversation = conversation;
        message.author = author;
        message.text = cleanText.toStdString();
        message.time = nowTime();
        message.edited = false;
        message.deleted = false;

        if (replyToId > 0) {
            auto parent = Message::tms.getByKey(replyToId);

            if (parent.key().get() > 0 &&
                relationId(parent.conversation) == conversationId) {
                message.replyTo = parent;
            }
        }

        if (message.create() <= 0) {
            transaction.rollback();
            setError(QStringLiteral("Impossible d'enregistrer le message."));
            return false;
        }

        // Incrémente le compteur des autres membres.
        auto members = ConversationMember::tms.all();

        for (size_t i = 0; i < members.size(); ++i) {
            auto &member = members.get(i);

            if (relationId(member.conversation) != conversationId)
                continue;

            const int memberUserId = relationId(member.user);

            if (memberUserId == m_currentUserId)
                continue;

            member.unread = intValue(member.unread) + 1;
            if (member.update() <= 0) {
                transaction.rollback();
                setError(QStringLiteral("Impossible de mettre à jour le compteur des membres."));
                return false;
            }
        }

        conversation.updatedAt = nowTime();
        if (conversation.update() <= 0) {
            transaction.rollback();
            setError(QStringLiteral("Impossible de mettre à jour la conversation."));
            return false;
        }

        if (!transaction.commit()) {
            setError(txError);
            return false;
        }

        clearError();
        emit messagesChanged();
        emit conversationsChanged();
        return true;
    } catch (const std::exception &e) {
        setError(txError.isEmpty()
                     ? QString::fromUtf8(e.what())
                     : txError + QStringLiteral(" (") +
                           QString::fromUtf8(e.what()) + QStringLiteral(")"));
        return false;
    } catch (...) {
        setError(txError.isEmpty()
                     ? QStringLiteral("Erreur lors de l'envoi du message.")
                     : txError);
        return false;
    }
}

int MessagingBridge::sendAttachment(int conversationId,
                                    const QString &filePath,
                                    const QString &caption)
{
    if (!requireAuthenticatedUser())
        return 0;

    if (!isConversationMember(conversationId)) {
        setError(QStringLiteral("Vous ne faites pas partie de cette conversation."));
        return 0;
    }

    Ngoma::MediaStorage::StoredMedia stored;
    QString storageError;
    bool copiedNewFile = false;
    if (!Ngoma::MediaStorage::storeAttachment(
            filePath, m_currentUserId, stored, storageError,
            &copiedNewFile)) {
        setError(storageError);
        return 0;
    }

    const QString storedPath = Ngoma::MediaStorage::localPathOf(stored.storageUrl);

    QString txError;
    try {
        SqliteTransaction transaction(&txError);
        if (!transaction.isActive()) {
            if (copiedNewFile)
                QFile::remove(storedPath);
            setError(txError);
            return 0;
        }

        const auto rollbackAndFail = [&](const QString &message) {
            transaction.rollback();
            if (copiedNewFile)
                QFile::remove(storedPath);
            setError(message);
            return 0;
        };

        auto conversation = Conversation::tms.getByKey(conversationId);
        if (conversation.key().get() <= 0)
            return rollbackAndFail(QStringLiteral("Conversation introuvable."));

        if (boolValue(conversation.onlyAdminsCanPost)) {
            const int memberId = findMember(conversationId, m_currentUserId);
            if (memberId <= 0)
                return rollbackAndFail(QStringLiteral("Membre introuvable."));

            auto member = ConversationMember::tms.getByKey(memberId);
            const QString role = textValue(member.role);
            if (role != QStringLiteral("owner") &&
                role != QStringLiteral("admin"))
                return rollbackAndFail(
                    QStringLiteral("Seuls les administrateurs peuvent publier ici."));
        }

        auto author = User::tms.getByKey(m_currentUserId);
        if (author.key().get() <= 0)
            return rollbackAndFail(QStringLiteral("Auteur introuvable."));

        Media media;
        media.owner = author;
        media.fileName = stored.fileName.toStdString();
        media.storagePath = stored.storageUrl.toStdString();
        media.mimeType = stored.mimeType.toStdString();
        media.mediaType = stored.mediaType.toStdString();
        media.sizeBytes = static_cast<int>(stored.sizeBytes);
        media.createdAt = nowTime();

        if (media.create() <= 0)
            return rollbackAndFail(QStringLiteral("Impossible d'enregistrer le média."));

        Message message;
        message.conversation = conversation;
        message.author = author;
        message.text =
            composeMessageText(media.key().get(), caption).toStdString();
        message.time = nowTime();
        message.edited = false;
        message.deleted = false;

        if (message.create() <= 0)
            return rollbackAndFail(QStringLiteral("Impossible d'enregistrer la pièce jointe."));

        const int messageId = message.key().get();

        auto members = ConversationMember::tms.all();
        for (size_t i = 0; i < members.size(); ++i) {
            auto &member = members.get(i);
            if (relationId(member.conversation) != conversationId ||
                relationId(member.user) == m_currentUserId)
                continue;

            member.unread = intValue(member.unread) + 1;
            if (member.update() <= 0)
                return rollbackAndFail(
                    QStringLiteral("Impossible de mettre à jour le compteur des membres."));
        }

        conversation.updatedAt = nowTime();
        if (conversation.update() <= 0)
            return rollbackAndFail(
                QStringLiteral("Impossible de mettre à jour la conversation."));

        if (!transaction.commit()) {
            if (copiedNewFile)
                QFile::remove(storedPath);
            setError(txError);
            return 0;
        }

        clearError();
        emit messagesChanged();
        emit conversationsChanged();
        return messageId;
    } catch (const std::exception &e) {
        if (copiedNewFile)
            QFile::remove(storedPath);
        setError(txError.isEmpty()
                     ? QString::fromUtf8(e.what())
                     : txError + QStringLiteral(" (") +
                           QString::fromUtf8(e.what()) + QStringLiteral(")"));
        return 0;
    } catch (...) {
        if (copiedNewFile)
            QFile::remove(storedPath);
        setError(txError.isEmpty()
                     ? QStringLiteral("Erreur lors de l'envoi de la pièce jointe.")
                     : txError);
        return 0;
    }
}

bool MessagingBridge::editMessage(int id, const QString &text)
{
    if (!requireAuthenticatedUser())
        return false;

    const QString cleanText = text.trimmed();

    if (cleanText.isEmpty()) {
        setError(QStringLiteral("Le message ne peut pas être vide."));
        return false;
    }

    try {
        auto message = Message::tms.getByKey(id);

        if (message.key().get() <= 0 ||
            !isConversationMember(relationId(message.conversation)) ||
            relationId(message.author) != m_currentUserId ||
            boolValue(message.deleted)) {
            setError(QStringLiteral("Modification non autorisée."));
            return false;
        }

        const ParsedMessageText parsed =
            parseMessageText(textValue(message.text));
        const bool hasValidAttachment =
            parsed.mediaId > 0 &&
            !serializeAttachment(parsed.mediaId, relationId(message.author))
                 .isEmpty();
        const QString newText = hasValidAttachment
                                    ? composeMessageText(parsed.mediaId, cleanText)
                                    : cleanText;

        // Aucun changement : ne pas toucher au message.
        if (textValue(message.text) == newText) {
            clearError();
            return true;
        }

        message.text = newText.toStdString();
        message.edited = true;

        const bool ok = message.update() > 0;

        if (!ok)
            setError(QStringLiteral("Impossible de modifier le message."));
        else {
            clearError();
            emit messagesChanged();
        }

        return ok;
    } catch (...) {
        setError(QStringLiteral("Erreur lors de la modification du message."));
        return false;
    }
}

bool MessagingBridge::removeMessage(int id)
{
    if (!requireAuthenticatedUser())
        return false;

    QString txError;
    try {
        auto message = Message::tms.getByKey(id);

        if (message.key().get() <= 0 ||
            !isConversationMember(relationId(message.conversation)) ||
            relationId(message.author) != m_currentUserId ||
            boolValue(message.deleted)) {
            setError(QStringLiteral("Suppression non autorisée."));
            return false;
        }

        SqliteTransaction transaction(&txError);
        if (!transaction.isActive()) {
            setError(txError);
            return false;
        }

        // Les réactions d'un message supprimé ne doivent plus subsister.
        auto reactions = Reaction::tms.all();
        for (size_t i = 0; i < reactions.size(); ++i) {
            auto reaction = reactions.get(i);
            if (relationId(reaction.message) == id && reaction.del() <= 0) {
                transaction.rollback();
                setError(QStringLiteral("Impossible de nettoyer les réactions du message."));
                return false;
            }
        }

        message.text = std::string{};
        message.deleted = true;

        if (message.update() <= 0) {
            transaction.rollback();
            setError(QStringLiteral("Impossible de supprimer le message."));
            return false;
        }

        if (!transaction.commit()) {
            setError(txError);
            return false;
        }

        clearError();
        emit messagesChanged();
        return true;
    } catch (...) {
        setError(txError.isEmpty()
                     ? QStringLiteral("Erreur lors de la suppression du message.")
                     : txError);
        return false;
    }
}


// ============================================================
// REACTIONS
// ============================================================

bool MessagingBridge::reactMessage(int id, const QString &emoji)
{
    if (!requireAuthenticatedUser())
        return false;

    const QString cleanEmoji = emoji.trimmed();

    if (cleanEmoji.isEmpty()) {
        setError(QStringLiteral("Réaction invalide."));
        return false;
    }

    try {
        auto message = Message::tms.getByKey(id);

        if (message.key().get() <= 0 ||
            !isConversationMember(relationId(message.conversation))) {
            setError(QStringLiteral("Message inaccessible."));
            return false;
        }

        if (boolValue(message.deleted)) {
            setError(QStringLiteral("Impossible de réagir à un message supprimé."));
            return false;
        }

        auto reactions = Reaction::tms.all();

        for (size_t i = 0; i < reactions.size(); ++i) {
            auto &reaction = reactions.get(i);

            if (relationId(reaction.message) != id ||
                relationId(reaction.author) != m_currentUserId)
                continue;

            if (textValue(reaction.emoji) == cleanEmoji) {
                if (reaction.del() <= 0) {
                    setError(QStringLiteral("Impossible de retirer la réaction."));
                    return false;
                }
            } else {
                reaction.emoji = cleanEmoji.toStdString();
                reaction.time = nowTime();
                if (reaction.update() <= 0) {
                    setError(QStringLiteral("Impossible de modifier la réaction."));
                    return false;
                }
            }

            clearError();
            emit messagesChanged();
            return true;
        }

        auto user = User::tms.getByKey(m_currentUserId);

        Reaction reaction;
        reaction.message = message;
        reaction.author = user;
        reaction.emoji = cleanEmoji.toStdString();
        reaction.time = nowTime();

        const bool ok = reaction.create() > 0;

        if (!ok)
            setError(QStringLiteral("Impossible d'enregistrer la réaction."));
        else {
            clearError();
            emit messagesChanged();
        }

        return ok;
    } catch (...) {
        setError(QStringLiteral("Erreur lors de l'enregistrement de la réaction."));
        return false;
    }
}


// ============================================================
// ETAT DU MEMBRE DANS UNE CONVERSATION
// ============================================================

bool MessagingBridge::markRead(int conversationId)
{
    if (!requireAuthenticatedUser())
        return false;

    const int memberId = findMember(conversationId, m_currentUserId);

    if (memberId <= 0) {
        setError(QStringLiteral("Conversation inaccessible."));
        return false;
    }

    try {
        auto member = ConversationMember::tms.getByKey(memberId);
        member.unread = 0;
        member.lastReadAt = nowTime();
        if (member.update() <= 0) {
            setError(QStringLiteral("Impossible de marquer la conversation comme lue."));
            return false;
        }
        clearError();
        emit conversationsChanged();
        emit messagesChanged();
        return true;
    } catch (...) {
        setError(QStringLiteral("Impossible de marquer la conversation comme lue."));
        return false;
    }
}

bool MessagingBridge::markUnread(int conversationId)
{
    if (!requireAuthenticatedUser())
        return false;

    const int memberId = findMember(conversationId, m_currentUserId);

    if (memberId <= 0) {
        setError(QStringLiteral("Conversation inaccessible."));
        return false;
    }

    try {
        auto member = ConversationMember::tms.getByKey(memberId);

        // Un indicateur non nul suffit pour signaler la conversation.
        if (intValue(member.unread) <= 0)
            member.unread = 1;

        if (member.update() <= 0) {
            setError(QStringLiteral("Impossible de marquer la conversation comme non lue."));
            return false;
        }
        clearError();
        emit conversationsChanged();
        emit messagesChanged();
        return true;
    } catch (...) {
        setError(QStringLiteral("Impossible de marquer la conversation comme non lue."));
        return false;
    }
}

bool MessagingBridge::incrementUnread(int conversationId)
{
    if (!requireAuthenticatedUser())
        return false;

    const int memberId = findMember(conversationId, m_currentUserId);

    if (memberId <= 0) {
        setError(QStringLiteral("Conversation inaccessible."));
        return false;
    }

    try {
        auto member = ConversationMember::tms.getByKey(memberId);
        member.unread = intValue(member.unread) + 1;
        if (member.update() <= 0) {
            setError(QStringLiteral("Impossible de mettre à jour les messages non lus."));
            return false;
        }
        clearError();
        emit conversationsChanged();
        emit messagesChanged();
        return true;
    } catch (...) {
        setError(QStringLiteral("Impossible de mettre à jour les messages non lus."));
        return false;
    }
}

bool MessagingBridge::setConvFlag(int conversationId,
                                  const QString &column,
                                  bool value)
{
    if (!requireAuthenticatedUser())
        return false;

    // Liste blanche stricte : aucun nom de colonne dynamique n'est accepté.
    const bool allowedColumn =
        column == QStringLiteral("pinned") ||
        column == QStringLiteral("muted") ||
        column == QStringLiteral("archived");

    if (!allowedColumn) {
        setError(QStringLiteral("Option de conversation inconnue."));
        return false;
    }

    const int memberId = findMember(conversationId, m_currentUserId);

    if (memberId <= 0) {
        setError(QStringLiteral("Conversation inaccessible."));
        return false;
    }

    try {
        auto member = ConversationMember::tms.getByKey(memberId);

        if (column == QStringLiteral("pinned"))
            member.pinned = value;
        else if (column == QStringLiteral("muted"))
            member.muted = value;
        else
            member.archived = value;

        if (member.update() <= 0) {
            setError(QStringLiteral("Impossible de modifier les paramètres de la conversation."));
            return false;
        }
        clearError();
        emit conversationsChanged();
        return true;
    } catch (...) {
        setError(QStringLiteral("Impossible de modifier les paramètres de la conversation."));
        return false;
    }
}


// ============================================================
// MIGRATION DE L'ANCIENNE BASE SQLITE
// ============================================================

void MessagingBridge::migrateLegacyMessages()
{
    if (m_currentUserId <= 0)
        return;

    QSettings settings;
    const QString marker =
        QStringLiteral("messaging/tmodelerMigrationV1_user_%1")
            .arg(m_currentUserId);

    if (settings.value(marker, false).toBool())
        return;

    const QString appData =
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);

    const QString oldPath =
        QDir::homePath() +
        QStringLiteral("/.local/share/TAMBOai/NGoma/db/ngoma_messaging.db");

    if (!QFileInfo::exists(oldPath)) {
        settings.setValue(marker, true);
        return;
    }

    // Sauvegarde de l'ancienne base avant toute migration.
    const QString backupPath = oldPath + QStringLiteral(".backup");

    if (!QFileInfo::exists(backupPath)) {
        if (!QFile::copy(oldPath, backupPath)) {
            setError(QStringLiteral("Impossible de sauvegarder l'ancienne messagerie."));
            return;
        }
    }

    Q_UNUSED(appData);

    const QString connectionName =
        QStringLiteral("ngoma_legacy_import_%1").arg(m_currentUserId);

    {
        QSqlDatabase db = QSqlDatabase::addDatabase(
            QStringLiteral("QSQLITE"), connectionName);

        db.setDatabaseName(oldPath);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));

        if (!db.open()) {
            setError(QStringLiteral("Impossible d'ouvrir l'ancienne messagerie : %1")
                         .arg(db.lastError().text()));
            db.close();
        } else {
            QSqlQuery conversations(db);

            if (!conversations.exec(
                    QStringLiteral("SELECT id, title, unread, pinned, muted, archived "
                                   "FROM conversations ORDER BY id"))) {
                setError(QStringLiteral("Lecture des anciennes conversations impossible."));
                db.close();
            } else {
                QHash<int, int> conversationMap;

                // Anciennes identités -> identifiants User TModeler.
                QHash<int, int> authorMap;
                authorMap.insert(1, 11);
                authorMap.insert(2, 12);
                authorMap.insert(3, 13);
                authorMap.insert(4, 14);
                authorMap.insert(5, 15);
                authorMap.insert(11, m_currentUserId);

                bool migrationOk = true;

                while (conversations.next()) {
                    const int oldId = conversations.value(0).toInt();
                    const QString title = conversations.value(1).toString();

                    int newId = createConversation(title);

                    if (newId <= 0) {
                        migrationOk = false;
                        break;
                    }

                    conversationMap.insert(oldId, newId);

                    // Les anciennes options étaient globales.
                    // Elles deviennent celles du membre connecté.
                    const int memberId = findMember(newId, m_currentUserId);

                    if (memberId > 0) {
                        auto member = ConversationMember::tms.getByKey(memberId);

                        member.unread = conversations.value(2).toInt();
                        member.pinned = conversations.value(3).toBool();
                        member.muted = conversations.value(4).toBool();
                        member.archived = conversations.value(5).toBool();
                        member.update();
                    }

                    // Pour un groupe, rattache les anciens participants connus.
                    if (title.compare(QStringLiteral("Équipe NGoma"),
                                      Qt::CaseInsensitive) == 0) {
                        for (auto it = authorMap.cbegin();
                             it != authorMap.cend(); ++it) {
                            if (userExists(it.value()))
                                ensureMember(newId, it.value());
                        }
                    }
                }

                if (migrationOk) {
                    QSqlQuery oldMessages(db);

                    if (!oldMessages.exec(
                            QStringLiteral("SELECT id, conversation_id, author_id, "
                                           "text, time, edited, deleted, reply_to_id "
                                           "FROM messages ORDER BY time, id"))) {
                        migrationOk = false;
                    } else {
                        QHash<int, int> messageMap;

                        while (oldMessages.next()) {
                            const int oldMessageId = oldMessages.value(0).toInt();
                            const int oldConversationId = oldMessages.value(1).toInt();
                            const int oldAuthorId = oldMessages.value(2).toInt();

                            if (!conversationMap.contains(oldConversationId))
                                continue;

                            if (!authorMap.contains(oldAuthorId))
                                continue;

                            const int newAuthorId = authorMap.value(oldAuthorId);
                            const int newConversationId =
                                conversationMap.value(oldConversationId);

                            if (!userExists(newAuthorId))
                                continue;

                            if (!ensureMember(newConversationId, newAuthorId)) {
                                migrationOk = false;
                                break;
                            }

                            try {
                                auto conversation =
                                    Conversation::tms.getByKey(newConversationId);
                                auto author = User::tms.getByKey(newAuthorId);

                                Message message;
                                message.conversation = conversation;
                                message.author = author;
                                message.text =
                                    oldMessages.value(3).toString().toStdString();

                                const qint64 oldTime =
                                    static_cast<qint64>(
                                        oldMessages.value(4).toDouble());

                                message.time = timeFromMilliseconds(oldTime);
                                message.edited = oldMessages.value(5).toBool();
                                message.deleted = oldMessages.value(6).toBool();

                                const int oldReplyId =
                                    oldMessages.value(7).toInt();

                                if (oldReplyId > 0 &&
                                    messageMap.contains(oldReplyId)) {
                                    auto parent = Message::tms.getByKey(
                                        messageMap.value(oldReplyId));

                                    if (parent.key().get() > 0)
                                        message.replyTo = parent;
                                }

                                if (message.create() <= 0) {
                                    migrationOk = false;
                                    break;
                                }

                                messageMap.insert(
                                    oldMessageId, message.key().get());

                            } catch (...) {
                                migrationOk = false;
                                break;
                            }
                        }
                    }
                }

                db.close();

                if (migrationOk) {
                    settings.setValue(marker, true);
                    clearError();
                    emit conversationsChanged();
                    emit messagesChanged();
                    qInfo() << "Migration de la messagerie terminée pour l'utilisateur"
                            << m_currentUserId;
                } else {
                    setError(QStringLiteral(
                        "Migration interrompue. L'ancienne base et sa sauvegarde sont conservées."));
                }
            }
        }
    }

    QSqlDatabase::removeDatabase(connectionName);
}
