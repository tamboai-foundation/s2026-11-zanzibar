#include <functional>

#include <QDebug>
#include <QDir>
#include <QGuiApplication>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QStringList>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariantMap>

#include "MessagingBridge.hpp"
#include "accounts/AccountBridge.hpp"
#include "modeler/TModeler.h"
#include "models.h"

namespace {

int failures = 0;
int convSignals = 0;
int msgSignals = 0;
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
    msgSignals = 0;
}

QSqlDatabase openConnection(const QString &name)
{
    QSqlDatabase db = QSqlDatabase::addDatabase(
        QStringLiteral("QSQLITE"), name);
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
    QSqlDatabase db = openConnection(QStringLiteral("m4b-scalar"));
    if (db.isOpen()) {
        QSqlQuery q(db);
        if (q.exec(sql) && q.next())
            value = q.value(0).toInt();
        q.clear();
    }
    closeConnection(QStringLiteral("m4b-scalar"));
    return value;
}

void execSql(const QString &sql)
{
    QSqlDatabase db = openConnection(QStringLiteral("m4b-exec"));
    if (db.isOpen()) {
        QSqlQuery q(db);
        if (!q.exec(sql))
            qWarning() << "[ERREUR SQL]" << sql << q.lastError().text();
        q.clear();
    }
    closeConnection(QStringLiteral("m4b-exec"));
}

// Empreinte déterministe de l'intégralité des tables métier concernées.
QString databaseSnapshot()
{
    QString snapshot;
    const QStringList tables = {
        QStringLiteral("ngoma_models_User"),
        QStringLiteral("ngoma_models_Conversation"),
        QStringLiteral("ngoma_models_ConversationMember"),
        QStringLiteral("ngoma_models_Message"),
        QStringLiteral("ngoma_models_Reaction")
    };
    QSqlDatabase db = openConnection(QStringLiteral("m4b-snapshot"));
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
    closeConnection(QStringLiteral("m4b-snapshot"));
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

int messageIdByText(const QString &text)
{
    return scalarInt(QStringLiteral(
        "SELECT _id FROM ngoma_models_Message WHERE text = '%1'").arg(text));
}

struct GroupSetup {
    int conversationId = 0;
    int aliceMember = 0;
    int bobMember = 0;
    int carolMember = 0;
};

GroupSetup createGroupSetup(MessagingBridge &messaging,
                            const QString &title,
                            const QVariantList &memberIds,
                            int aliceId,
                            int bobId,
                            int carolId)
{
    GroupSetup setup;
    setup.conversationId = messaging.createGroup(title, QString(), memberIds);
    setup.aliceMember = scalarInt(
        QStringLiteral("SELECT _id FROM ngoma_models_ConversationMember "
                       "WHERE conversation=%1 AND user=%2")
            .arg(setup.conversationId).arg(aliceId));
    setup.bobMember = scalarInt(
        QStringLiteral("SELECT _id FROM ngoma_models_ConversationMember "
                       "WHERE conversation=%1 AND user=%2")
            .arg(setup.conversationId).arg(bobId));
    setup.carolMember = scalarInt(
        QStringLiteral("SELECT _id FROM ngoma_models_ConversationMember "
                       "WHERE conversation=%1 AND user=%2")
            .arg(setup.conversationId).arg(carolId));
    return setup;
}

// Exécute un scénario complet : échec intermédiaire -> intégrité -> retrait du trigger -> succès.
void runScenario(MessagingBridge &messaging,
                 const QString &label,
                 const QString &triggerName,
                 const QString &triggerSql,
                 const std::function<bool()> &operation,
                 int expectedConvOnSuccess,
                 int expectedMsgOnSuccess)
{
    const QString before = databaseSnapshot();
    installTrigger(triggerName, triggerSql);

    resetSignals();
    const bool failed = operation();
    check(!failed && !messaging.lastError().isEmpty(),
          label + QStringLiteral(" : retour false, lastError renseigné."));
    check(convSignals == 0 && msgSignals == 0,
          label + QStringLiteral(" : aucun signal après rollback."));
    check(databaseSnapshot() == before,
          label + QStringLiteral(" : état SQLite identique à l'état initial après rollback."));

    dropTrigger(triggerName);
    resetSignals();
    const bool succeeded = operation();
    check(succeeded && convSignals == expectedConvOnSuccess &&
              msgSignals == expectedMsgOnSuccess,
          label + QStringLiteral(" : succès après retrait du trigger avec signaux attendus."));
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
    QSettings::setPath(QSettings::IniFormat,
                       QSettings::UserScope,
                       QDir(temporaryDirectory.path()).filePath("settings"));

    QGuiApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("TAMBOai"));
    app.setApplicationName(QStringLiteral("NGomaAtomicityTest"));

    databasePath =
        temporaryDirectory.filePath(QStringLiteral("ngoma-atomicity-test.db"));
    initTModeler(databasePath);

    AccountBridge accounts;
    MessagingBridge messaging;
    QObject::connect(&accounts, &AccountBridge::currentUserChanged,
                     &messaging, &MessagingBridge::setCurrentUserId);
    QObject::connect(&messaging, &MessagingBridge::conversationsChanged,
                     []() { ++convSignals; });
    QObject::connect(&messaging, &MessagingBridge::messagesChanged,
                     []() { ++msgSignals; });

    const auto registerUser = [&](const QString &name, const QString &email) {
        return accounts.registerUser(
            name, email, QString(), QStringLiteral("secret123"))
            .value("userId").toInt();
    };
    const int aliceId = registerUser(QStringLiteral("Alice"),
                                     QStringLiteral("alice@example.test"));
    const int bobId = registerUser(QStringLiteral("Bob"),
                                   QStringLiteral("bob@example.test"));
    const int carolId = registerUser(QStringLiteral("Carol"),
                                     QStringLiteral("carol@example.test"));
    check(aliceId > 0 && bobId > 0 && carolId > 0,
          "Utilisateurs de test créés sur la base temporaire isolée.");

    const auto loginAs = [&](int userId, const QString &email) {
        accounts.login(email, QStringLiteral("secret123"));
        messaging.setCurrentUserId(userId);
    };
    loginAs(aliceId, QStringLiteral("alice@example.test"));

    // 1. addMessage : échec sur le deuxième membre.
    {
        const auto s = createGroupSetup(
            messaging, QStringLiteral("S1"), {bobId, carolId},
            aliceId, bobId, carolId);
        const int firstUpdated = qMin(s.bobMember, s.carolMember);
        const int secondUpdated = qMax(s.bobMember, s.carolMember);
        runScenario(messaging,
            QStringLiteral("1. addMessage / 2e membre"),
            QStringLiteral("m4b_fail_second_member"),
            QStringLiteral("BEFORE UPDATE ON ngoma_models_ConversationMember "
                           "WHEN NEW._id = %1 BEGIN "
                           "SELECT RAISE(ABORT, 'injected second member'); END;")
                .arg(secondUpdated),
            [&]() { return messaging.addMessage(s.conversationId, aliceId,
                                                QStringLiteral("S1 msg"), 0); },
            1, 1);
        Q_UNUSED(firstUpdated);
    }

    // 2. addMessage : échec sur conversation.update().
    {
        const auto s = createGroupSetup(
            messaging, QStringLiteral("S2"), {bobId, carolId},
            aliceId, bobId, carolId);
        runScenario(messaging,
            QStringLiteral("2. addMessage / conversation.update"),
            QStringLiteral("m4b_fail_conversation_update"),
            QStringLiteral("BEFORE UPDATE ON ngoma_models_Conversation "
                           "WHEN NEW._id = %1 BEGIN "
                           "SELECT RAISE(ABORT, 'injected conversation update'); END;")
                .arg(s.conversationId),
            [&]() { return messaging.addMessage(s.conversationId, aliceId,
                                                QStringLiteral("S2 msg"), 0); },
            1, 1);
    }

    // 3. removeMessage : échec après suppression d'une réaction.
    {
        const auto s = createGroupSetup(
            messaging, QStringLiteral("S3"), {bobId, carolId},
            aliceId, bobId, carolId);
        messaging.addMessage(s.conversationId, aliceId,
                             QStringLiteral("S3 msg"), 0);
        const int msgId = messageIdByText(QStringLiteral("S3 msg"));
        loginAs(bobId, QStringLiteral("bob@example.test"));
        messaging.reactMessage(msgId, QStringLiteral("👍"));
        loginAs(carolId, QStringLiteral("carol@example.test"));
        messaging.reactMessage(msgId, QStringLiteral("❤️"));
        loginAs(aliceId, QStringLiteral("alice@example.test"));
        const int secondReaction = scalarInt(
            QStringLiteral("SELECT _id FROM ngoma_models_Reaction "
                           "WHERE message=%1 ORDER BY _id DESC LIMIT 1")
                .arg(msgId));
        runScenario(messaging,
            QStringLiteral("3. removeMessage / 2e réaction"),
            QStringLiteral("m4b_fail_second_reaction"),
            QStringLiteral("BEFORE DELETE ON ngoma_models_Reaction "
                           "WHEN OLD._id = %1 BEGIN "
                           "SELECT RAISE(ABORT, 'injected second reaction'); END;")
                .arg(secondReaction),
            [&]() { return messaging.removeMessage(msgId); },
            0, 1);
    }

    // 4. removeMessage : échec sur message.update().
    {
        const auto s = createGroupSetup(
            messaging, QStringLiteral("S4"), {bobId, carolId},
            aliceId, bobId, carolId);
        messaging.addMessage(s.conversationId, aliceId,
                             QStringLiteral("S4 msg"), 0);
        const int msgId = messageIdByText(QStringLiteral("S4 msg"));
        loginAs(bobId, QStringLiteral("bob@example.test"));
        messaging.reactMessage(msgId, QStringLiteral("👍"));
        loginAs(aliceId, QStringLiteral("alice@example.test"));
        runScenario(messaging,
            QStringLiteral("4. removeMessage / message.update"),
            QStringLiteral("m4b_fail_message_update"),
            QStringLiteral("BEFORE UPDATE ON ngoma_models_Message "
                           "WHEN NEW._id = %1 BEGIN "
                           "SELECT RAISE(ABORT, 'injected message update'); END;")
                .arg(msgId),
            [&]() { return messaging.removeMessage(msgId); },
            0, 1);
    }

    // 5. deleteConversation : échec sur un deuxième message.
    {
        const auto s = createGroupSetup(
            messaging, QStringLiteral("S5"), {bobId, carolId},
            aliceId, bobId, carolId);
        messaging.addMessage(s.conversationId, aliceId,
                             QStringLiteral("S5 msg1"), 0);
        messaging.addMessage(s.conversationId, aliceId,
                             QStringLiteral("S5 msg2"), 0);
        messaging.reactMessage(messageIdByText(QStringLiteral("S5 msg1")),
                               QStringLiteral("👍"));
        const int secondMsg = messageIdByText(QStringLiteral("S5 msg2"));
        runScenario(messaging,
            QStringLiteral("5. deleteConversation / 2e message"),
            QStringLiteral("m4b_fail_second_message_delete"),
            QStringLiteral("BEFORE DELETE ON ngoma_models_Message "
                           "WHEN OLD._id = %1 BEGIN "
                           "SELECT RAISE(ABORT, 'injected second message delete'); END;")
                .arg(secondMsg),
            [&]() { return messaging.deleteConversation(s.conversationId); },
            1, 1);
    }

    // 6. deleteConversation : échec sur un membre.
    {
        const auto s = createGroupSetup(
            messaging, QStringLiteral("S6"), {bobId, carolId},
            aliceId, bobId, carolId);
        messaging.addMessage(s.conversationId, aliceId,
                             QStringLiteral("S6 msg1"), 0);
        messaging.addMessage(s.conversationId, aliceId,
                             QStringLiteral("S6 msg2"), 0);
        messaging.reactMessage(messageIdByText(QStringLiteral("S6 msg1")),
                               QStringLiteral("👍"));
        const int secondMember = qMax(s.bobMember, s.carolMember);
        runScenario(messaging,
            QStringLiteral("6. deleteConversation / membre"),
            QStringLiteral("m4b_fail_member_delete"),
            QStringLiteral("BEFORE DELETE ON ngoma_models_ConversationMember "
                           "WHEN OLD._id = %1 BEGIN "
                           "SELECT RAISE(ABORT, 'injected member delete'); END;")
                .arg(secondMember),
            [&]() { return messaging.deleteConversation(s.conversationId); },
            1, 1);
    }

    // 7. deleteConversation : échec sur conversation.del().
    {
        const auto s = createGroupSetup(
            messaging, QStringLiteral("S7"), {bobId, carolId},
            aliceId, bobId, carolId);
        messaging.addMessage(s.conversationId, aliceId,
                             QStringLiteral("S7 msg1"), 0);
        messaging.reactMessage(messageIdByText(QStringLiteral("S7 msg1")),
                               QStringLiteral("👍"));
        runScenario(messaging,
            QStringLiteral("7. deleteConversation / conversation.del"),
            QStringLiteral("m4b_fail_conversation_delete"),
            QStringLiteral("BEFORE DELETE ON ngoma_models_Conversation "
                           "WHEN OLD._id = %1 BEGIN "
                           "SELECT RAISE(ABORT, 'injected conversation delete'); END;")
                .arg(s.conversationId),
            [&]() { return messaging.deleteConversation(s.conversationId); },
            1, 1);
    }

    // 8. removeConversationFromMyList : échec intermédiaire dans le nettoyage.
    {
        const int convId = messaging.createDirectConversation(bobId);
        messaging.addMessage(convId, aliceId,
                             QStringLiteral("S8 msg"), 0);
        const int msgId = messageIdByText(QStringLiteral("S8 msg"));
        messaging.reactMessage(msgId, QStringLiteral("👍"));
        // Ne laisser qu'Alice comme membre pour déclencher la branche de nettoyage.
        execSql(QStringLiteral("DELETE FROM ngoma_models_ConversationMember "
                               "WHERE conversation=%1 AND user=%2")
                    .arg(convId).arg(bobId));
        runScenario(messaging,
            QStringLiteral("8. removeConversationFromMyList / nettoyage"),
            QStringLiteral("m4b_fail_cleanup_message"),
            QStringLiteral("BEFORE DELETE ON ngoma_models_Message "
                           "WHEN OLD._id = %1 BEGIN "
                           "SELECT RAISE(ABORT, 'injected cleanup message'); END;")
                .arg(msgId),
            [&]() { return messaging.removeConversationFromMyList(convId); },
            1, 1);
        check(scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Conversation "
                                       "WHERE _id=%1").arg(convId)) == 0,
              "8bis. Le nettoyage final a bien supprimé la conversation orpheline.");
    }

    // 9. COMMIT échoué : contrainte FK différée violée au moment du COMMIT.
    {
        const auto s = createGroupSetup(
            messaging, QStringLiteral("S9"), {bobId, carolId},
            aliceId, bobId, carolId);
        auto &tdb = ai::tambo::tmodeler::TModeler::getInstance().geTdb("");
        check(tdb.executeSQL("PRAGMA foreign_keys = ON") &&
                  tdb.executeSQL("PRAGMA defer_foreign_keys = ON"),
              "9. Préparation : contraintes FK différées activées sur la connexion TModeler.");

        execSql(QStringLiteral("CREATE TABLE m4b_commit_guard (id INTEGER PRIMARY KEY)"));
        execSql(QStringLiteral("INSERT INTO m4b_commit_guard VALUES (1)"));
        execSql(QStringLiteral(
            "CREATE TABLE m4b_commit_ref ("
            "id INTEGER PRIMARY KEY, "
            "guard INTEGER REFERENCES m4b_commit_guard(id) "
            "DEFERRABLE INITIALLY DEFERRED)"));
        installTrigger(
            QStringLiteral("m4b_fail_on_commit"),
            QStringLiteral("AFTER INSERT ON ngoma_models_Message BEGIN "
                           "INSERT INTO m4b_commit_ref VALUES (NEW._id, 999); END;"));

        const QString before = databaseSnapshot();
        resetSignals();
        const bool failed = messaging.addMessage(
            s.conversationId, aliceId, QStringLiteral("S9 msg"), 0);
        check(!failed && !messaging.lastError().isEmpty() &&
                  convSignals == 0 && msgSignals == 0 &&
                  databaseSnapshot() == before,
              "9. COMMIT échoué : false, lastError, aucun signal, état initial restauré.");

        dropTrigger(QStringLiteral("m4b_fail_on_commit"));
        execSql(QStringLiteral("DROP TABLE m4b_commit_ref"));
        execSql(QStringLiteral("DROP TABLE m4b_commit_guard"));
        tdb.executeSQL("PRAGMA foreign_keys = OFF");
        tdb.executeSQL("PRAGMA defer_foreign_keys = OFF");

        resetSignals();
        check(messaging.addMessage(s.conversationId, aliceId,
                                   QStringLiteral("S9 msg"), 0) &&
                  convSignals == 1 && msgSignals == 1,
              "9bis. Opération réussie après retrait de l'injection de COMMIT.");
    }

    // 10. Aucune transaction imbriquée : BEGIN échoue proprement si une transaction externe est ouverte.
    {
        const auto s = createGroupSetup(
            messaging, QStringLiteral("S10"), {bobId, carolId},
            aliceId, bobId, carolId);
        auto &tdb = ai::tambo::tmodeler::TModeler::getInstance().geTdb("");
        const QString before = databaseSnapshot();
        check(tdb.executeSQL("BEGIN"),
              "10. Transaction externe ouverte sur la connexion TModeler.");
        resetSignals();
        check(!messaging.addMessage(s.conversationId, aliceId,
                                    QStringLiteral("S10 msg"), 0) &&
                  !messaging.lastError().isEmpty() &&
                  convSignals == 0 && msgSignals == 0,
              "10a. BEGIN imbriqué refusé : false, lastError, aucun signal.");
        check(tdb.executeSQL("ROLLBACK") && databaseSnapshot() == before,
              "10b. La transaction externe reste intacte et annulable.");
        resetSignals();
        check(messaging.addMessage(s.conversationId, aliceId,
                                   QStringLiteral("S10 msg"), 0) &&
                  convSignals == 1 && msgSignals == 1,
              "10c. Opération normale après fermeture de la transaction externe.");
    }

    qInfo().noquote() << "========== RESULTAT ==========";
    if (failures == 0) {
        qInfo().noquote() << "TOUS LES TESTS D'ATOMICITE ONT REUSSI.";
        return 0;
    }
    qWarning().noquote() << failures << "TEST(S) EN ECHEC.";
    return 1;
}
