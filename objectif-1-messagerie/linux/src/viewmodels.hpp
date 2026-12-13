#ifndef VIEWMODELS_H
#define VIEWMODELS_H

#include <QAbstractListModel>
#include "models.h"

#include "TVM.hpp"

class NoteItem : public TItem<Note> {
    Q_OBJECT
    TM_QML_ITEM
};

class NoteViewModel : public TViewModel<Note> {
    Q_OBJECT
    TM_QML_VM(Note, NoteItem)
};

class ConversationItem : public TItem<Conversation> {
    Q_OBJECT
    TM_QML_ITEM
};

class ConversationViewModel : public TViewModel<Conversation> {
    Q_OBJECT
    TM_QML_VM(Conversation, ConversationItem)
};

class MessageItem : public TItem<Message> {
    Q_OBJECT
    TM_QML_ITEM
};

class MessageViewModel : public TViewModel<Message> {
    Q_OBJECT
    TM_QML_VM(Message, MessageItem)
};

// ---- Module Utilisateurs et Profils ----
class UserItem : public TItem<User> {
    Q_OBJECT
    TM_QML_ITEM
};
class UserViewModel : public TViewModel<User> {
    Q_OBJECT
    TM_QML_VM(User, UserItem)
};

class ProfileItem : public TItem<Profile> {
    Q_OBJECT
    TM_QML_ITEM
};
class ProfileViewModel : public TViewModel<Profile> {
    Q_OBJECT
    TM_QML_VM(Profile, ProfileItem)
};

#endif // VIEWMODELS_H
