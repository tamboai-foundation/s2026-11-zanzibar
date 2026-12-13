#ifndef MODELS_H
#define MODELS_H

#include <QObject>
#include <model/TModel.hpp>

// Modèle de démonstration conservé pour compatibilité.
class Note : public TModel<Note> {
    TM_SCHEMA(Note, "ngoma.models", TF(title), TF(content))
    TextField title;
    TextField content;
};

// Module 2 : Conversation
// Informations communes à toute la conversation.
class Conversation : public TModel<Conversation> {
    TM_SCHEMA(Conversation, "ngoma.models",
              TF(title), TF(createdAt), TF(updatedAt))
    TextField title;
    TimeField createdAt;
    TimeField updatedAt;
};

// Module 2 : Participants d'une conversation.
// Cette entité matérialise la relation N-N entre User et Conversation.
// Les préférences et états sont propres à chaque participant.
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

// Module 2 : Message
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

// Module 1 : Compte utilisateur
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

// Module 1 : Profil public associé à un utilisateur.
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

constexpr int NGOMA_DB_VERSION = 5;

void initTModeler();

#endif // MODELS_H
