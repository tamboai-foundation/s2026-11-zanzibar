#include <functional>

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QStandardPaths>
#include <QStringList>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariantMap>

#include "MessagingBridge.hpp"
#include "accounts/AccountBridge.hpp"
#include "modeler/TModeler.h"
#include "models.h"
#include "publications/PublicationsBridge.hpp"

namespace {

int failures = 0;
int convSignals = 0;
int postsSignals = 0;
int commentsSignals = 0;
int profileSignals = 0;
QString databasePath;

void check(bool condition, const QString &message)
{
    if (condition) {
        qInfo().noquote() << "[OK]" << message;
    } else {
        ++failures;
        qWarning().noquote() << "[ECHEC]" << message;
    }
}

void resetSignals()
{
    convSignals = 0;
    postsSignals = 0;
    commentsSignals = 0;
    profileSignals = 0;
}

QSqlDatabase openConnection(const QString &name)
{
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
    db.setDatabaseName(databasePath);
    if (!db.open())
        qWarning() << "[ERREUR DB]" << name << db.lastError().text();
    return db;
}

void closeConnection(const QString &name)
{
    QSqlDatabase db = QSqlDatabase::database(name, false);
    if (db.isValid())
        db.close();
    db = QSqlDatabase();
    QSqlDatabase::removeDatabase(name);
}

int scalarInt(const QString &sql)
{
    int value = -1;
    QSqlDatabase db = openConnection(QStringLiteral("m6-scalar"));
    if (db.isOpen()) {
        QSqlQuery q(db);
        if (q.exec(sql) && q.next())
            value = q.value(0).toInt();
        q.clear();
    }
    closeConnection(QStringLiteral("m6-scalar"));
    return value;
}

void execSql(const QString &sql)
{
    QSqlDatabase db = openConnection(QStringLiteral("m6-exec"));
    if (db.isOpen()) {
        QSqlQuery q(db);
        if (!q.exec(sql))
            qWarning() << "[ERREUR SQL]" << sql << q.lastError().text();
        q.clear();
    }
    closeConnection(QStringLiteral("m6-exec"));
}

// Empreinte complète de toutes les tables métier concernées par la Mission 6.
QString databaseSnapshot()
{
    QString snapshot;
    const QStringList tables = {
        QStringLiteral("ngoma_models_User"),
        QStringLiteral("ngoma_models_Profile"),
        QStringLiteral("ngoma_models_Media"),
        QStringLiteral("ngoma_models_Post"),
        QStringLiteral("ngoma_models_Comment"),
        QStringLiteral("ngoma_models_PostLike"),
        QStringLiteral("ngoma_models_CommentLike"),
        QStringLiteral("ngoma_models_Conversation"),
        QStringLiteral("ngoma_models_ConversationMember"),
        QStringLiteral("ngoma_models_Message"),
        QStringLiteral("ngoma_models_Reaction")
    };
    QSqlDatabase db = openConnection(QStringLiteral("m6-snapshot"));
    if (db.isOpen()) {
        QSqlQuery q(db);
        for (const QString &table : tables) {
            snapshot += table + QStringLiteral(":\n");
            if (q.exec(QStringLiteral("SELECT * FROM ") + table + QStringLiteral(" ORDER BY _id"))) {
                const QSqlRecord record = q.record();
                while (q.next()) {
                    for (int i = 0; i < record.count(); ++i)
                        snapshot += q.value(i).toString() + QStringLiteral("|");
                    snapshot += QStringLiteral("\n");
                }
            } else {
                snapshot += QStringLiteral("ERREUR: ") + q.lastError().text() + QStringLiteral("\n");
            }
            q.clear();
        }
    }
    closeConnection(QStringLiteral("m6-snapshot"));
    return snapshot;
}

void installTrigger(const QString &name, const QString &sql)
{
    execSql(QStringLiteral("DROP TRIGGER IF EXISTS ") + name);
    execSql(QStringLiteral("CREATE TRIGGER ") + name + QStringLiteral(" ") + sql);
}

void dropTrigger(const QString &name)
{
    execSql(QStringLiteral("DROP TRIGGER IF EXISTS ") + name);
}

// Scénario complet : échec injecté -> vérification complète -> retrait du trigger -> succès.
void runRollbackScenario(
    const QString &label,
    const QString &triggerName,
    const QString &triggerSql,
    const std::function<bool()> &operation,
    const std::function<bool()> &hasError,
    int expectedConvSignals,
    int expectedPostsSignals,
    int expectedCommentsSignals,
    int expectedProfileSignals,
    const std::function<void()> &afterRollback = nullptr)
{
    const QString before = databaseSnapshot();
    installTrigger(triggerName, triggerSql);

    resetSignals();
    const bool failed = operation();
    check(!failed && hasError(),
          label + QStringLiteral(" : retour false, lastError renseigné."));
    check(convSignals == 0 && postsSignals == 0 &&
              commentsSignals == 0 && profileSignals == 0,
          label + QStringLiteral(" : aucun signal après rollback."));
    check(databaseSnapshot() == before,
          label + QStringLiteral(" : état complet des tables identique après rollback."));
    if (afterRollback)
        afterRollback();

    dropTrigger(triggerName);
    resetSignals();
    const bool succeeded = operation();
    if (!succeeded || convSignals != expectedConvSignals
              || postsSignals != expectedPostsSignals
              || commentsSignals != expectedCommentsSignals
              || profileSignals != expectedProfileSignals) {
        qWarning().noquote() << "[DIAG]" << label
                             << "succeeded=" << succeeded
                             << "conv=" << convSignals
                             << "posts=" << postsSignals
                             << "comments=" << commentsSignals
                             << "profile=" << profileSignals;
    }
    check(succeeded && convSignals == expectedConvSignals
              && postsSignals == expectedPostsSignals
              && commentsSignals == expectedCommentsSignals
              && profileSignals == expectedProfileSignals,
          label + QStringLiteral(" : succès normal après retrait du trigger, signaux après COMMIT."));
}

} // namespace

int main(int argc, char *argv[])
{
    QTemporaryDir temporaryDirectory;
    if (!temporaryDirectory.isValid()) {
        qCritical() << "[ERREUR] Impossible de créer le dossier temporaire.";
        return 1;
    }

    qputenv("HOME", temporaryDirectory.path().toUtf8());
    qputenv("XDG_DATA_HOME",
            QDir(temporaryDirectory.path()).filePath("xdg-data").toUtf8());
    qputenv("XDG_CONFIG_HOME",
            QDir(temporaryDirectory.path()).filePath("xdg-config").toUtf8());
    qputenv("QT_QPA_PLATFORM", "offscreen");

    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope,
                       QDir(temporaryDirectory.path()).filePath("settings"));

    QGuiApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("TAMBOai"));
    app.setApplicationName(QStringLiteral("NGomaAtomicityCrossDomainTest"));

    databasePath = temporaryDirectory.filePath(QStringLiteral("ngoma-m6-atomicity.db"));
    initTModeler(databasePath);

    AccountBridge accounts;
    MessagingBridge messaging;
    PublicationsBridge publications;

    QObject::connect(&accounts, &AccountBridge::currentUserChanged,
                     &messaging, &MessagingBridge::setCurrentUserId);
    QObject::connect(&accounts, &AccountBridge::currentUserChanged,
                     &publications, &PublicationsBridge::setCurrentUserId);
    QObject::connect(&accounts, &AccountBridge::profileUpdated,
                     [](int) { ++profileSignals; });
    QObject::connect(&messaging, &MessagingBridge::conversationsChanged,
                     []() { ++convSignals; });
    QObject::connect(&publications, &PublicationsBridge::postsChanged,
                     []() { ++postsSignals; });
    QObject::connect(&publications, &PublicationsBridge::commentsChanged,
                     []() { ++commentsSignals; });

    int aliceId = 0;
    int bobId = 0;
    int carolId = 0;
    const auto registerUser = [&](const QString &name, const QString &email) {
        return accounts.registerUser(name, email, QString(), QStringLiteral("secret123"))
            .value("userId").toInt();
    };
    aliceId = registerUser(QStringLiteral("Alice"), QStringLiteral("alice@example.test"));
    bobId = registerUser(QStringLiteral("Bob"), QStringLiteral("bob@example.test"));
    carolId = registerUser(QStringLiteral("Carol"), QStringLiteral("carol@example.test"));
    check(aliceId > 0 && bobId > 0 && carolId > 0,
          "Comptes de test créés sur la base temporaire isolée.");

    QString accountError;
    const auto loginAs = [&](int userId, const QString &email) {
        const QVariantMap r = accounts.login(email, QStringLiteral("secret123"));
        check(r.value("ok").toBool(), QStringLiteral("Connexion de %1.").arg(email));
        messaging.setCurrentUserId(userId);
        publications.setCurrentUserId(userId);
    };
    loginAs(aliceId, QStringLiteral("alice@example.test"));

    // Préparer un avatar PNG minimal (1x1) dans le dossier temporaire.
    const QString avatarSource = QDir(temporaryDirectory.path()).filePath(QStringLiteral("avatar.png"));
    {
        QFile f(avatarSource);
        if (f.open(QIODevice::WriteOnly)) {
            const QByteArray png = QByteArray::fromBase64(
                "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAA"
                "AAC0lEQVR4nGMAAQAABQABDQottAAAAABJRU5ErkJggg==");
            f.write(png);
            f.close();
        }
    }

    // 1. createAccount : échec après création du User, pendant la création du Profile.
    runRollbackScenario(
        QStringLiteral("1. createAccount / échec création Profile"),
        QStringLiteral("m6_fail_profile_create"),
        QStringLiteral("BEFORE INSERT ON ngoma_models_Profile "
                       "BEGIN SELECT RAISE(ABORT, 'injected profile create'); END;"),
        [&]() {
            const QVariantMap r = accounts.registerUser(
                QStringLiteral("Dave"), QStringLiteral("dave@example.test"),
                QString(), QStringLiteral("secret123"));
            accountError = r.value("error").toString();
            return r.value("ok").toBool();
        },
        [&]() { return !accountError.isEmpty(); },
        0, 0, 0, 0,
        [&]() {
            check(scalarInt(QStringLiteral(
                      "SELECT COUNT(*) FROM ngoma_models_User WHERE email='dave@example.test'")) == 0,
                  "1bis. Aucun User orphelin après rollback createAccount.");
        });

    // 2. updateProfile multi-écritures : échec sur profile.update() après Media::create().
    {
        loginAs(aliceId, QStringLiteral("alice@example.test"));
        const QString avatarDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                                + QStringLiteral("/media/avatars/%1").arg(aliceId);
        runRollbackScenario(
            QStringLiteral("2. updateProfile / échec profile.update après création Media"),
            QStringLiteral("m6_fail_profile_update"),
            QStringLiteral("BEFORE UPDATE ON ngoma_models_Profile "
                           "WHEN NEW.displayName = 'Alice New' BEGIN "
                           "SELECT RAISE(ABORT, 'injected profile update'); END;"),
            [&]() {
                const QVariantMap r = accounts.updateProfile(
                    QStringLiteral("Alice New"), QStringLiteral("Bio"),
                    QStringLiteral("Paris"), avatarSource, QStringLiteral("public"));
                accountError = r.value("error").toString();
                return r.value("ok").toBool();
            },
            [&]() { return !accountError.isEmpty(); },
            0, 0, 0, 1,
            [&]() {
                check(scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Media")) == 0,
                      "2bis. Aucune ligne Media orpheline après rollback updateProfile.");
                check(QDir(avatarDir).entryList(QDir::Files).isEmpty(),
                      "2ter. Aucun fichier avatar orphelin après compensation.");
            });
    }

    // Préparer une publication avec 2 commentaires, 1 like de post et 1 like de commentaire.
    int postId = 0;
    const auto setupPost = [&]() {
        loginAs(aliceId, QStringLiteral("alice@example.test"));
        check(publications.publishPost(QStringLiteral("Post M6"), QString()),
              "Publication de test créée.");
        postId = scalarInt(QStringLiteral("SELECT MAX(_id) FROM ngoma_models_Post"));
        loginAs(bobId, QStringLiteral("bob@example.test"));
        publications.addComment(postId, QStringLiteral("Commentaire Bob"), 0);
        publications.toggleLike(postId);
        loginAs(aliceId, QStringLiteral("alice@example.test"));
        publications.addComment(postId, QStringLiteral("Commentaire Alice"), 0);
        const int aliceComment = scalarInt(QStringLiteral(
            "SELECT MAX(_id) FROM ngoma_models_Comment WHERE post=%1").arg(postId));
        loginAs(bobId, QStringLiteral("bob@example.test"));
        publications.toggleCommentLike(aliceComment);
        loginAs(aliceId, QStringLiteral("alice@example.test"));
        return postId;
    };

    // 3. removePost : échec après suppression du 1er commentaire (sur le 2e).
    {
        setupPost();
        const int firstComment = scalarInt(QStringLiteral(
            "SELECT MIN(_id) FROM ngoma_models_Comment WHERE post=%1").arg(postId));
        runRollbackScenario(
            QStringLiteral("3. removePost / échec suppression 2e commentaire"),
            QStringLiteral("m6_fail_second_comment_delete"),
            QStringLiteral("BEFORE DELETE ON ngoma_models_Comment "
                           "WHEN OLD._id > %1 AND OLD.post = %2 BEGIN "
                           "SELECT RAISE(ABORT, 'injected second comment delete'); END;")
                .arg(firstComment).arg(postId),
            [&]() { return publications.removePost(postId); },
            [&]() { return !publications.lastError().isEmpty(); },
            0, 1, 1, 0);
        check(scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Post WHERE _id=%1").arg(postId)) == 0,
              "3bis. Post supprimé après COMMIT réussi.");
    }

    // 4. removePost : échec lors de la suppression des likes.
    {
        setupPost();
        runRollbackScenario(
            QStringLiteral("4. removePost / échec suppression like"),
            QStringLiteral("m6_fail_postlike_delete"),
            QStringLiteral("BEFORE DELETE ON ngoma_models_PostLike "
                           "WHEN OLD.post = %1 BEGIN "
                           "SELECT RAISE(ABORT, 'injected postlike delete'); END;")
                .arg(postId),
            [&]() { return publications.removePost(postId); },
            [&]() { return !publications.lastError().isEmpty(); },
            0, 1, 1, 0);
        check(scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_PostLike WHERE post=%1").arg(postId)) == 0,
              "4bis. Likes supprimés après COMMIT réussi.");
    }

    // 5. removePost : échec lors de la suppression finale du Post.
    {
        setupPost();
        runRollbackScenario(
            QStringLiteral("5. removePost / échec suppression finale Post"),
            QStringLiteral("m6_fail_post_delete"),
            QStringLiteral("BEFORE DELETE ON ngoma_models_Post "
                           "WHEN OLD._id = %1 BEGIN "
                           "SELECT RAISE(ABORT, 'injected post delete'); END;")
                .arg(postId),
            [&]() { return publications.removePost(postId); },
            [&]() { return !publications.lastError().isEmpty(); },
            0, 1, 1, 0);
        check(scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Post WHERE _id=%1").arg(postId)) == 0,
              "5bis. Post supprimé après COMMIT réussi.");
        check(scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Comment WHERE post=%1").arg(postId)) == 0,
              "5ter. Commentaires supprimés après COMMIT réussi.");
    }

    // 6. createGroup : échec après création de la conversation (1er membre).
    runRollbackScenario(
        QStringLiteral("6. createGroup / échec ajout propriétaire"),
        QStringLiteral("m6_fail_group_owner_member"),
        QStringLiteral("BEFORE INSERT ON ngoma_models_ConversationMember "
                       "BEGIN SELECT RAISE(ABORT, 'injected owner member'); END;"),
        [&]() {
            return messaging.createGroup(QStringLiteral("Groupe M6"), QString(), {bobId}) > 0;
        },
        [&]() { return !messaging.lastError().isEmpty(); },
        1, 0, 0, 0);
    check(scalarInt(QStringLiteral(
              "SELECT COUNT(*) FROM ngoma_models_Conversation WHERE title='Groupe M6'")) == 1,
          "6bis. Groupe complet présent après COMMIT réussi.");

    // 7. createGroup : échec lors de la création d'un membre (2e insert).
    {
        const QString before = databaseSnapshot();
        const int membersBefore = scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_ConversationMember"));
        installTrigger(QStringLiteral("m6_fail_group_second_member"),
            QStringLiteral("BEFORE INSERT ON ngoma_models_ConversationMember "
                           "WHEN (SELECT COUNT(*) FROM ngoma_models_ConversationMember) = %1 "
                           "BEGIN SELECT RAISE(ABORT, 'injected second group member'); END;")
                .arg(membersBefore + 1));
        resetSignals();
        const int id = messaging.createGroup(
            QStringLiteral("Groupe M7"), QString(), {bobId, carolId});
        check(id <= 0 && !messaging.lastError().isEmpty(),
              "7. createGroup / échec 2e membre : retour 0, lastError.");
        check(convSignals == 0 && databaseSnapshot() == before,
              "7bis. Aucun signal et état SQLite identique après rollback.");
        dropTrigger(QStringLiteral("m6_fail_group_second_member"));
        resetSignals();
        const int okId = messaging.createGroup(
            QStringLiteral("Groupe M7"), QString(), {bobId, carolId});
        check(okId > 0 && convSignals == 1,
              "7ter. createGroup réussi après retrait du trigger.");
    }

    // 8. createChannel : échec sur l'initialisation du rôle owner.
    runRollbackScenario(
        QStringLiteral("8. createChannel / échec rôle owner"),
        QStringLiteral("m6_fail_channel_role"),
        QStringLiteral("BEFORE UPDATE ON ngoma_models_ConversationMember "
                       "WHEN NEW.role = 'owner' BEGIN "
                       "SELECT RAISE(ABORT, 'injected channel role'); END;"),
        [&]() {
            return messaging.createChannel(QStringLiteral("Canal M6"), QString(), false) > 0;
        },
        [&]() { return !messaging.lastError().isEmpty(); },
        1, 0, 0, 0);
    check(scalarInt(QStringLiteral(
              "SELECT COUNT(*) FROM ngoma_models_Conversation WHERE title='Canal M6'")) == 1,
          "8bis. Canal complet présent après COMMIT réussi.");

    // 9. Échec de COMMIT (FK différée violée au COMMIT) sur removePost.
    {
        setupPost();
        auto &tdb = ai::tambo::tmodeler::TModeler::getInstance().geTdb("");
        check(tdb.executeSQL("PRAGMA foreign_keys = ON") &&
                  tdb.executeSQL("PRAGMA defer_foreign_keys = ON"),
              "9. Préparation : contraintes FK différées activées.");
        execSql(QStringLiteral("CREATE TABLE m6_commit_guard (id INTEGER PRIMARY KEY)"));
        execSql(QStringLiteral("INSERT INTO m6_commit_guard VALUES (1)"));
        execSql(QStringLiteral(
            "CREATE TABLE m6_commit_ref ("
            "id INTEGER PRIMARY KEY, "
            "guard INTEGER REFERENCES m6_commit_guard(id) "
            "DEFERRABLE INITIALLY DEFERRED)"));
        installTrigger(QStringLiteral("m6_fail_on_commit"),
            QStringLiteral("AFTER DELETE ON ngoma_models_Post BEGIN "
                           "INSERT INTO m6_commit_ref VALUES (OLD._id, 999); END;"));
        const QString before = databaseSnapshot();
        resetSignals();
        const bool failed = publications.removePost(postId);
        check(!failed && !publications.lastError().isEmpty()
                  && postsSignals == 0 && commentsSignals == 0
                  && databaseSnapshot() == before,
              "9. COMMIT échoué : false, lastError, aucun signal, état initial restauré.");
        dropTrigger(QStringLiteral("m6_fail_on_commit"));
        execSql(QStringLiteral("DROP TABLE m6_commit_ref"));
        execSql(QStringLiteral("DROP TABLE m6_commit_guard"));
        tdb.executeSQL("PRAGMA foreign_keys = OFF");
        tdb.executeSQL("PRAGMA defer_foreign_keys = OFF");
        resetSignals();
        check(publications.removePost(postId) && postsSignals == 1 && commentsSignals == 1,
              "9bis. removePost réussi après retrait de l'injection de COMMIT.");
    }

    // 10. Prévention des transactions imbriquées sur createGroup.
    {
        auto &tdb = ai::tambo::tmodeler::TModeler::getInstance().geTdb("");
        const QString before = databaseSnapshot();
        check(tdb.executeSQL("BEGIN"),
              "10. Transaction externe ouverte sur la connexion TModeler.");
        resetSignals();
        const int id = messaging.createGroup(
            QStringLiteral("Groupe Imbriqué"), QString(), {bobId});
        check(id <= 0 && !messaging.lastError().isEmpty() && convSignals == 0,
              "10a. BEGIN imbriqué refusé : retour 0, lastError, aucun signal.");
        check(tdb.executeSQL("ROLLBACK") && databaseSnapshot() == before,
              "10b. Transaction externe intacte et annulable.");
        resetSignals();
        const int okId = messaging.createGroup(
            QStringLiteral("Groupe Imbriqué"), QString(), {bobId});
        check(okId > 0 && convSignals == 1,
              "10c. createGroup réussi après fermeture de la transaction externe.");
    }

    qInfo().noquote() << "========== RESULTAT ==========";
    if (failures == 0) {
        qInfo().noquote() << "TOUS LES TESTS D'ATOMICITE M6 ONT REUSSI.";
        return 0;
    }
    qWarning().noquote() << failures << "TEST(S) EN ECHEC.";
    return 1;
}
