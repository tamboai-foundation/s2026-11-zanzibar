#ifndef MODELS_H
#define MODELS_H

#include <QObject>
#include <model/TModel.hpp>

// ============================================================
// NGoma - Module 1 : System Information
// Package commun : ngoma.models
// ============================================================

// ------------------------------------------------------------
// 1. USER
// ------------------------------------------------------------

class User : public TModel<User> {
    TM_SCHEMA(User, "ngoma.models",
              TF(name),
              TF(identifier),
              TF(bio),
              TF(avatar),
              TF(createdAt),
              TF(updatedAt))

    TextField name;
    TextField identifier;
    TextField bio;
    TextField avatar;

    TimeField createdAt;
    TimeField updatedAt;
};

// ------------------------------------------------------------
// 2. CONVERSATION
// ------------------------------------------------------------

class Conversation : public TModel<Conversation> {
    TM_SCHEMA(Conversation, "ngoma.models",
              TF(title),
              TF(createdAt),
              TF(updatedAt))

    TextField title;

    TimeField createdAt;
    TimeField updatedAt;
};

// ------------------------------------------------------------
// 3. CONVERSATION PARTICIPANT
// ------------------------------------------------------------

class ConversationParticipant : public TModel<ConversationParticipant> {
    TM_SCHEMA(ConversationParticipant, "ngoma.models",
              TF(user),
              TF(conversation),
              TF(isPinned),
              TF(isMuted),
              TF(isArchived),
              TF(unreadCount),
              TF(lastReadAt))

    ModelField<User> user;
    ModelField<Conversation> conversation;

    BoolField isPinned;
    BoolField isMuted;
    BoolField isArchived;

    IntField unreadCount;

    TimeField lastReadAt;
};

// ------------------------------------------------------------
// 4. MESSAGE
// ------------------------------------------------------------

class Message : public TModel<Message> {
    TM_SCHEMA(Message, "ngoma.models",
              TF(conversation),
              TF(author),
              TF(text),
              TF(createdAt),
              TF(updatedAt),
              TF(isEdited),
              TF(isDeleted),
              TF(replyTo))

    ModelField<Conversation> conversation;
    ModelField<User> author;

    TextField text;

    TimeField createdAt;
    TimeField updatedAt;

    BoolField isEdited;
    BoolField isDeleted;

    ModelField<Message> replyTo;
};

// ------------------------------------------------------------
// 5. MESSAGE REACTION
// ------------------------------------------------------------

class MessageReaction : public TModel<MessageReaction> {
    TM_SCHEMA(MessageReaction, "ngoma.models",
              TF(message),
              TF(user),
              TF(emoji),
              TF(createdAt))

    ModelField<Message> message;
    ModelField<User> user;

    TextField emoji;

    TimeField createdAt;
};

// ------------------------------------------------------------
// 6. PUBLICATION
// ------------------------------------------------------------

class Publication : public TModel<Publication> {
    TM_SCHEMA(Publication, "ngoma.models",
              TF(author),
              TF(caption),
              TF(mediaPath),
              TF(createdAt),
              TF(updatedAt),
              TF(isEdited),
              TF(isDeleted))

    ModelField<User> author;

    TextField caption;
    TextField mediaPath;

    TimeField createdAt;
    TimeField updatedAt;

    BoolField isEdited;
    BoolField isDeleted;
};

// ------------------------------------------------------------
// 7. PUBLICATION LIKE
// ------------------------------------------------------------

class PublicationLike : public TModel<PublicationLike> {
    TM_SCHEMA(PublicationLike, "ngoma.models",
              TF(publication),
              TF(user),
              TF(createdAt))

    ModelField<Publication> publication;
    ModelField<User> user;

    TimeField createdAt;
};

// ------------------------------------------------------------
// 8. COMMENT
// ------------------------------------------------------------

class Comment : public TModel<Comment> {
    TM_SCHEMA(Comment, "ngoma.models",
              TF(publication),
              TF(author),
              TF(parentComment),
              TF(text),
              TF(createdAt),
              TF(updatedAt),
              TF(isEdited),
              TF(isDeleted))

    ModelField<Publication> publication;
    ModelField<User> author;
    ModelField<Comment> parentComment;

    TextField text;

    TimeField createdAt;
    TimeField updatedAt;

    BoolField isEdited;
    BoolField isDeleted;
};

// ------------------------------------------------------------
// 9. COMMENT LIKE
// ------------------------------------------------------------

class CommentLike : public TModel<CommentLike> {
    TM_SCHEMA(CommentLike, "ngoma.models",
              TF(comment),
              TF(user),
              TF(createdAt))

    ModelField<Comment> comment;
    ModelField<User> user;

    TimeField createdAt;
};

// ------------------------------------------------------------
// DATABASE VERSION
// ------------------------------------------------------------

constexpr int NGOMA_DB_VERSION = 2;

void initTModeler();

#endif // MODELS_H
