#include "AccountBridge.hpp"
#include "../models.h"
#include "../media/MediaStorage.hpp"
#include "../core/SqliteTransaction.hpp"

#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QSettings>
#include <QUrl>
#include <QCryptographicHash>
#include <QDateTime>
#include <QHash>
#include <QUuid>

#include <algorithm>
#include <any>
#include <chrono>
#include <string>

namespace {

struct ProfileInfo {
    QString displayName, bio, avatar, location, visibility;
    int avatarMediaId = 0;
};

// Lit un champ texte ou date (même fonction que dans PublicationsBridge).
QString safeText(const BaseField &field)
{
    const std::any value = field.getValue();
    if (!value.has_value()) return {};
    const auto *text = std::any_cast<std::string>(&value);
    return text ? QString::fromStdString(*text) : QString();
}

int safeRelationId(const BaseField &field)
{
    try {
        const std::any value = field.getValue();
        if (!value.has_value()) return 0;
        if (const auto *id = std::any_cast<int>(&value))
            return *id > 0 ? *id : 0;
        if (const auto *id = std::any_cast<long>(&value))
            return *id > 0 ? static_cast<int>(*id) : 0;
        if (const auto *id = std::any_cast<long long>(&value))
            return *id > 0 ? static_cast<int>(*id) : 0;
        return 0;
    } catch (const std::bad_any_cast &) {
        return 0;
    }
}

QString resolveAvatarPath(int avatarMediaId, const QString &fallbackAvatar)
{
    if (avatarMediaId > 0) {
        try {
            Media media = Media::tms.getByKey(avatarMediaId);
            if (!media.isNull()) {
                const QString storedPath = safeText(media.storagePath);
                const QString localPath =
                    Ngoma::MediaStorage::localPathOf(storedPath);
                if (!storedPath.isEmpty() && !localPath.isEmpty() &&
                    QFileInfo(localPath).exists() &&
                    QFileInfo(localPath).isFile() &&
                    QFileInfo(localPath).isReadable()) {
                    return storedPath;
                }
            }
        } catch (...) {
            // Enregistrement Media illisible : repli sur le chemin historique.
        }
    }
    return fallbackAvatar;
}

const QString &sessionUserIdKey()
{
    static const QString key = QStringLiteral("session/currentUserId");
    return key;
}

void saveSessionUserId(int userId)
{
    QSettings settings;
    if (userId > 0)
        settings.setValue(sessionUserIdKey(), userId);
    else
        settings.remove(sessionUserIdKey());
}

QVariantMap ok()
{
    QVariantMap m;
    m["ok"] = true;
    return m;
}

QVariantMap fail(const QString &message)
{
    QVariantMap m;
    m["ok"] = false;
    m["error"] = message;
    return m;
}

// Mot de passe : SHA-256 avec un "sel" aléatoire propre à chaque compte.
// On stocke "sel:empreinte", jamais le mot de passe en clair.
// Limite connue : un hachage lent (bcrypt, Argon2) serait mieux en production.
QString hashPassword(const QString &password, const QString &salt)
{
    const QByteArray data = (salt + password).toUtf8();
    return QString::fromLatin1(
        QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

QString makeHash(const QString &password)
{
    const QString salt = QUuid::createUuid().toString(QUuid::WithoutBraces);
    return salt + ":" + hashPassword(password, salt);
}

bool verifyPassword(const QString &password, const QString &stored)
{
    const int sep = stored.indexOf(':');
    if (sep < 0) return false;  // compte de démonstration non connectable
    return hashPassword(password, stored.left(sep)) == stored.mid(sep + 1);
}

// Texte d'un TimeField -> millisecondes (comme Date.now() en QML).
// Le format exact du texte n'a pas été vérifié : on essaie ISO 8601 puis
// "date heure" ; 0 si le texte n'est pas reconnu.
double toMs(const QString &text)
{
    QDateTime dt = QDateTime::fromString(text, Qt::ISODate);
    if (!dt.isValid()) dt = QDateTime::fromString(text, "yyyy-MM-dd HH:mm:ss");
    return dt.isValid() ? static_cast<double>(dt.toMSecsSinceEpoch()) : 0.0;
}

// Identifiant du premier compte dont l'e-mail ou le téléphone correspond
// (une valeur vide est ignorée), 0 s'il n'y en a pas.
int findUserBy(const std::string &email, const std::string &phone)
{
    auto users = User::tms.all();
    for (auto &user : users) {
        const bool emailMatch = !email.empty() && safeText(user.email).toStdString() == email;
        const bool phoneMatch = !phone.empty() && safeText(user.phone).toStdString() == phone;
        if (emailMatch || phoneMatch) return user.key().get();
    }
    return 0;
}

// Le dernier compte créé a l'identifiant le plus grand.
int lastUserId()
{
    int last = 0;
    auto users = User::tms.all();
    for (auto &user : users) last = std::max(last, int(user.key().get()));
    return last;
}

// Identifiant du profil d'un utilisateur (relation un-à-un), 0 s'il n'existe pas.
int findProfileId(int userId)
{
    auto profiles = Profile::tms.all();
    for (auto &profile : profiles) {
        if (profile.user.ref() == userId) return profile.key().get();
    }
    return 0;
}

// Tous les profils, indexés par identifiant d'utilisateur.
QHash<int, ProfileInfo> loadProfiles()
{
    QHash<int, ProfileInfo> result;
    auto profiles = Profile::tms.all();
    for (auto &profile : profiles) {
        ProfileInfo info;
        info.displayName = safeText(profile.displayName);
        info.bio = safeText(profile.bio);
        info.avatarMediaId = safeRelationId(profile.avatarMedia);
        info.avatar = resolveAvatarPath(info.avatarMediaId, safeText(profile.avatar));
        info.location = safeText(profile.location);
        info.visibility = safeText(profile.visibility);
        result.insert(safeRelationId(profile.user), info);
    }
    return result;
}

// Crée un compte ET son profil. Retourne l'identifiant, ou 0 en cas d'échec.
// La création User+Profile est atomique : si le profil échoue, le User est
// annulé par rollback (pas de compte actif sans profil).
int createAccount(const QString &name, const QString &email, const QString &phone,
                  const QString &passwordHash, const QString &bio,
                  std::chrono::system_clock::time_point created,
                  QString *errorMessage = nullptr)
{
    QString txError;
    ngoma::SqliteTransaction transaction(&txError);
    if (!transaction.isActive()) {
        if (errorMessage)
            *errorMessage = txError;
        return 0;
    }

    User user;
    user.name = name.toStdString();
    user.email = email.toStdString();
    user.phone = phone.toStdString();
    user.passwordHash = passwordHash.toStdString();
    user.createdAt = created;
    user.active = true;
    if (!user.create()) {
        transaction.rollback();
        if (errorMessage)
            *errorMessage = QStringLiteral("Impossible de créer le compte utilisateur.");
        return 0;
    }

    int id = user.key().get();
    if (id <= 0) id = lastUserId();
    if (id <= 0) {
        transaction.rollback();
        if (errorMessage)
            *errorMessage = QStringLiteral("Identifiant utilisateur invalide après création.");
        return 0;
    }

    User saved = User::tms.getByKey(id);
    if (saved.isNull()) {
        transaction.rollback();
        if (errorMessage)
            *errorMessage = QStringLiteral("Compte utilisateur introuvable après création.");
        return 0;
    }

    Profile profile;
    profile.user = saved;
    profile.displayName = name.toStdString();
    profile.bio = bio.toStdString();
    profile.avatar = std::string();
    profile.location = std::string();
    profile.visibility = std::string("public");
    profile.updatedAt = created;
    if (!profile.create()) {
        transaction.rollback();
        if (errorMessage)
            *errorMessage = QStringLiteral("Impossible de créer le profil utilisateur.");
        return 0;
    }

    if (!transaction.commit()) {
        if (errorMessage)
            *errorMessage = txError;
        return 0;
    }
    return id;
}

} // namespace

AccountBridge::AccountBridge(QObject *parent)
    : QObject(parent)
{
}

int AccountBridge::currentUserId() const
{
    return m_currentUserId;
}

void AccountBridge::setCurrentUser(int userId)
{
    if (m_currentUserId == userId) return;
    m_currentUserId = userId;
    emit currentUserChanged(userId);
}

// ---------- Inscription ----------
QVariantMap AccountBridge::registerUser(const QString &name, const QString &email,
                                        const QString &phone, const QString &password)
{
    const QString n = name.trimmed();
    const QString e = email.trimmed().toLower();  // e-mail stocké en minuscules
    const QString p = phone.trimmed();

    if (n.isEmpty()) return fail("Le nom est obligatoire.");
    if (e.isEmpty() && p.isEmpty()) return fail("Indiquez un e-mail ou un téléphone.");
    if (password.size() < 6) return fail("Le mot de passe doit contenir au moins 6 caractères.");
    if (!e.isEmpty() && findUserBy(e.toStdString(), "") != 0) return fail("Cet e-mail est déjà utilisé.");
    if (!p.isEmpty() && findUserBy("", p.toStdString()) != 0) return fail("Ce numéro est déjà utilisé.");

    QString accountError;
    const int id = createAccount(n, e, p, makeHash(password), QString(),
                                 std::chrono::system_clock::now(), &accountError);
    if (id <= 0)
        return fail(accountError.isEmpty()
                        ? QStringLiteral("Création du compte impossible.")
                        : accountError);

    saveSessionUserId(id);
    setCurrentUser(id);  // le nouveau membre est connecté
    QVariantMap r = ok();
    r["userId"] = id;
    return r;
}

// ---------- Connexion ----------
// Même message d'erreur si l'identifiant n'existe pas ou si le mot de passe
// est faux : on ne révèle pas lequel des deux.
QVariantMap AccountBridge::login(const QString &identifier, const QString &password)
{
    const QString id = identifier.trimmed();
    const QString denied = QStringLiteral("Identifiants incorrects.");

    const int userId = findUserBy(id.toLower().toStdString(), id.toStdString());
    if (userId <= 0) return fail(denied);

    User user = User::tms.getByKey(userId);
    if (user.isNull() || !user.active.get()) return fail(denied);
    if (!verifyPassword(password, safeText(user.passwordHash)))
        return fail(denied);

    saveSessionUserId(userId);
    setCurrentUser(userId);
    QVariantMap r = ok();
    r["userId"] = userId;
    r["name"] = safeText(user.name);
    return r;
}

bool AccountBridge::restoreSession()
{
    QSettings settings;
    bool okId = false;
    const int storedId = settings.value(sessionUserIdKey(), 0).toInt(&okId);

    if (!okId || storedId <= 0) {
        saveSessionUserId(0);
        setCurrentUser(0);
        return false;
    }

    User user = User::tms.getByKey(storedId);
    if (user.isNull() || !user.active.get() || findProfileId(storedId) <= 0) {
        saveSessionUserId(0);
        setCurrentUser(0);
        return false;
    }

    setCurrentUser(storedId);
    return true;
}

void AccountBridge::logout()
{
    saveSessionUserId(0);
    setCurrentUser(0);
}

// ---------- Consultation du profil ----------
// Forme attendue par les écrans : id, name (nom affiché), bio, joinedAt (ms).
// Un profil privé cache sa bio et sa localisation aux autres membres ;
// e-mail, téléphone et réglages ne sont visibles que par le propriétaire.
QVariantMap AccountBridge::getProfile(int userId)
{
    if (userId <= 0) return QVariantMap();

    User user = User::tms.getByKey(userId);
    if (user.isNull() || !user.active.get()) return QVariantMap();

    const int profileId = findProfileId(userId);
    if (profileId <= 0) return QVariantMap();

    Profile profile = Profile::tms.getByKey(profileId);
    if (profile.isNull()) return QVariantMap();

    ProfileInfo info;
    info.displayName = safeText(profile.displayName);
    info.bio = safeText(profile.bio);
    info.avatarMediaId = safeRelationId(profile.avatarMedia);
    info.avatar = resolveAvatarPath(info.avatarMediaId, safeText(profile.avatar));
    info.location = safeText(profile.location);
    info.visibility = safeText(profile.visibility);

    const bool isOwner = (userId == m_currentUserId);
    const bool isPublic = info.visibility != "private";
    const QString created = safeText(user.createdAt);

    QVariantMap m;
    m["id"] = userId;
    m["isOwner"] = isOwner;
    m["name"] = info.displayName;
    m["avatar"] = info.avatar;
    m["avatarMediaId"] = info.avatarMediaId;
    m["joinedAt"] = toMs(created);
    m["joinedAtText"] = created;  // texte brut, pour vérifier le format de date
    m["bio"] = (isOwner || isPublic) ? info.bio : QString();
    m["location"] = (isOwner || isPublic) ? info.location : QString();
    if (isOwner) {
        m["accountName"] = safeText(user.name);
        m["email"] = safeText(user.email);
        m["phone"] = safeText(user.phone);
        m["visibility"] = info.visibility;
    }
    return m;
}

// ---------- Modification du profil ----------
// Pas de paramètre userId : on modifie TOUJOURS le profil de la personne
// connectée, donc personne ne peut modifier celui d'un autre.
QVariantMap AccountBridge::updateProfile(
    const QString &displayName,
    const QString &bio,
    const QString &location,
    const QString &avatar,
    const QString &visibility)
{
    if (m_currentUserId <= 0)
        return fail("Vous devez être connecté.");

    if (displayName.trimmed().isEmpty())
        return fail("Le nom affiché est obligatoire.");

    if (visibility != "public" && visibility != "private")
        return fail("Visibilité invalide.");

    const int profileId = findProfileId(m_currentUserId);

    if (profileId <= 0)
        return fail("Profil introuvable.");

    Profile profile = Profile::tms.getByKey(profileId);
    User owner = User::tms.getByKey(m_currentUserId);

    if (profile.isNull() || owner.isNull() || !owner.active.get())
        return fail("Profil ou utilisateur introuvable.");

    const QString requestedAvatar = avatar.trimmed();
    const int currentAvatarMediaId = safeRelationId(profile.avatarMedia);
    const QString currentAvatar = resolveAvatarPath(
        currentAvatarMediaId, safeText(profile.avatar));

    Media createdMedia;
    bool newMediaCreated = false;
    bool copiedNewFile = false;
    QString newStoredUrl;

    // Copie fichier éventuelle AVANT la transaction DB (le FS n'est pas
    // transactionnel). En cas d'échec DB, le fichier copié est supprimé
    // après rollback.
    if (!requestedAvatar.isEmpty() &&
        (requestedAvatar != currentAvatar ||
         currentAvatarMediaId <= 0)) {

        Ngoma::MediaStorage::StoredMedia stored;
        QString storageError;

        if (!Ngoma::MediaStorage::storeFile(
                requestedAvatar,
                m_currentUserId,
                true,
                stored,
                storageError,
                &copiedNewFile)) {
            return fail(storageError);
        }

        newStoredUrl = stored.storageUrl;

        createdMedia.owner = owner;
        createdMedia.fileName = stored.fileName.toStdString();
        createdMedia.storagePath = stored.storageUrl.toStdString();
        createdMedia.mimeType = stored.mimeType.toStdString();
        createdMedia.mediaType = stored.mediaType.toStdString();
        createdMedia.sizeBytes = static_cast<int>(stored.sizeBytes);
        createdMedia.createdAt = std::chrono::system_clock::now();
        newMediaCreated = true;
    }

    QString txError;
    ngoma::SqliteTransaction transaction(&txError);
    if (!transaction.isActive()) {
        if (copiedNewFile)
            QFile::remove(QUrl(newStoredUrl).toLocalFile());
        return fail(txError);
    }

    if (newMediaCreated) {
        if (!createdMedia.create()) {
            transaction.rollback();
            if (copiedNewFile)
                QFile::remove(QUrl(newStoredUrl).toLocalFile());
            return fail("Impossible de créer le média.");
        }

        profile.avatarMedia = createdMedia;
        profile.avatar = newStoredUrl.toStdString();
    }

    profile.displayName = displayName.trimmed().toStdString();
    profile.bio = bio.toStdString();
    profile.location = location.toStdString();
    profile.visibility = visibility.toStdString();
    profile.updatedAt = std::chrono::system_clock::now();

    if (!profile.update()) {
        transaction.rollback();
        if (copiedNewFile)
            QFile::remove(QUrl(newStoredUrl).toLocalFile());
        return fail("Modification du profil impossible.");
    }

    if (!transaction.commit()) {
        if (copiedNewFile)
            QFile::remove(QUrl(newStoredUrl).toLocalFile());
        return fail(txError);
    }

    emit profileUpdated(m_currentUserId);
    return ok();
}
// ---------- Recherche d'utilisateurs ----------
// Texte vide = tous les comptes actifs (sert aussi d'annuaire pour afficher
// le nom d'un auteur à partir de son identifiant).
QVariantList AccountBridge::searchUsers(const QString &text)
{
    const QString q = text.trimmed().toLower();
    const QHash<int, ProfileInfo> profiles = loadProfiles();

    QVariantList list;
    auto users = User::tms.all();
    for (auto &user : users) {
        if (!user.active.get()) continue;
        const int id = user.key().get();
        const ProfileInfo info = profiles.value(id);
        const QString accountName = safeText(user.name);
        const QString shown = info.displayName.isEmpty() ? accountName : info.displayName;

        if (!q.isEmpty() && !shown.toLower().contains(q) && !accountName.toLower().contains(q))
            continue;

        const bool visible = info.visibility != "private" || id == m_currentUserId;
        QVariantMap m;
        m["id"] = id;
        m["name"] = shown;
        m["bio"] = visible ? info.bio : QString();
        m["avatar"] = info.avatar;
        m["avatarMediaId"] = info.avatarMediaId;
        m["joinedAt"] = toMs(safeText(user.createdAt));
        list.append(m);
    }
    return list;
}

// ---------- Gestion du compte ----------
QVariantMap AccountBridge::changePassword(const QString &oldPassword, const QString &newPassword)
{
    if (m_currentUserId <= 0) return fail("Vous devez être connecté.");
    if (newPassword.size() < 6) return fail("Le mot de passe doit contenir au moins 6 caractères.");

    User user = User::tms.getByKey(m_currentUserId);
    if (user.isNull() || !user.active.get()) return fail("Compte introuvable ou désactivé.");
    if (!verifyPassword(oldPassword, safeText(user.passwordHash)))
        return fail("Mot de passe actuel incorrect.");

    user.passwordHash = makeHash(newPassword).toStdString();
    if (!user.update()) return fail("Modification impossible.");
    return ok();
}

// Désactivation = suppression logique (comme Message.deleted) : le compte
// disparaît des recherches et ne peut plus se connecter.
QVariantMap AccountBridge::deactivateAccount()
{
    if (m_currentUserId <= 0) return fail("Vous devez être connecté.");

    User user = User::tms.getByKey(m_currentUserId);
    if (user.isNull() || !user.active.get()) return fail("Compte introuvable ou désactivé.");

    user.active = false;
    if (!user.update()) return fail("Désactivation impossible.");

    saveSessionUserId(0);
    setCurrentUser(0);
    return ok();
}
