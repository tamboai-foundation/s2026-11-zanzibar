#include <QCoreApplication>
#include <QDebug>
#include <QTemporaryDir>
#include <QVariantMap>
#include <QVariantList>

#include <chrono>
#include <string>

#include "models.h"
#include "publications/PublicationsBridge.hpp"

static bool createTestUser(
    User &user,
    const std::string &name,
    const std::string &email
)
{
    user.name = name;
    user.email = email;
    user.phone = "";
    user.passwordHash = "test-password-hash";
    user.createdAt = std::chrono::system_clock::now();
    user.active = true;

    return user.create();
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    app.setOrganizationName("TAMBOai");
    app.setApplicationName("NGomaSecurityTest");

    QTemporaryDir temporaryDirectory;

    if (!temporaryDirectory.isValid()) {
        qCritical() << "[ERREUR] Impossible de créer la base temporaire.";
        return 1;
    }

    const QString databasePath =
        temporaryDirectory.filePath("ngoma-security-test.db");

    // Cette base est distincte de celle utilisée par NGoma.
    initTModeler(databasePath);

    int failures = 0;

    auto check = [&](bool condition, const QString &message) {
        if (condition) {
            qInfo().noquote() << "[OK]" << message;
        } else {
            qCritical().noquote() << "[ECHEC]" << message;
            ++failures;
        }
    };

    qInfo() << "\n========== TESTS DE SECURITE NGOMA ==========";

    // --------------------------------------------------------
    // 1. Création des deux utilisateurs
    // --------------------------------------------------------

    User alice;
    User bob;

    if (!createTestUser(alice, "Alice Test", "alice@test.local")) {
        qCritical() << "[ERREUR] Création d'Alice impossible.";
        return 1;
    }

    if (!createTestUser(bob, "Bob Test", "bob@test.local")) {
        qCritical() << "[ERREUR] Création de Bob impossible.";
        return 1;
    }

    const int aliceId = alice.key().get();
    const int bobId = bob.key().get();

    check(aliceId > 0 && bobId > 0 && aliceId != bobId,
          "Alice et Bob possèdent deux identifiants distincts.");

    PublicationsBridge aliceBridge;
    PublicationsBridge bobBridge;
    PublicationsBridge anonymousBridge;

    aliceBridge.setCurrentUserId(aliceId);
    bobBridge.setCurrentUserId(bobId);

    check(aliceBridge.currentUserId() == aliceId,
          "Session Alice ouverte.");

    check(bobBridge.currentUserId() == bobId,
          "Session Bob ouverte.");

    // --------------------------------------------------------
    // 2. Un utilisateur non authentifié ne peut pas écrire
    // --------------------------------------------------------

    check(!anonymousBridge.publishPost(
              "Publication anonyme", ""),
          "Un utilisateur non authentifié ne peut pas publier.");

    // --------------------------------------------------------
    // 3. Alice crée une publication
    // --------------------------------------------------------

    check(aliceBridge.publishPost(
              "Publication d'Alice — Café de Yaoundé", ""),
          "Alice peut créer sa publication.");

    int postId = 0;

    const QVariantList feed = aliceBridge.feed();

    for (const QVariant &entry : feed) {
        const QVariantMap post = entry.toMap();

        if (post.value("authorId").toInt() == aliceId) {
            postId = post.value("id").toInt();
            break;
        }
    }

    if (postId <= 0) {
        qCritical() << "[ERREUR] Publication d'Alice introuvable.";
        return 1;
    }

    // --------------------------------------------------------
    // 4. Bob ne peut pas modifier ou supprimer cette publication
    // --------------------------------------------------------

    check(!bobBridge.editPost(
              postId, "Texte modifié par Bob", ""),
          "Bob ne peut pas modifier la publication d'Alice.");

    check(!bobBridge.removePost(postId),
          "Bob ne peut pas supprimer la publication d'Alice.");

    const QVariantMap protectedPost =
        aliceBridge.postById(postId);

    check(protectedPost.value("caption").toString()
              == "Publication d'Alice — Café de Yaoundé",
          "La publication d'Alice est restée intacte.");

    // Vérifier la modification d'un texte contenant des apostrophes.
    const QString postEditedText =
        QStringLiteral("L'application NGoma : O'Brien — Café de Yaoundé");

    check(aliceBridge.editPost(postId, postEditedText, ""),
          "Modification d'une publication avec apostrophes.");

    const QVariantMap editedPost = aliceBridge.postById(postId);

    check(editedPost.value("caption").toString() == postEditedText,
          "Lecture exacte du texte modifié.");

    // Vérifier qu'une chaîne ressemblant à une injection SQL
    // est conservée comme une simple donnée.
    const QString injectionProbe =
        QStringLiteral("O'Brien'); DROP TABLE ngoma_models_Post; --");

    check(aliceBridge.editPost(postId, injectionProbe, ""),
          "Une chaîne SQL suspecte est traitée comme du texte.");

    const QVariantMap literalPost = aliceBridge.postById(postId);

    check(literalPost.value("caption").toString() == injectionProbe,
          "Le texte suspect est restitué sans modification.");

    check(!aliceBridge.feed().isEmpty(),
          "La table des publications existe toujours.");

    // --------------------------------------------------------
    // 5. Alice crée un commentaire
    // --------------------------------------------------------

    check(aliceBridge.addComment(
              postId, "Commentaire d'Alice : O'Brien à Yaoundé"),
          "Alice peut commenter sa publication.");

    const QVariantList initialComments =
        aliceBridge.commentsOf(postId);

    int commentId = 0;

    for (const QVariant &entry : initialComments) {
        const QVariantMap comment = entry.toMap();

        if (comment.value("authorId").toInt() == aliceId) {
            commentId = comment.value("id").toInt();
            break;
        }
    }

    if (commentId <= 0) {
        qCritical() << "[ERREUR] Commentaire d'Alice introuvable.";
        return 1;
    }

    // --------------------------------------------------------
    // 6. Bob ne peut pas modifier ou supprimer ce commentaire
    // --------------------------------------------------------

    check(!bobBridge.editComment(
              commentId, "Modification par Bob"),
          "Bob ne peut pas modifier le commentaire d'Alice.");

    check(!bobBridge.removeComment(commentId),
          "Bob ne peut pas supprimer le commentaire d'Alice.");

    const QVariantList commentsAfterAttempts =
        aliceBridge.commentsOf(postId);

    bool originalCommentExists = false;

    for (const QVariant &entry : commentsAfterAttempts) {
        const QVariantMap comment = entry.toMap();

        if (comment.value("id").toInt() == commentId
            && comment.value("text").toString()
                   == "Commentaire d'Alice : O'Brien à Yaoundé") {
            originalCommentExists = true;
            break;
        }
    }

    check(originalCommentExists,
          "Le commentaire d'Alice est resté intact.");

    // Vérifier la modification d'un commentaire avec apostrophes.
    const QString commentEditedText =
        QStringLiteral("Réponse à O'Brien : l'application fonctionne.");

    check(aliceBridge.editComment(commentId, commentEditedText),
          "Modification d'un commentaire avec apostrophes.");

    bool editedCommentExists = false;

    for (const QVariant &entry : aliceBridge.commentsOf(postId)) {
        const QVariantMap comment = entry.toMap();

        if (comment.value("id").toInt() == commentId
            && comment.value("text").toString() == commentEditedText) {
            editedCommentExists = true;
            break;
        }
    }

    check(editedCommentExists,
          "Lecture exacte du commentaire modifié.");

    // --------------------------------------------------------
    // 7. Un utilisateur anonyme ne peut pas interagir
    // --------------------------------------------------------

    check(!anonymousBridge.addComment(
              postId, "Commentaire anonyme"),
          "Un utilisateur anonyme ne peut pas commenter.");

    check(!anonymousBridge.toggleLike(postId),
          "Un utilisateur anonyme ne peut pas liker.");

    check(!anonymousBridge.toggleCommentLike(commentId),
          "Un utilisateur anonyme ne peut pas liker un commentaire.");

    // --------------------------------------------------------
    // 8. Les likes d'Alice et Bob sont indépendants
    // --------------------------------------------------------

    check(aliceBridge.toggleLike(postId),
          "Alice peut liker la publication.");

    check(bobBridge.toggleLike(postId),
          "Bob peut également liker la publication.");

    check(aliceBridge.likeCount(postId) == 2,
          "La publication possède deux likes distincts.");

    check(!bobBridge.toggleLike(postId)
              && bobBridge.lastError().isEmpty(),
          "Bob peut retirer son propre like.");

    check(aliceBridge.likeCount(postId) == 1,
          "Le retrait du like de Bob conserve celui d'Alice.");

    check(aliceBridge.likedByCurrentUser(postId),
          "Le like d'Alice est toujours présent.");

    check(!bobBridge.likedByCurrentUser(postId),
          "Le like de Bob a bien été retiré.");

    // --------------------------------------------------------
    // 9. Même vérification pour les likes des commentaires
    // --------------------------------------------------------

    check(aliceBridge.toggleCommentLike(commentId),
          "Alice peut liker le commentaire.");

    check(bobBridge.toggleCommentLike(commentId),
          "Bob peut également liker le commentaire.");

    check(aliceBridge.commentLikeCount(commentId) == 2,
          "Le commentaire possède deux likes distincts.");

    check(!bobBridge.toggleCommentLike(commentId)
              && bobBridge.lastError().isEmpty(),
          "Bob peut retirer son propre like du commentaire.");

    check(aliceBridge.commentLikeCount(commentId) == 1,
          "Le retrait du like de Bob conserve celui d'Alice.");

    check(aliceBridge.commentLikedByCurrentUser(commentId),
          "Le like d'Alice sur le commentaire est toujours présent.");

    // --------------------------------------------------------
    // 10. Un compte désactivé ne peut plus effectuer de mutation
    // --------------------------------------------------------

    User inactiveBob = User::tms.getByKey(bobId);
    inactiveBob.active = false;

    check(inactiveBob.update(),
          "Désactivation du compte Bob.");

    check(!bobBridge.toggleLike(postId)
              && !bobBridge.lastError().isEmpty(),
          "Un compte désactivé ne peut plus liker.");

    check(aliceBridge.likeCount(postId) == 1,
          "Le compte désactivé n'a pas modifié les interactions.");

    // --------------------------------------------------------
    // 11. Une session avec un identifiant inexistant est rejetée
    // --------------------------------------------------------

    bobBridge.setCurrentUserId(999999);

    check(bobBridge.currentUserId() == 0,
          "Un identifiant utilisateur inexistant est rejeté.");

    check(!bobBridge.publishPost("Publication interdite", ""),
          "Une session invalide ne peut pas publier.");

    // --------------------------------------------------------
    // 12. Alice conserve le droit de supprimer sa publication
    // --------------------------------------------------------

    check(aliceBridge.removePost(postId),
          "Alice peut supprimer sa propre publication.");

    check(aliceBridge.feed().isEmpty(),
          "La publication supprimée n'apparaît plus dans le fil.");

    check(aliceBridge.likeCount(postId) == 0
              && aliceBridge.commentLikeCount(commentId) == 0,
          "La suppression nettoie les interactions associées.");

    // --------------------------------------------------------
    // Résultat final
    // --------------------------------------------------------

    qInfo() << "\n========== RESULTAT ==========";

    if (failures == 0) {
        qInfo() << "TOUS LES TESTS DE SECURITE ONT REUSSI.";
        return 0;
    }

    qCritical() << failures << "TEST(S) EN ECHEC.";
    return 1;
}
