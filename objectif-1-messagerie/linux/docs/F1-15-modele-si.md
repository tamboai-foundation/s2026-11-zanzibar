# NGoma — F1-15 : Modèle du système d'information

## 1. Périmètre

Le système comprend trois modules :
- Utilisateurs et profils.
- Conversations, participants et messages.
- Publications, commentaires et réactions.

Technologies : C++, Qt 6, QML, TModeler et SQLite.

F1-15 porte sur la conception du SI et la définition des modèles.
Le raccordement CRUD aux écrans relève de F1-16.

## 2. Entités

### Module 1 : Utilisateurs

User :
- name
- email
- phone
- passwordHash
- createdAt
- active

Profile :
- userId
- displayName
- bio
- avatar
- location
- visibility
- updatedAt

Relations :
- Un utilisateur possède un profil.
- Un profil appartient à un utilisateur.

Règles :
- L'email doit être unique.
- Le mot de passe est stocké sous forme de hash.
- Un profil doit être associé à un utilisateur existant.

### Module 2 : Conversations et messages

Conversation :
- title
- createdAt
- updatedAt

ConversationMember :
- conversationId
- userId
- joinedAt
- lastReadAt
- unread
- pinned
- muted
- archived

Message :
- conversationId
- authorId
- text
- time
- edited
- deleted
- replyToId
- reactions

Relations :
- User et Conversation : plusieurs-à-plusieurs via ConversationMember.
- Conversation et Message : un-à-plusieurs.
- User et Message : un-à-plusieurs.
- Message peut répondre à un autre Message.

Règles :
- Un utilisateur ne doit apparaître qu'une fois dans une conversation.
- Un message appartient à une conversation.
- L'auteur d'un message doit exister.
- Une réponse référence un message existant.
- Les préférences de conversation sont propres au participant.

### Module 3 : Publications et interactions

Post :
- authorId
- caption
- mediaPath
- time
- edited

Comment :
- postId
- authorId
- parentId
- text
- time
- edited
- deleted

PostLike :
- postId
- userId
- time

CommentLike :
- commentId
- userId
- time

Relations :
- User et Post : un-à-plusieurs.
- Post et Comment : un-à-plusieurs.
- User et Comment : un-à-plusieurs.
- Comment peut répondre à un autre Comment.
- User et Post : plusieurs-à-plusieurs via PostLike.
- User et Comment : plusieurs-à-plusieurs via CommentLike.

Règles :
- Une publication possède un auteur existant.
- Un commentaire appartient à une publication et à un auteur existants.
- Un utilisateur ne peut réagir qu'une fois à une même publication.
- Un utilisateur ne peut réagir qu'une fois à un même commentaire.

## 3. Cardinalités

- User (1) — (1) Profile
- User (N) — (N) Conversation via ConversationMember
- Conversation (1) — (N) Message
- User (1) — (N) Message
- Message (0..1) — (N) Message
- User (1) — (N) Post
- Post (1) — (N) Comment
- User (1) — (N) Comment
- Comment (0..1) — (N) Comment
- User (N) — (N) Post via PostLike
- User (N) — (N) Comment via CommentLike

## 4. Intégrité

Contraintes métier attendues :
- User.email unique.
- Profile.userId unique.
- ConversationMember(conversationId, userId) unique.
- PostLike(postId, userId) unique.
- CommentLike(commentId, userId) unique.
- Les références doivent pointer vers des entités existantes.
- Les références de réponse sont facultatives.

Les champs d'identifiants matérialisent les relations dans les modèles.
L'application effective des clés étrangères et contraintes SQL doit être vérifiée dans le stockage et/ou garantie par la couche métier.

## 5. Répartition F1

- F1-15 : entités, attributs, relations, cardinalités et règles d'intégrité.
- F1-16 : raccordement aux écrans et opérations CRUD.
