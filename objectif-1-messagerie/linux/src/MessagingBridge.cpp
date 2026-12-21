#include "MessagingBridge.hpp"
#include "models.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QVariantMap>
#include <QDebug>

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

int userIdFromProfile(const Profile &profile)
{
    return relationId(profile.user);
}

QString displayNameForUser(int userId)
{
    auto profiles = Profile::tms.all();

    for (size_t i = 0; i < profiles.size(); ++i) {
        const auto &profile = profiles.get(i);

        if (userIdFromProfile(profile) == userId) {
            const QString name = textValue(profile.displayName);

            if (!name.isEmpty())
                return name;
        }
    }

    auto user = User::tms.getByKey(userId);
    const QString name = textValue(user.name);

    return name.isEmpty()
        ? QStringLiteral("Utilisateur %1").arg(userId)
        : name;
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

} // namespace


MessagingBridge::MessagingBridge(QObject *parent)
    : QObject(parent)
{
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

    if (m_currentUserId > 0)
        migrateLegacyMessages();

    emit currentUserChanged();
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

    auto members = ConversationMember::tms.all();

    for (size_t i = 0; i < members.size(); ++i) {
        const auto &member = members.get(i);

        if (relationId(member.user) != m_currentUserId)
            continue;

        const int conversationId = relationId(member.conversation);

        if (conversationId <= 0)
            continue;

        try {
            auto conversation = Conversation::tms.getByKey(conversationId);

            if (conversation.key().get() <= 0)
                continue;

            QVariantMap item;
            item["id"] = conversationId;
            item["title"] = textValue(conversation.title);
            item["unread"] = intValue(member.unread);
            item["pinned"] = boolValue(member.pinned);
            item["muted"] = boolValue(member.muted);
            item["archived"] = boolValue(member.archived);

            QString conversationType = textValue(conversation.type);
            if (conversationType.isEmpty())
                conversationType = QStringLiteral("direct");

            item["type"] = conversationType;
            item["description"] = textValue(conversation.description);
            item["isPublic"] = boolValue(conversation.isPublic);
            item["onlyAdminsCanPost"] =
                boolValue(conversation.onlyAdminsCanPost);

            QString role = textValue(member.role);
            item["role"] = role.isEmpty()
                ? QStringLiteral("member") : role;

            if (role == QStringLiteral("owner") ||
                role == QStringLiteral("admin")) {
                item["inviteCode"] = textValue(conversation.inviteCode);
            }

            result.append(item);
        } catch (...) {
            continue;
        }
    }

    return result;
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

    // Recherche d'un utilisateur correspondant au nom demandé.
    auto profiles = Profile::tms.all();

    for (size_t i = 0; i < profiles.size(); ++i) {
        const auto &profile = profiles.get(i);

        if (textValue(profile.displayName).compare(
                cleanTitle, Qt::CaseInsensitive) == 0) {
            targetUserId = userIdFromProfile(profile);
            break;
        }
    }

    if (targetUserId == m_currentUserId)
        targetUserId = 0;

    // Évite de créer plusieurs conversations directes avec la même personne.
    if (targetUserId > 0) {
        auto members = ConversationMember::tms.all();

        for (size_t i = 0; i < members.size(); ++i) {
            const auto &member = members.get(i);

            if (relationId(member.user) != m_currentUserId)
                continue;

            const int cid = relationId(member.conversation);

            if (cid <= 0 || findMember(cid, targetUserId) <= 0)
                continue;

            int memberCount = 0;

            for (size_t j = 0; j < members.size(); ++j) {
                if (relationId(members.get(j).conversation) == cid)
                    ++memberCount;
            }

            if (memberCount == 2)
                return cid;
        }
    }

    try {
        Conversation conversation;
        auto creator = User::tms.getByKey(m_currentUserId);

        conversation.title = cleanTitle.toStdString();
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

        const int conversationId = conversation.key().get();

        if (!ensureMember(conversationId, m_currentUserId)) {
            conversation.del();
            return 0;
        }

        if (targetUserId > 0 && !ensureMember(conversationId, targetUserId)) {
            conversation.del();
            return 0;
        }

        clearError();
        return conversationId;
    } catch (const std::exception &e) {
        setError(QString::fromUtf8(e.what()));
        return 0;
    } catch (...) {
        setError(QStringLiteral("Erreur lors de la création de la conversation."));
        return 0;
    }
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

    try {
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
            setError(QStringLiteral("Impossible de créer le groupe."));
            return 0;
        }

        const int id = conversation.key().get();

        if (!ensureMember(id, m_currentUserId)) {
            setError(QStringLiteral("Impossible d'ajouter le propriétaire au groupe."));
            return 0;
        }

        const int ownerMemberId = findMember(id, m_currentUserId);
        if (ownerMemberId <= 0) {
            setError(QStringLiteral("Impossible d'initialiser le propriétaire."));
            return 0;
        }

        auto owner = ConversationMember::tms.getByKey(ownerMemberId);
        owner.role = std::string("owner");
        owner.update();

        for (int userId : selectedUsers) {
            if (!ensureMember(id, userId)) {
                setError(QStringLiteral("Un participant n'a pas pu être ajouté."));
                return 0;
            }
        }

        clearError();
        return id;
    } catch (const std::exception &e) {
        setError(QString::fromUtf8(e.what()));
        return 0;
    } catch (...) {
        setError(QStringLiteral("Erreur pendant la création du groupe."));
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

    try {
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
            setError(QStringLiteral("Impossible de créer le canal."));
            return 0;
        }

        const int id = channel.key().get();

        if (!ensureMember(id, m_currentUserId)) {
            setError(QStringLiteral("Impossible d'ajouter le propriétaire au canal."));
            return 0;
        }

        const int memberId = findMember(id, m_currentUserId);
        auto owner = ConversationMember::tms.getByKey(memberId);
        owner.role = std::string("owner");
        owner.update();

        clearError();
        return id;
    } catch (const std::exception &e) {
        setError(QString::fromUtf8(e.what()));
        return 0;
    } catch (...) {
        setError(QStringLiteral("Erreur pendant la création du canal."));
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

        for (size_t i = 0; i < members.size(); ++i) {
            const auto &member = members.get(i);

            if (relationId(member.conversation) != conversationId)
                continue;

            const int userId = relationId(member.user);
            QVariantMap item;
            item["id"] = userId;
            item["name"] = displayNameForUser(userId);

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

        target.del();
        clearError();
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
        target.update();

        clearError();
        return true;
    } catch (...) {
        setError(QStringLiteral("Impossible de modifier le rôle."));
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

        member.del();
        clearError();
        return true;
    } catch (...) {
        setError(QStringLiteral("Impossible de quitter la conversation."));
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

            if (messageIds.contains(relationId(reaction.message)))
                reaction.del();
        }

        for (size_t i = 0; i < messages.size(); ++i) {
            auto message = messages.get(i);

            if (relationId(message.conversation) == conversationId)
                message.del();
        }

        auto members = ConversationMember::tms.all();

        for (size_t i = 0; i < members.size(); ++i) {
            auto conversationMember = members.get(i);

            if (relationId(conversationMember.conversation) == conversationId)
                conversationMember.del();
        }

        conversation.del();

        clearError();
        return true;

    } catch (const std::exception &e) {
        setError(QString::fromUtf8(e.what()));
        return false;
    } catch (...) {
        setError(QStringLiteral(
            "Erreur lors de la suppression de la conversation."));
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
        conversation.update();

        clearError();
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

    auto members = ConversationMember::tms.all();

    for (size_t i = 0; i < members.size(); ++i) {
        const auto &member = members.get(i);

        if (relationId(member.user) == m_currentUserId)
            allowedConversations.insert(relationId(member.conversation));
    }

    QHash<int, QVariantMap> reactions;

    auto allReactions = Reaction::tms.all();

    for (size_t i = 0; i < allReactions.size(); ++i) {
        const auto &reaction = allReactions.get(i);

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

        const int conversationId = relationId(message.conversation);

        if (!allowedConversations.contains(conversationId))
            continue;

        QVariantMap item;
        item["id"] = message.key().get();
        item["conversationId"] = conversationId;
        item["authorId"] = relationId(message.author);
        item["text"] = textValue(message.text);
        item["time"] = timeToMilliseconds(message.time);
        item["edited"] = boolValue(message.edited);
        item["deleted"] = boolValue(message.deleted);
        item["replyToId"] = relationId(message.replyTo);
        item["reactions"] = reactions.value(message.key().get());

        result.append(item);
    }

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

    try {
        auto conversation = Conversation::tms.getByKey(conversationId);

        const QString conversationType = textValue(conversation.type);

        if ((conversationType == QStringLiteral("channel") ||
             boolValue(conversation.onlyAdminsCanPost))) {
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
            member.update();
        }

        conversation.updatedAt = nowTime();
        conversation.update();

        clearError();
        return true;
    } catch (const std::exception &e) {
        setError(QString::fromUtf8(e.what()));
        return false;
    } catch (...) {
        setError(QStringLiteral("Erreur lors de l'envoi du message."));
        return false;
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
            relationId(message.author) != m_currentUserId ||
            boolValue(message.deleted)) {
            setError(QStringLiteral("Modification non autorisée."));
            return false;
        }

        // Aucun changement : ne pas toucher au message.
        if (textValue(message.text) == cleanText) {
            clearError();
            return true;
        }

        message.text = cleanText.toStdString();
        message.edited = true;

        const bool ok = message.update() > 0;

        if (!ok)
            setError(QStringLiteral("Impossible de modifier le message."));
        else
            clearError();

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

    try {
        auto message = Message::tms.getByKey(id);

        if (message.key().get() <= 0 ||
            relationId(message.author) != m_currentUserId) {
            setError(QStringLiteral("Suppression non autorisée."));
            return false;
        }

        message.text = std::string{};
        message.deleted = true;

        const bool ok = message.update() > 0;

        if (!ok)
            setError(QStringLiteral("Impossible de supprimer le message."));
        else
            clearError();

        return ok;
    } catch (...) {
        setError(QStringLiteral("Erreur lors de la suppression du message."));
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

        auto reactions = Reaction::tms.all();

        for (size_t i = 0; i < reactions.size(); ++i) {
            auto &reaction = reactions.get(i);

            if (relationId(reaction.message) != id ||
                relationId(reaction.author) != m_currentUserId)
                continue;

            if (textValue(reaction.emoji) == cleanEmoji) {
                reaction.del();
            } else {
                reaction.emoji = cleanEmoji.toStdString();
                reaction.time = nowTime();
                reaction.update();
            }

            clearError();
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
        else
            clearError();

        return ok;
    } catch (...) {
        setError(QStringLiteral("Erreur lors de l'enregistrement de la réaction."));
        return false;
    }
}


// ============================================================
// ETAT DU MEMBRE DANS UNE CONVERSATION
// ============================================================

void MessagingBridge::markRead(int conversationId)
{
    if (!requireAuthenticatedUser())
        return;

    const int memberId = findMember(conversationId, m_currentUserId);

    if (memberId <= 0)
        return;

    try {
        auto member = ConversationMember::tms.getByKey(memberId);
        member.unread = 0;
        member.lastReadAt = nowTime();
        member.update();
        clearError();
    } catch (...) {
        setError(QStringLiteral("Impossible de marquer la conversation comme lue."));
    }
}

void MessagingBridge::markUnread(int conversationId)
{
    if (!requireAuthenticatedUser())
        return;

    const int memberId = findMember(conversationId, m_currentUserId);

    if (memberId <= 0) {
        setError(QStringLiteral("Conversation inaccessible."));
        return;
    }

    try {
        auto member = ConversationMember::tms.getByKey(memberId);

        // Un indicateur non nul suffit pour signaler la conversation.
        if (intValue(member.unread) <= 0)
            member.unread = 1;

        member.update();
        clearError();
    } catch (...) {
        setError(QStringLiteral("Impossible de marquer la conversation comme non lue."));
    }
}

void MessagingBridge::incrementUnread(int conversationId)
{
    if (!requireAuthenticatedUser())
        return;

    const int memberId = findMember(conversationId, m_currentUserId);

    if (memberId <= 0)
        return;

    try {
        auto member = ConversationMember::tms.getByKey(memberId);
        member.unread = intValue(member.unread) + 1;
        member.update();
    } catch (...) {
        setError(QStringLiteral("Impossible de mettre à jour les messages non lus."));
    }
}

void MessagingBridge::setConvFlag(int conversationId,
                                  const QString &column,
                                  bool value)
{
    if (!requireAuthenticatedUser())
        return;

    const int memberId = findMember(conversationId, m_currentUserId);

    if (memberId <= 0) {
        setError(QStringLiteral("Conversation inaccessible."));
        return;
    }

    try {
        auto member = ConversationMember::tms.getByKey(memberId);

        if (column == QStringLiteral("pinned"))
            member.pinned = value;
        else if (column == QStringLiteral("muted"))
            member.muted = value;
        else if (column == QStringLiteral("archived"))
            member.archived = value;
        else {
            setError(QStringLiteral("Option de conversation inconnue."));
            return;
        }

        member.update();
        clearError();
    } catch (...) {
        setError(QStringLiteral("Impossible de modifier les paramètres de la conversation."));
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
