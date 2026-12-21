#ifndef MESSAGINGBRIDGE_HPP
#define MESSAGINGBRIDGE_HPP

#include <QObject>
#include <QString>
#include <QVariantList>

class MessagingBridge : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int currentUserId READ currentUserId NOTIFY currentUserChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)

public:
    explicit MessagingBridge(QObject *parent = nullptr);

    int currentUserId() const;
    QString lastError() const;

    void setCurrentUserId(int userId);

    Q_INVOKABLE QVariantList loadConversations();
    Q_INVOKABLE QVariantList loadMessages();

    Q_INVOKABLE int createConversation(const QString &title);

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

    Q_INVOKABLE bool leaveConversation(int conversationId);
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

    Q_INVOKABLE bool editMessage(int id, const QString &text);
    Q_INVOKABLE bool removeMessage(int id);
    Q_INVOKABLE bool reactMessage(int id, const QString &emoji);

    Q_INVOKABLE void markRead(int conversationId);
    Q_INVOKABLE void markUnread(int conversationId);
    Q_INVOKABLE void incrementUnread(int conversationId);
    Q_INVOKABLE void setConvFlag(int conversationId,
                                 const QString &column,
                                 bool value);

signals:
    void currentUserChanged();
    void lastErrorChanged();

private:
    int m_currentUserId = 0;
    QString m_lastError;

    void setError(const QString &message);
    void clearError();

    bool requireAuthenticatedUser();
    bool isConversationMember(int conversationId);
    int findMember(int conversationId, int userId);
    bool ensureMember(int conversationId, int userId);

    void migrateLegacyMessages();
};

#endif
