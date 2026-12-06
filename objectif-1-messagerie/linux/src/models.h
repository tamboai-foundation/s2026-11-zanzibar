#ifndef MODELS_H
#define MODELS_H

#include <QObject>
#include <model/TModel.hpp>

class Note : public TModel<Note> {
    TM_SCHEMA(Note, "ngoma.models", TF(title), TF(content))

    TextField title;
    TextField content;
};

// Module 2 : Conversation
class Conversation : public TModel<Conversation> {
    TM_SCHEMA(Conversation, "ngoma.models",
              TF(title), TF(unread), TF(pinned), TF(muted), TF(archived))

    TextField title;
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
    FloatField time;
    BoolField edited;
    BoolField deleted;
    IntField replyToId;
    TextField reactions;
};

// Incrémenté à 3 pour recréer les tables proprement
constexpr int NGOMA_DB_VERSION = 4;

void initTModeler();

#endif // MODELS_H

