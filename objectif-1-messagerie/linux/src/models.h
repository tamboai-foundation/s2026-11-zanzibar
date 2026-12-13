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

// ============================================================
// Module 1 : UTILISATEURS ET PROFILS
// ============================================================

// User : le compte d'une personne inscrite sur NGoma.
//
// Les autres modèles y font référence par son identifiant, comme le
// fait déjà Message avec authorId. Il contient seulement ce qui sert
// à se connecter ; ce qui est affiché sur la page de profil est
// dans Profile.
class User : public TModel<User> {
    // "ngoma.models" est le même groupe que dans initTModeler()
    // (models.cpp). Chaque champ de la liste TF(...) est déclaré
    // juste en dessous.
    TM_SCHEMA(User, "ngoma.models",
              TF(name), TF(email), TF(phone), TF(passwordHash),
              TF(createdAt), TF(active))

    TextField name;          // nom du membre
    TextField email;         // identifiant de connexion, unique (contrôlé à l'inscription)
    TextField phone;         // second identifiant de connexion, unique
    TextField passwordHash;  // empreinte du mot de passe, jamais le mot de passe en clair
    FloatField createdAt;    // date d'inscription, même convention que Message.time
    BoolField active;        // false = compte désactivé (suppression logique,
    // comme Message.deleted)
};

// Profile : les informations affichées sur la page de profil.
//
// Séparé de User pour distinguer le COMPTE (connexion) de la PERSONNE
// (ce qu'on montre aux autres). Relation un-à-un : un User a un seul
// Profile. Comme dans le module Messagerie, la relation passe par un
// identifiant entier (userId).
class Profile : public TModel<Profile> {
    TM_SCHEMA(Profile, "ngoma.models",
              TF(userId), TF(displayName), TF(bio), TF(avatar),
              TF(location), TF(visibility), TF(updatedAt))

    IntField userId;         // identifiant du User propriétaire
    TextField displayName;   // nom affiché sur la plateforme
    TextField bio;           // courte présentation
    TextField avatar;        // chemin de la photo de profil
    TextField location;      // localisation
    TextField visibility;    // "public" ou "private"
    FloatField updatedAt;    // date de dernière modification
};

// Incrémenté à 3 pour recréer les tables proprement
constexpr int NGOMA_DB_VERSION = 4;

void initTModeler();

#endif // MODELS_H