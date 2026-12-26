#ifndef MESSAGINGBRIDGE_HPP
#define MESSAGINGBRIDGE_HPP

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QSqlDatabase>
#include <QSet>

class QTimer;
class QLockFile;

class MessagingBridge : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int currentUserId READ currentUserId NOTIFY currentUserChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)

public:
    explicit MessagingBridge(QObject *parent = nullptr,
                             const QString &databasePath = QString());
    ~MessagingBridge() override;

    int currentUserId() const;
    QString lastError() const;

    void setCurrentUserId(int userId);

    Q_INVOKABLE QVariantList loadConversations();
    Q_INVOKABLE QVariantList loadMessages();
    Q_INVOKABLE QVariantList searchMessages(const QString &query);

    Q_INVOKABLE int createConversation(const QString &title);
    Q_INVOKABLE int createDirectConversation(int targetUserId);

    // Groupes et canaux
    Q_INVOKABLE int createGroup(
        const QString &name,
        const QString &description,
        const QVariantList &memberIds);

    Q_INVOKABLE int createChannel(
        const QString &name,
        const QString &description,
        bool isPublic);

    Q_INVOKABLE QVariantList groupMembers(int conversationId);

    Q_INVOKABLE bool addConversationMember(
        int conversationId, int userId);

    Q_INVOKABLE bool removeConversationMember(
        int conversationId, int userId);

    Q_INVOKABLE bool setMemberRole(
        int conversationId, int userId, const QString &role);

    Q_INVOKABLE bool transferOwnership(
        int conversationId, int newOwnerId);

    Q_INVOKABLE bool leaveConversation(int conversationId);
    Q_INVOKABLE bool removeConversationFromMyList(int conversationId);
    Q_INVOKABLE bool deleteConversation(int conversationId);

    Q_INVOKABLE int joinByInvite(const QString &inviteCode);

    Q_INVOKABLE bool updateConversationInfo(
        int conversationId,
        const QString &name,
        const QString &description,
        bool onlyAdminsCanPost);

    Q_INVOKABLE bool addMessage(int conversationId,
                                int authorId,
                                const QString &text,
                                int replyToId = 0);

    Q_INVOKABLE int sendAttachment(int conversationId,
                                   const QString &filePath,
                                   const QString &caption = QString());

    Q_INVOKABLE bool editMessage(int id, const QString &text);
    Q_INVOKABLE bool removeMessage(int id);
    Q_INVOKABLE bool reactMessage(int id, const QString &emoji);

    Q_INVOKABLE bool markRead(int conversationId);
    Q_INVOKABLE bool markUnread(int conversationId);
    Q_INVOKABLE bool incrementUnread(int conversationId);
    Q_INVOKABLE bool setConvFlag(int conversationId,
                                 const QString &column,
                                 bool value);

signals:
    void currentUserChanged();
    void lastErrorChanged();
    void conversationsChanged();
    void messagesChanged();

private:
    int m_currentUserId = 0;
    QString m_lastError;
    QSqlDatabase m_watchDatabase;
    QTimer *m_watchTimer = nullptr;
    QTimer *m_presenceTimer = nullptr;
    QLockFile *m_presenceLock = nullptr;
    QString m_presenceDirectory;
    QSet<int> m_lastOnlineUsers;
    QString m_watchConnectionName;
    qint64 m_lastDataVersion = -1;

    void startDatabaseWatcher(const QString &databasePath);
    bool readDatabaseVersion(qint64 *version);
    void synchronizeDatabaseVersion();
    void checkDatabaseChanges();
    void updatePresenceSession();
    bool isUserOnline(int userId) const;
    QSet<int> onlinePeerUsers() const;
    void checkPresenceChanges();

    void setError(const QString &message);
    void clearError();

    bool requireAuthenticatedUser();
    bool isConversationMember(int conversationId);
    int findMember(int conversationId, int userId);
    bool ensureMember(int conversationId, int userId);

    void migrateLegacyMessages();
};

#endif
