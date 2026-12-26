#include "PublicationsBridge.hpp"
#include "../models.h"
#include "../media/MediaStorage.hpp"
#include "../core/SqliteTransaction.hpp"

#include <QFile>
#include <QFileInfo>
#include <QUrl>
#include <QSet>
#include <QHash>

#include <algorithm>
#include <chrono>
#include <functional>
#include <vector>
#include <any>

namespace {
QString safeText(const BaseField &field)
{
    const std::any value = field.getValue();

    if (!value.has_value()) {
        return {};
    }

    const auto *text = std::any_cast<std::string>(&value);

    if (!text) {
        return {};
    }

    return QString::fromStdString(*text);
}
	int safeRelationId(const BaseField &field)
{
    const std::any value = field.getValue();

    if (!value.has_value()) {
        return 0;
    }

    const auto *id = std::any_cast<int>(&value);

    if (!id || *id <= 0) {
        return 0;
    }

    return *id;
}
QString userDisplayName(int userId)
{
    User user = User::tms.getByKey(userId);

    if (user.isNull()) {
        return QStringLiteral("Utilisateur");
    }

    const QString fallback = QString::fromStdString(user.name.get());

    auto profiles = Profile::tms.all();

    for (auto &profile : profiles) {
        if (profile.user.ref() == userId) {
            const QString display =
                QString::fromStdString(profile.displayName.get()).trimmed();

            if (!display.isEmpty()) {
                return display;
            }
        }
    }

    return fallback;
}

// Publications visibles : utilisateur connecté + membres de ses
// conversations individuelles directes.
QSet<int> visibleAuthorIds(int currentUserId)
{
    QSet<int> allowed;

    if (currentUserId <= 0)
        return allowed;

    allowed.insert(currentUserId);

    QHash<int, QSet<int>> membersByConversation;
    auto members = ConversationMember::tms.all();

    for (auto &member : members) {
        const int conversationId = safeRelationId(member.conversation);
        const int userId = safeRelationId(member.user);

        if (conversationId > 0 && userId > 0)
            membersByConversation[conversationId].insert(userId);
    }

    for (auto it = membersByConversation.cbegin();
         it != membersByConversation.cend(); ++it) {

        if (it.value().size() != 2 ||
            !it.value().contains(currentUserId))
            continue;

        Conversation conversation =
            Conversation::tms.getByKey(it.key());

        if (conversation.isNull())
            continue;

        if (safeText(conversation.type).trimmed().compare(
                QStringLiteral("direct"), Qt::CaseInsensitive) == 0) {
            allowed.unite(it.value());
        }
    }

    return allowed;
}

} // namespace

PublicationsBridge::PublicationsBridge(QObject *parent)
    : QObject(parent)
{
}

int PublicationsBridge::currentUserId() const
{
    return m_currentUserId;
}

QString PublicationsBridge::lastError() const
{
    return m_lastError;
}

void PublicationsBridge::setError(const QString &message)
{
    if (m_lastError == message) {
        return;
    }

    m_lastError = message;
    emit lastErrorChanged();
}

void PublicationsBridge::clearError()
{
    if (m_lastError.isEmpty()) {
        return;
    }

    m_lastError.clear();
    emit lastErrorChanged();
}

bool PublicationsBridge::requireAuthenticatedUser()
{
    if (m_currentUserId <= 0) {
        setError(QStringLiteral("Aucun utilisateur connecté."));
        return false;
    }

    User user = User::tms.getByKey(m_currentUserId);

    if (user.isNull() || !user.active.get()) {
        setError(QStringLiteral("Session invalide ou compte désactivé."));
        return false;
    }

    return true;
}

void PublicationsBridge::setCurrentUserId(int userId)
{
    clearError();

    if (userId <= 0) {
        m_currentUserId = 0;
        emit currentUserChanged();
        return;
    }

    User user = User::tms.getByKey(userId);

    if (user.isNull() || !user.active.get()) {
        m_currentUserId = 0;
        setError(QStringLiteral("Impossible d'ouvrir cette session."));
        emit currentUserChanged();
        return;
    }

    if (m_currentUserId != userId) {
        m_currentUserId = userId;
        emit currentUserChanged();
    }
}

// ============================================================
// SERIALISATION
// ============================================================
QVariantMap PublicationsBridge::serializePost(Post &post)
{
    const int id = post.key().get();
    const int authorId = post.author.ref();

    QVariantMap result;

    result["id"] = id;
    result["postId"] = id;
    result["authorId"] = authorId;
    result["userId"] = authorId;

    result["author"] = userDisplayName(authorId);
    result["caption"] = safeText(post.caption);

    // Chemin historique pour compatibilité.
    QString media = safeText(post.mediaPath);

    int mediaId = 0;
    QString mimeType;
    QString mediaType;

    // La relation Media est facultative.
    try {
        mediaId = post.media.ref();
    } catch (const std::bad_any_cast &) {
        mediaId = 0;
    }

    if (mediaId > 0) {
        Media storedMedia = Media::tms.getByKey(mediaId);

        if (!storedMedia.isNull()) {
            const QString storedPath = safeText(storedMedia.storagePath);

            if (!storedPath.isEmpty())
                media = storedPath;

            mimeType = safeText(storedMedia.mimeType);
            mediaType = safeText(storedMedia.mediaType);
        }
    }

    const QString localMediaPath =
        Ngoma::MediaStorage::localPathOf(media);
    const QFileInfo mediaInfo(localMediaPath);

    result["mediaPath"] = media;
    result["media"] = media;
    result["mediaId"] = mediaId;
    result["mimeType"] = mimeType;
    result["mediaType"] = mediaType;
    result["mediaExists"] =
        !media.isEmpty() && !localMediaPath.isEmpty() &&
        mediaInfo.exists() && mediaInfo.isFile() && mediaInfo.isReadable();

    // Date et état de modification.
    result["time"] = safeText(post.time);
    result["edited"] = post.edited.get();

    result["likeCount"] = likeCount(id);
    result["commentCount"] = commentCount(id);
    result["likedByMe"] = likedByCurrentUser(id);

    return result;
}
QVariantMap PublicationsBridge::serializeComment(Comment &comment)
{
    const int id = comment.key().get();
    const int authorId = comment.author.ref();

    QVariantMap result;

    result["id"] = id;
    result["commentId"] = id;
    result["postId"] = comment.post.ref();
    result["authorId"] = authorId;
    result["userId"] = authorId;

    result["author"] = userDisplayName(authorId);
    result["text"] = safeText(comment.text);
    result["time"] = safeText(comment.time);
    result["parentId"] = safeRelationId(comment.parent);
    result["edited"] = comment.edited.get();
    result["deleted"] = comment.deleted.get();

    result["likeCount"] = commentLikeCount(id);
    result["likes"] = commentLikeCount(id);

    const bool liked = commentLikedByCurrentUser(id);

    result["liked"] = liked;
    result["likedByMe"] = liked;

    return result;
}

// ============================================================
// PUBLICATIONS : LECTURE
// ============================================================

QVariantList PublicationsBridge::feed()
{
    QVariantList result;

    if (!requireAuthenticatedUser())
        return result;

    const QSet<int> allowedAuthors =
        visibleAuthorIds(m_currentUserId);

    auto posts = Post::tms.all();

    for (auto &post : posts) {
        if (!post.isNull() &&
            allowedAuthors.contains(post.author.ref())) {
            result.append(serializePost(post));
        }
    }

    std::sort(
        result.begin(),
        result.end(),
        [](const QVariant &a, const QVariant &b) {
            return a.toMap().value("time").toString()
                 > b.toMap().value("time").toString();
        }
    );

    return result;
}
QVariantList PublicationsBridge::postsByUser(int userId)
{
    QVariantList result;

    if (userId <= 0) {
        return result;
    }

    const QVariantList allPosts = feed();

    for (const QVariant &entry : allPosts) {
        const QVariantMap post = entry.toMap();

        if (post.value("authorId").toInt() == userId) {
            result.append(post);
        }
    }

    return result;
}
QVariantMap PublicationsBridge::postById(int postId)
{
    if (!requireAuthenticatedUser())
        return {};

    Post post = Post::tms.getByKey(postId);

    if (post.isNull()) {
        setError(QStringLiteral("Publication introuvable."));
        return {};
    }

    const QSet<int> allowedAuthors =
        visibleAuthorIds(m_currentUserId);

    if (!allowedAuthors.contains(post.author.ref())) {
        setError(QStringLiteral("Publication inaccessible."));
        return {};
    }

    clearError();
    return serializePost(post);
}

// ============================================================
// PUBLICATIONS : CREATION
// ============================================================
bool PublicationsBridge::publishPost(
    const QString &caption,
    const QString &mediaPath)
{
    clearError();

    if (!requireAuthenticatedUser())
        return false;

    if (caption.trimmed().isEmpty() && mediaPath.trimmed().isEmpty()) {
        setError(QStringLiteral(
            "Une publication doit contenir du texte ou un média."));
        return false;
    }

    User author = User::tms.getByKey(m_currentUserId);

    if (author.isNull()) {
        setError(QStringLiteral("Auteur introuvable."));
        return false;
    }

    QString copiedFilePath;
    bool copiedNewFile = false;
    QString txError;

    try {
        ngoma::SqliteTransaction transaction(&txError);
        if (!transaction.isActive()) {
            setError(txError);
            return false;
        }

        const auto rollbackAndFail = [&](const QString &message) -> bool {
            transaction.rollback();
            // Compensation limitée au fichier créé par cette opération :
            // jamais le fichier source ni un fichier préexistant/partagé.
            if (copiedNewFile && !copiedFilePath.isEmpty())
                QFile::remove(copiedFilePath);
            setError(message);
            return false;
        };

        Post post;
        post.author = author;
        post.caption = caption.trimmed().toStdString();
        post.time = std::chrono::system_clock::now();
        post.edited = false;

        if (!mediaPath.trimmed().isEmpty()) {
            Ngoma::MediaStorage::StoredMedia stored;
            QString storageError;

            if (!Ngoma::MediaStorage::storeFile(
                    mediaPath,
                    m_currentUserId,
                    false,
                    stored,
                    storageError,
                    &copiedNewFile)) {
                return rollbackAndFail(storageError);
            }

            copiedFilePath =
                Ngoma::MediaStorage::localPathOf(stored.storageUrl);

            Media createdMedia;
            createdMedia.owner = author;
            createdMedia.fileName = stored.fileName.toStdString();
            createdMedia.storagePath = stored.storageUrl.toStdString();
            createdMedia.mimeType = stored.mimeType.toStdString();
            createdMedia.mediaType = stored.mediaType.toStdString();
            createdMedia.sizeBytes = static_cast<int>(stored.sizeBytes);
            createdMedia.createdAt = std::chrono::system_clock::now();

            if (createdMedia.create() <= 0)
                return rollbackAndFail(
                    QStringLiteral("Impossible de créer le média."));

            post.media = createdMedia;

            // Compatibilité avec les anciennes versions de NGoma.
            post.mediaPath = stored.storageUrl.toStdString();
        }

        if (post.create() <= 0)
            return rollbackAndFail(
                QStringLiteral("Échec de la création de la publication."));

        if (!transaction.commit()) {
            if (copiedNewFile && !copiedFilePath.isEmpty())
                QFile::remove(copiedFilePath);
            setError(txError.isEmpty()
                         ? QStringLiteral("Échec de la création de la publication.")
                         : txError);
            return false;
        }

        emit postsChanged();
        return true;
    } catch (const std::exception &e) {
        if (copiedNewFile && !copiedFilePath.isEmpty())
            QFile::remove(copiedFilePath);
        setError(txError.isEmpty()
                     ? QString::fromUtf8(e.what())
                     : txError + QStringLiteral(" (") +
                           QString::fromUtf8(e.what()) + QStringLiteral(")"));
        return false;
    } catch (...) {
        if (copiedNewFile && !copiedFilePath.isEmpty())
            QFile::remove(copiedFilePath);
        setError(txError.isEmpty()
                     ? QStringLiteral("Échec de la création de la publication.")
                     : txError);
        return false;
    }
}
// ============================================================
// PUBLICATIONS : MODIFICATION
// ============================================================
bool PublicationsBridge::editPost(
    int postId,
    const QString &caption,
    const QString &mediaPath)
{
    clearError();

    if (!requireAuthenticatedUser())
        return false;

    Post post = Post::tms.getByKey(postId);

    if (post.isNull()) {
        setError(QStringLiteral("Publication introuvable."));
        return false;
    }

    if (post.author.ref() != m_currentUserId) {
        setError(QStringLiteral(
            "Seul l'auteur peut modifier cette publication."));
        return false;
    }

    if (caption.trimmed().isEmpty() &&
        mediaPath.trimmed().isEmpty()) {
        setError(QStringLiteral("La publication ne peut pas être vide."));
        return false;
    }

    // Lecture sécurisée de la relation facultative.
    int currentMediaId = 0;

    try {
        currentMediaId = post.media.ref();
    } catch (const std::bad_any_cast &) {
        currentMediaId = 0;
    }

    const QString oldPath = safeText(post.mediaPath);
    const QString requestedPath = mediaPath.trimmed();

    QString copiedFilePath;
    bool copiedNewFile = false;
    QString txError;

    try {
        ngoma::SqliteTransaction transaction(&txError);
        if (!transaction.isActive()) {
            setError(txError);
            return false;
        }

        const auto rollbackAndFail = [&](const QString &message) -> bool {
            transaction.rollback();
            // Compensation limitée au fichier créé par cette opération :
            // jamais le fichier source ni un fichier préexistant/partagé.
            if (copiedNewFile && !copiedFilePath.isEmpty())
                QFile::remove(copiedFilePath);
            setError(message);
            return false;
        };

        // Créer un nouveau média uniquement si nécessaire.
        if (!requestedPath.isEmpty() &&
            (requestedPath != oldPath || currentMediaId <= 0)) {

            Ngoma::MediaStorage::StoredMedia stored;
            QString storageError;

            if (!Ngoma::MediaStorage::storeFile(
                    requestedPath,
                    m_currentUserId,
                    false,
                    stored,
                    storageError,
                    &copiedNewFile)) {
                return rollbackAndFail(storageError);
            }

            copiedFilePath =
                Ngoma::MediaStorage::localPathOf(stored.storageUrl);

            User author = User::tms.getByKey(m_currentUserId);

            if (author.isNull())
                return rollbackAndFail(QStringLiteral("Auteur introuvable."));

            Media createdMedia;
            createdMedia.owner = author;
            createdMedia.fileName = stored.fileName.toStdString();
            createdMedia.storagePath = stored.storageUrl.toStdString();
            createdMedia.mimeType = stored.mimeType.toStdString();
            createdMedia.mediaType = stored.mediaType.toStdString();
            createdMedia.sizeBytes = static_cast<int>(stored.sizeBytes);
            createdMedia.createdAt = std::chrono::system_clock::now();

            if (createdMedia.create() <= 0)
                return rollbackAndFail(
                    QStringLiteral("Impossible de créer le média."));

            post.media = createdMedia;
            post.mediaPath = stored.storageUrl.toStdString();
        }

        post.caption = caption.trimmed().toStdString();
        post.time = std::chrono::system_clock::now();
        post.edited = true;

        if (post.update() <= 0)
            return rollbackAndFail(QStringLiteral("Échec de la modification."));

        if (!transaction.commit()) {
            if (copiedNewFile && !copiedFilePath.isEmpty())
                QFile::remove(copiedFilePath);
            setError(txError.isEmpty()
                         ? QStringLiteral("Échec de la modification.")
                         : txError);
            return false;
        }

        emit postsChanged();
        return true;
    } catch (const std::exception &e) {
        if (copiedNewFile && !copiedFilePath.isEmpty())
            QFile::remove(copiedFilePath);
        setError(txError.isEmpty()
                     ? QString::fromUtf8(e.what())
                     : txError + QStringLiteral(" (") +
                           QString::fromUtf8(e.what()) + QStringLiteral(")"));
        return false;
    } catch (...) {
        if (copiedNewFile && !copiedFilePath.isEmpty())
            QFile::remove(copiedFilePath);
        setError(txError.isEmpty()
                     ? QStringLiteral("Échec de la modification.")
                     : txError);
        return false;
    }
}

// ============================================================
// PUBLICATIONS : SUPPRESSION
// ============================================================

bool PublicationsBridge::removePost(int postId)
{
    clearError();

    if (!requireAuthenticatedUser()) {
        return false;
    }

    Post post = Post::tms.getByKey(postId);

    if (post.isNull()) {
        setError(QStringLiteral("Publication introuvable."));
        return false;
    }

    if (post.author.ref() != m_currentUserId) {
        setError(QStringLiteral("Seul l'auteur peut supprimer cette publication."));
        return false;
    }

    QString txError;
    ngoma::SqliteTransaction transaction(&txError);
    if (!transaction.isActive()) {
        setError(txError);
        return false;
    }

    try {
        // Supprimer les commentaires et leurs interactions.
        auto comments = Comment::tms.all();
        std::vector<int> commentIds;

        for (auto &comment : comments) {
            if (comment.post.ref() == postId) {
                commentIds.push_back(comment.key().get());
            }
        }

        for (int commentId : commentIds) {
            if (!deleteCommentTree(commentId)) {
                transaction.rollback();
                setError(QStringLiteral("Impossible de supprimer les commentaires associés."));
                return false;
            }
        }

        // Supprimer les likes de la publication.
        auto likes = PostLike::tms.all();

        for (auto &like : likes) {
            if (like.post.ref() == postId) {
                if (!like.del()) {
                    transaction.rollback();
                    setError(QStringLiteral("Impossible de supprimer les likes."));
                    return false;
                }
            }
        }

        // Supprimer la publication.
        Post freshPost = Post::tms.getByKey(postId);

        if (freshPost.isNull() || !freshPost.del()) {
            transaction.rollback();
            setError(QStringLiteral("Échec de la suppression de la publication."));
            return false;
        }

        if (!transaction.commit()) {
            setError(txError);
            return false;
        }
    } catch (const std::exception &e) {
        transaction.rollback();
        setError(QString::fromUtf8(e.what()));
        return false;
    } catch (...) {
        transaction.rollback();
        setError(txError.isEmpty()
                     ? QStringLiteral("Échec de la suppression de la publication.")
                     : txError);
        return false;
    }

    emit postsChanged();
    emit commentsChanged();

    return true;
}

// ============================================================
// COMMENTAIRES : LECTURE
// ============================================================

QVariantList PublicationsBridge::commentsOf(int postId)
{
    QVariantList result;

    auto comments = Comment::tms.all();

    for (auto &comment : comments) {
        if (comment.post.ref() == postId &&
            !comment.deleted.get()) {
            result.append(serializeComment(comment));
        }
    }

    std::sort(
        result.begin(),
        result.end(),
        [](const QVariant &a, const QVariant &b) {
            return a.toMap().value("time").toString()
                 < b.toMap().value("time").toString();
        }
    );

    return result;
}

int PublicationsBridge::commentCount(int postId)
{
    int count = 0;
    auto comments = Comment::tms.all();

    for (auto &comment : comments) {
        if (comment.post.ref() == postId &&
            !comment.deleted.get()) {
            ++count;
        }
    }

    return count;
}

// ============================================================
// COMMENTAIRES : CREATION
// ============================================================

bool PublicationsBridge::addComment(
    int postId,
    const QString &text,
    int parentId)
{
    clearError();

    if (!requireAuthenticatedUser()) {
        return false;
    }

    if (text.trimmed().isEmpty()) {
        setError(QStringLiteral("Le commentaire ne peut pas être vide."));
        return false;
    }

    Post post = Post::tms.getByKey(postId);

    if (post.isNull()) {
        setError(QStringLiteral("Publication introuvable."));
        return false;
    }

    User author = User::tms.getByKey(m_currentUserId);

    Comment comment;

    comment.post = post;
    comment.author = author;

    if (parentId > 0) {
        Comment parent = Comment::tms.getByKey(parentId);

        if (parent.isNull() ||
            parent.post.ref() != postId ||
            parent.deleted.get()) {
            setError(QStringLiteral("Commentaire parent invalide."));
            return false;
        }

        comment.parent = parent;
    }

    comment.text = text.trimmed().toStdString();
    comment.time = std::chrono::system_clock::now();
    comment.edited = false;
    comment.deleted = false;

    if (!comment.create()) {
        setError(QStringLiteral("Échec de la création du commentaire."));
        return false;
    }

    emit commentsChanged();
    emit postsChanged();

    return true;
}

// ============================================================
// COMMENTAIRES : MODIFICATION
// ============================================================

bool PublicationsBridge::editComment(
    int commentId,
    const QString &text)
{
    clearError();

    if (!requireAuthenticatedUser()) {
        return false;
    }

    if (text.trimmed().isEmpty()) {
        setError(QStringLiteral("Le commentaire ne peut pas être vide."));
        return false;
    }

    Comment comment = Comment::tms.getByKey(commentId);

    if (comment.isNull() || comment.deleted.get()) {
        setError(QStringLiteral("Commentaire introuvable."));
        return false;
    }

    if (comment.author.ref() != m_currentUserId) {
        setError(QStringLiteral("Seul l'auteur peut modifier ce commentaire."));
        return false;
    }

    comment.text = text.trimmed().toStdString();
    comment.time = std::chrono::system_clock::now();
    comment.edited = true;

    if (!comment.update()) {
        setError(QStringLiteral("Échec de la modification du commentaire."));
        return false;
    }

    emit commentsChanged();
    return true;
}

// ============================================================
// COMMENTAIRES : SUPPRESSION LOGIQUE
// ============================================================

bool PublicationsBridge::removeComment(int commentId)
{
    clearError();

    if (!requireAuthenticatedUser()) {
        return false;
    }

    Comment comment = Comment::tms.getByKey(commentId);

    if (comment.isNull() || comment.deleted.get()) {
        setError(QStringLiteral("Commentaire introuvable."));
        return false;
    }

    if (comment.author.ref() != m_currentUserId) {
        setError(QStringLiteral("Seul l'auteur peut supprimer ce commentaire."));
        return false;
    }

    // On conserve le commentaire pour ne pas casser les réponses.
    comment.text = "";
    comment.deleted = true;
    comment.time = std::chrono::system_clock::now();

    if (!comment.update()) {
        setError(QStringLiteral("Échec de la suppression du commentaire."));
        return false;
    }

    emit commentsChanged();
    emit postsChanged();

    return true;
}

// ============================================================
// SUPPRESSION D'UN ARBRE DE COMMENTAIRES
// ============================================================

bool PublicationsBridge::deleteCommentTree(int commentId)
{
    QSet<int> visited;
    std::vector<int> orderedIds;

    std::function<void(int)> collect = [&](int id) {
        if (visited.contains(id)) {
            return;
        }

        Comment current = Comment::tms.getByKey(id);

        if (current.isNull()) {
            return;
        }

        visited.insert(id);
        orderedIds.push_back(id);

        auto allComments = Comment::tms.all();

        for (auto &child : allComments) {
            if (safeRelationId(child.parent) == id) {
                collect(child.key().get());
            }
        }
    };

    collect(commentId);

    // Les enfants sont supprimés avant leurs parents.
    for (auto it = orderedIds.rbegin();
         it != orderedIds.rend();
         ++it) {

        const int id = *it;

        auto likes = CommentLike::tms.all();

        for (auto &like : likes) {
            if (like.comment.ref() == id && !like.del()) {
                return false;
            }
        }

        Comment comment = Comment::tms.getByKey(id);

        if (!comment.isNull() && !comment.del()) {
            return false;
        }
    }

    return true;
}

// ============================================================
// LIKES : PUBLICATIONS
// ============================================================

int PublicationsBridge::likeCount(int postId)
{
    int count = 0;
    auto likes = PostLike::tms.all();

    for (auto &like : likes) {
        if (like.post.ref() == postId) {
            ++count;
        }
    }

    return count;
}

bool PublicationsBridge::likedByCurrentUser(int postId)
{
    if (m_currentUserId <= 0) {
        return false;
    }

    auto likes = PostLike::tms.all();

    for (auto &like : likes) {
        if (like.post.ref() == postId &&
            like.user.ref() == m_currentUserId) {
            return true;
        }
    }

    return false;
}

bool PublicationsBridge::toggleLike(int postId)
{
    clearError();

    if (!requireAuthenticatedUser()) {
        return false;
    }

    Post post = Post::tms.getByKey(postId);

    if (post.isNull()) {
        setError(QStringLiteral("Publication introuvable."));
        return false;
    }

    bool alreadyLiked = false;
    auto likes = PostLike::tms.all();

    for (auto &like : likes) {
        if (like.post.ref() == postId &&
            like.user.ref() == m_currentUserId) {

            alreadyLiked = true;

            if (!like.del()) {
                setError(QStringLiteral("Impossible de retirer le like."));
                return false;
            }
        }
    }

    if (!alreadyLiked) {
        User user = User::tms.getByKey(m_currentUserId);

        PostLike like;
        like.post = post;
        like.user = user;
        like.time = std::chrono::system_clock::now();

        if (!like.create()) {
            setError(QStringLiteral("Impossible d'ajouter le like."));
            return false;
        }
    }

    emit postsChanged();

    // true = liké ; false = retiré.
    return !alreadyLiked;
}

// ============================================================
// LIKES : COMMENTAIRES
// ============================================================

int PublicationsBridge::commentLikeCount(int commentId)
{
    int count = 0;
    auto likes = CommentLike::tms.all();

    for (auto &like : likes) {
        if (like.comment.ref() == commentId) {
            ++count;
        }
    }

    return count;
}

bool PublicationsBridge::commentLikedByCurrentUser(int commentId)
{
    if (m_currentUserId <= 0) {
        return false;
    }

    auto likes = CommentLike::tms.all();

    for (auto &like : likes) {
        if (like.comment.ref() == commentId &&
            like.user.ref() == m_currentUserId) {
            return true;
        }
    }

    return false;
}

bool PublicationsBridge::toggleCommentLike(int commentId)
{
    clearError();

    if (!requireAuthenticatedUser()) {
        return false;
    }

    Comment comment = Comment::tms.getByKey(commentId);

    if (comment.isNull() || comment.deleted.get()) {
        setError(QStringLiteral("Commentaire introuvable."));
        return false;
    }

    bool alreadyLiked = false;
    auto likes = CommentLike::tms.all();

    for (auto &like : likes) {
        if (like.comment.ref() == commentId &&
            like.user.ref() == m_currentUserId) {

            alreadyLiked = true;

            if (!like.del()) {
                setError(QStringLiteral("Impossible de retirer le like."));
                return false;
            }
        }
    }

    if (!alreadyLiked) {
        User user = User::tms.getByKey(m_currentUserId);

        CommentLike like;
        like.comment = comment;
        like.user = user;
        like.time = std::chrono::system_clock::now();

        if (!like.create()) {
            setError(QStringLiteral("Impossible d'ajouter le like."));
            return false;
        }
    }

    emit commentsChanged();

    return !alreadyLiked;
}
