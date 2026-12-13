#ifndef MODELS_H
#define MODELS_H

#include <QObject>
#include <model/TModel.hpp>

// Modèle historique conservé pour compatibilité.
class Note : public TModel<Note> {
    TM_SCHEMA(Note, "ngoma.models", TF(title), TF(content))
    TextField title;
    TextField content;
};

// MODULE 1 : UTILISATEURS

class User : public TModel<User> {
    TM_SCHEMA(User, "ngoma.models",
              TF(name), TF(email), TF(phone), TF(passwordHash),
              TF(createdAt), TF(active))
    TextField name;
    TextField email;
    TextField phone;
    TextField passwordHash;
    TimeField createdAt;
    BoolField active;
};

class Profile : public TModel<Profile> {
    TM_SCHEMA(Profile, "ngoma.models",
              TF(userId), TF(displayName), TF(bio), TF(avatar),
              TF(location), TF(visibility), TF(updatedAt))
    IntField userId;
    TextField displayName;
    TextField bio;
    TextField avatar;
    TextField location;
    TextField visibility;
    TimeField updatedAt;
};

// MODULE 2 : CONVERSATIONS ET MESSAGES

class Conversation : public TModel<Conversation> {
    TM_SCHEMA(Conversation, "ngoma.models",
              TF(title), TF(createdAt), TF(updatedAt))
    TextField title;
    TimeField createdAt;
    TimeField updatedAt;
};

class ConversationMember : public TModel<ConversationMember> {
    TM_SCHEMA(ConversationMember, "ngoma.models",
              TF(conversationId), TF(userId), TF(joinedAt),
              TF(lastReadAt), TF(unread), TF(pinned),
              TF(muted), TF(archived))
    IntField conversationId;
    IntField userId;
    TimeField joinedAt;
    TimeField lastReadAt;
    IntField unread;
    BoolField pinned;
    BoolField muted;
    BoolField archived;
};

class Message : public TModel<Message> {
    TM_SCHEMA(Message, "ngoma.models",
              TF(conversationId), TF(authorId), TF(text), TF(time),
              TF(edited), TF(deleted), TF(replyToId), TF(reactions))
    IntField conversationId;
    IntField authorId;
    TextField text;
    TimeField time;
    BoolField edited;
    BoolField deleted;
    IntField replyToId;
    TextField reactions;
};

// MODULE 3 : PUBLICATIONS ET INTERACTIONS

class Post : public TModel<Post> {
    TM_SCHEMA(Post, "ngoma.models",
              TF(authorId), TF(caption), TF(mediaPath),
              TF(time), TF(edited))
    IntField authorId;
    TextField caption;
    TextField mediaPath;
    TimeField time;
    BoolField edited;
};

class Comment : public TModel<Comment> {
    TM_SCHEMA(Comment, "ngoma.models",
              TF(postId), TF(authorId), TF(parentId),
              TF(text), TF(time), TF(edited), TF(deleted))
    IntField postId;
    IntField authorId;
    IntField parentId;
    TextField text;
    TimeField time;
    BoolField edited;
    BoolField deleted;
};

class PostLike : public TModel<PostLike> {
    TM_SCHEMA(PostLike, "ngoma.models",
              TF(postId), TF(userId), TF(time))
    IntField postId;
    IntField userId;
    TimeField time;
};

class CommentLike : public TModel<CommentLike> {
    TM_SCHEMA(CommentLike, "ngoma.models",
              TF(commentId), TF(userId), TF(time))
    IntField commentId;
    IntField userId;
    TimeField time;
};

constexpr int NGOMA_DB_VERSION = 5;

void initTModeler();

#endif
