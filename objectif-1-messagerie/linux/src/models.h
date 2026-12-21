#ifndef MODELS_H
#define MODELS_H

#include <QObject>
#include <model/TModel.hpp>

// TModeler C++ (Eclipse) : mêmes packages qu'en Kotlin (ai.tambo.tmodeler.*)
using namespace ai::tambo::tmodeler;

// Schema local : conserve le package pour les références ModelField.
#define NGOMA_SCHEMA(CLASSNAME, PACKAGE, ...) \
private: \
    Tclass _class = TMClass; \
public: \
    static Tms<CLASSNAME> tms; \
    Tclass& clazz() override { \
        return _class.super(TModelSuper).package(PACKAGE).fields(__VA_ARGS__); \
    } \
    Tclass* clazz3() override { \
        _class3 = new Tclass(*this, nullptr); \
        _class3->package(PACKAGE).fields({}); \
        return _class3; \
    }

// Modèle historique conservé pour compatibilité.
class Note : public TModel<Note> {
    NGOMA_SCHEMA(Note, "ngoma.models", TF(title), TF(content))
    TextField title;
    TextField content;
};

// Déclarations anticipées pour les relations autoréférentielles.
class Message;
class Comment;

// ============================================================
// MODULE 1 : UTILISATEURS ET PROFILS
// ============================================================

class User : public TModel<User> {
    NGOMA_SCHEMA(User, "ngoma.models",
              TF(name), TF(email), TF(phone), TF(passwordHash),
              TF(createdAt), TF(active))
    TextField name;
    TextField email;
    TextField phone;
    TextField passwordHash;
    TimeField createdAt;
    BoolField active;
};
// ============================================================
// ENTITE : MEDIAS (AVATARS, IMAGES, VIDEOS)
// ============================================================

class Media : public TModel<Media> {
    NGOMA_SCHEMA(Media, "ngoma.models",
              TF(owner), TF(fileName), TF(storagePath),
              TF(mimeType), TF(mediaType), TF(sizeBytes),
              TF(createdAt))

    ModelField<User> owner;
    TextField fileName;
    TextField storagePath;
    TextField mimeType;
    TextField mediaType;
    IntField sizeBytes;
    TimeField createdAt;
};
class Profile : public TModel<Profile> {
    NGOMA_SCHEMA(Profile, "ngoma.models",
              TF(user), TF(displayName), TF(bio), TF(avatar),
              TF(avatarMedia), TF(location), TF(visibility), TF(updatedAt))
    ModelField<User> user;
    TextField displayName;
    TextField bio;
    TextField avatar;
    ModelField<Media> avatarMedia;
    TextField location;
    TextField visibility;
    TimeField updatedAt;
};

// ============================================================
// MODULE 2 : CONVERSATIONS ET MESSAGES
// ============================================================

class Conversation : public TModel<Conversation> {
    NGOMA_SCHEMA(Conversation, "ngoma.models",
              TF(title), TF(createdAt), TF(updatedAt),
              TF(type), TF(description), TF(createdBy),
              TF(inviteCode), TF(isPublic), TF(onlyAdminsCanPost))
    TextField title;
    TimeField createdAt;
    TimeField updatedAt;

    // direct, group ou channel
    TextField type;
    TextField description;
    ModelField<User> createdBy;
    TextField inviteCode;
    BoolField isPublic;
    BoolField onlyAdminsCanPost;
};

class ConversationMember : public TModel<ConversationMember> {
    NGOMA_SCHEMA(ConversationMember, "ngoma.models",
              TF(conversation), TF(user), TF(joinedAt),
              TF(lastReadAt), TF(unread), TF(pinned),
              TF(muted), TF(archived), TF(role))
    ModelField<Conversation> conversation;
    ModelField<User> user;
    TimeField joinedAt;
    TimeField lastReadAt;
    IntField unread;
    BoolField pinned;
    BoolField muted;
    BoolField archived;
    TextField role; // owner, admin ou member
};

class Message : public TModel<Message> {
    NGOMA_SCHEMA(Message, "ngoma.models",
              TF(conversation), TF(author), TF(text), TF(time),
              TF(edited), TF(deleted), TF(replyTo))
    ModelField<Conversation> conversation;
    ModelField<User> author;
    TextField text;
    TimeField time;
    BoolField edited;
    BoolField deleted;
    ModelField<Message> replyTo;
};

// ============================================================
// MODULE 3 : PUBLICATIONS ET INTERACTIONS
// ============================================================

class Post : public TModel<Post> {
    NGOMA_SCHEMA(Post, "ngoma.models",
              TF(author), TF(caption), TF(mediaPath),
              TF(time), TF(edited),TF(media))
    ModelField<User> author;
    TextField caption;
    TextField mediaPath;
    ModelField<Media> media;
    TimeField time;
    BoolField edited;
};

class Comment : public TModel<Comment> {
    NGOMA_SCHEMA(Comment, "ngoma.models",
              TF(post), TF(author), TF(parent),
              TF(text), TF(time), TF(edited), TF(deleted))
    ModelField<Post> post;
    ModelField<User> author;
    ModelField<Comment> parent;
    TextField text;
    TimeField time;
    BoolField edited;
    BoolField deleted;
};

class PostLike : public TModel<PostLike> {
    NGOMA_SCHEMA(PostLike, "ngoma.models",
              TF(post), TF(user), TF(time))
    ModelField<Post> post;
    ModelField<User> user;
    TimeField time;
};

class CommentLike : public TModel<CommentLike> {
    NGOMA_SCHEMA(CommentLike, "ngoma.models",
              TF(comment), TF(user), TF(time))
    ModelField<Comment> comment;
    ModelField<User> user;
    TimeField time;
};

class Reaction : public TModel<Reaction> {
    NGOMA_SCHEMA(Reaction, "ngoma.models",
              TF(message), TF(author), TF(emoji), TF(time))
    ModelField<Message> message;
    ModelField<User> author;
    TextField emoji;
    TimeField time;
};

// Nouvelle version : les anciennes bases sont conservées.
constexpr int NGOMA_DB_VERSION = 7;

void initTModeler(const QString &databasePath = QString());

#endif // MODELS_H
