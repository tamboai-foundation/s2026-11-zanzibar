#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

class Post;
class Comment;

class PublicationsBridge : public QObject
{
    Q_OBJECT

    Q_PROPERTY(int currentUserId READ currentUserId NOTIFY currentUserChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)

public:
    explicit PublicationsBridge(QObject *parent = nullptr);

    int currentUserId() const;
    QString lastError() const;

    // À appeler après une authentification réussie.
    void setCurrentUserId(int userId);
    // Publications
    Q_INVOKABLE QVariantList feed();
    Q_INVOKABLE QVariantList postsByUser(int userId);
    Q_INVOKABLE QVariantMap postById(int postId);
    Q_INVOKABLE bool publishPost(const QString &caption,
                                 const QString &mediaPath);
    Q_INVOKABLE bool editPost(int postId,
                              const QString &caption,
                              const QString &mediaPath);
    Q_INVOKABLE bool removePost(int postId);

    // Commentaires
    Q_INVOKABLE QVariantList commentsOf(int postId);
    Q_INVOKABLE int commentCount(int postId);
    Q_INVOKABLE bool addComment(int postId,
                                const QString &text,
                                int parentId = 0);
    Q_INVOKABLE bool editComment(int commentId, const QString &text);
    Q_INVOKABLE bool removeComment(int commentId);

    // Interactions
    Q_INVOKABLE bool toggleLike(int postId);
    Q_INVOKABLE bool toggleCommentLike(int commentId);
    Q_INVOKABLE int likeCount(int postId);
    Q_INVOKABLE int commentLikeCount(int commentId);
    Q_INVOKABLE bool likedByCurrentUser(int postId);
    Q_INVOKABLE bool commentLikedByCurrentUser(int commentId);

signals:
    void currentUserChanged();
    void lastErrorChanged();
    void postsChanged();
    void commentsChanged();

private:
    int m_currentUserId = 0;
    QString m_lastError;

    void setError(const QString &message);
    void clearError();
    bool requireAuthenticatedUser();

    QVariantMap serializePost(Post &post);
    QVariantMap serializeComment(Comment &comment);

    bool deleteCommentTree(int commentId);
};
