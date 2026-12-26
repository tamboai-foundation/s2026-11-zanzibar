#include <QDebug>
#include <QDir>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlExpression>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include "MessagingBridge.hpp"
#include "accounts/AccountBridge.hpp"
#include "models.h"

namespace {

int failures = 0;
int convSignals = 0;
int msgSignals = 0;

struct FlagCase {
    QString column;
    QString property;
    QString qmlMethod;
};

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

QVariantMap conversationById(const QVariantList &list, int id)
{
    for (const QVariant &item : list) {
        const QVariantMap map = item.toMap();
        if (map.value("id").toInt() == id)
            return map;
    }
    return {};
}

QVariantMap messageById(const QVariantList &list, int id)
{
    for (const QVariant &item : list) {
        const QVariantMap map = item.toMap();
        if (map.value("id").toInt() == id)
            return map;
    }
    return {};
}

int messageIdByText(const QVariantList &list, const QString &text)
{
    for (const QVariant &item : list) {
        const QVariantMap map = item.toMap();
        if (map.value("text").toString() == text)
            return map.value("id").toInt();
    }
    return 0;
}

int reactionRowsForMessage(const QString &databasePath, int messageId)
{
    int count = -1;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(
            QStringLiteral("QSQLITE"), QStringLiteral("m4-readonly"));
        db.setDatabaseName(databasePath);
        if (db.open()) {
            QSqlQuery query(db);
            if (query.prepare(QStringLiteral(
                    "SELECT COUNT(*) FROM ngoma_models_Reaction WHERE message = ?"))) {
                query.addBindValue(messageId);
                if (query.exec() && query.next())
                    count = query.value(0).toInt();
            }
            query.clear();
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(QStringLiteral("m4-readonly"));
    return count;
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
    app.setApplicationName(QStringLiteral("NGomaReliabilityTest"));

    const QString databasePath =
        temporaryDirectory.filePath(QStringLiteral("ngoma-reliability-test.db"));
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

    // AppBridge.qml conservé et fonctionnel (Mission 3).
    qmlRegisterSingletonInstance("models", 1, 0, "Accounts", &accounts);
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("MessagingBridge"), &messaging);
    QQmlComponent appBridgeComponent(
        &engine, QUrl::fromLocalFile(QStringLiteral(QML_APPBRIDGE_PATH)));
    QObject *appBridge = appBridgeComponent.create();
    check(appBridge != nullptr,
          QStringLiteral("AppBridge.qml chargé : %1")
              .arg(appBridgeComponent.isError() ? appBridgeComponent.errorString()
                                                : QStringLiteral("ok")));
    if (!appBridge)
        return 1;

    auto qmlCall = [&](const QString &expression) {
        QQmlExpression expr(engine.rootContext(), appBridge, expression);
        const QVariant value = expr.evaluate();
        if (expr.hasError())
            qWarning().noquote() << "[ERREUR QML]" << expression
                                 << expr.error().toString();
        return value;
    };

    // Groupe de test : Alice (owner), Bob et Carol (members).
    const int groupId = messaging.createGroup(
        QStringLiteral("Groupe Fiabilité"), QStringLiteral("Test"), {bobId, carolId});
    check(groupId > 0, "Groupe de test créé.");
    resetSignals();

    check(messaging.addMessage(groupId, aliceId, QStringLiteral("Message d'Alice"), 0),
          "Alice publie un message.");
    const int aliceMsgId = messageIdByText(messaging.loadMessages(),
                                           QStringLiteral("Message d'Alice"));
    loginAs(bobId, QStringLiteral("bob@example.test"));
    check(messaging.addMessage(groupId, bobId, QStringLiteral("Message de Bob"), 0),
          "Bob publie un message.");
    const int bobMsgId = messageIdByText(messaging.loadMessages(),
                                         QStringLiteral("Message de Bob"));
    check(aliceMsgId > 0 && bobMsgId > 0, "Identifiants des messages récupérés.");
    resetSignals();

    // 1. Modification de son propre message (via AppBridge.qml, signaux M3).
    check(qmlCall(QStringLiteral("edit(%1, 'Message de Bob modifié')").arg(bobMsgId)).toBool() &&
              msgSignals == 1 && convSignals == 0 &&
              messageById(messaging.loadMessages(), bobMsgId).value("text").toString() ==
                  QStringLiteral("Message de Bob modifié"),
          "1. Bob modifie son propre message ; messagesChanged émis une fois.");

    // 6. Ajout d'une réaction à un message actif (avant suppression de bobMsgId).
    resetSignals();
    check(qmlCall(QStringLiteral("react(%1, '👍')").arg(bobMsgId)).toBool() &&
              msgSignals == 1 &&
              messageById(messaging.loadMessages(), bobMsgId)
                  .value("reactions").toMap().value("👍").toInt() == 1,
          "6. Réaction ajoutée sur un message actif ; messagesChanged émis.");

    // 3. Suppression de son propre message + cohérence des réactions.
    resetSignals();
    check(qmlCall(QStringLiteral("remove(%1)").arg(bobMsgId)).toBool() &&
              msgSignals == 1 &&
              messageById(messaging.loadMessages(), bobMsgId).value("deleted").toBool(),
          "3. Bob supprime son propre message ; messagesChanged émis.");
    check(reactionRowsForMessage(databasePath, bobMsgId) == 0 &&
              messageById(messaging.loadMessages(), bobMsgId)
                  .value("reactions").toMap().isEmpty(),
          "3bis. Les réactions du message supprimé sont nettoyées en SQLite et à l'affichage.");

    // 7. Tentative de réaction sur un message supprimé.
    resetSignals();
    check(!messaging.reactMessage(bobMsgId, QStringLiteral("❤️")) &&
              !messaging.lastError().isEmpty() && msgSignals == 0,
          "7. Réaction sur un message supprimé refusée, lastError renseigné, aucun signal.");

    // 2. Tentative de modification du message d'un autre utilisateur.
    resetSignals();
    check(!messaging.editMessage(aliceMsgId, QStringLiteral("Tentative de Bob")) &&
              !messaging.lastError().isEmpty() && msgSignals == 0 &&
              messageById(messaging.loadMessages(), aliceMsgId).value("text").toString() ==
                  QStringLiteral("Message d'Alice"),
          "2. Modification du message d'Alice par Bob refusée ; données préservées.");

    // 4. Tentative de suppression du message d'un autre utilisateur.
    resetSignals();
    check(!messaging.removeMessage(aliceMsgId) &&
              !messaging.lastError().isEmpty() && msgSignals == 0 &&
              !messageById(messaging.loadMessages(), aliceMsgId).value("deleted").toBool(),
          "4. Suppression du message d'Alice par Bob refusée ; données préservées.");

    // 5. Tentative d'action après avoir quitté la conversation.
    loginAs(aliceId, QStringLiteral("alice@example.test"));
    check(messaging.addMessage(groupId, aliceId, QStringLiteral("Message après départ"), 0),
          "Préparation : Alice publie un message pour tester un ancien membre.");
    const int postLeaveMsgId = messageIdByText(messaging.loadMessages(),
                                               QStringLiteral("Message après départ"));
    loginAs(bobId, QStringLiteral("bob@example.test"));
    check(messaging.leaveConversation(groupId), "Bob quitte la conversation.");
    resetSignals();
    check(!messaging.editMessage(postLeaveMsgId, QStringLiteral("Ancien membre")) &&
              !messaging.removeMessage(postLeaveMsgId) &&
              !messaging.reactMessage(postLeaveMsgId, QStringLiteral("👍")) &&
              !messaging.lastError().isEmpty() && msgSignals == 0 && convSignals == 0,
          "5. Ancien membre : modification, suppression et réaction toutes refusées sans signal.");
    loginAs(aliceId, QStringLiteral("alice@example.test"));
    check(!messageById(messaging.loadMessages(), postLeaveMsgId).value("deleted").toBool() &&
              messageById(messaging.loadMessages(), postLeaveMsgId).value("text").toString() ==
                  QStringLiteral("Message après départ"),
          "5bis. Les messages sont intacts après la tentative de l'ancien membre.");

    // 9. Les trois colonnes autorisées par setConvFlag() (via AppBridge.qml).
    const QList<FlagCase> allowedFlags = {
        {QStringLiteral("pinned"), QStringLiteral("pinned"), QStringLiteral("setPinned")},
        {QStringLiteral("muted"), QStringLiteral("muted"), QStringLiteral("setMuted")},
        {QStringLiteral("archived"), QStringLiteral("archived"), QStringLiteral("setArchived")}
    };
    for (const auto &flag : allowedFlags) {
        resetSignals();
        const bool onOk = qmlCall(QStringLiteral("%1(%2, true)").arg(flag.qmlMethod).arg(groupId)).toBool() &&
                          convSignals == 1 &&
                          conversationById(messaging.loadConversations(), groupId)
                              .value(flag.property).toBool();
        resetSignals();
        const bool offOk = qmlCall(QStringLiteral("%1(%2, false)").arg(flag.qmlMethod).arg(groupId)).toBool() &&
                           convSignals == 1 &&
                           !conversationById(messaging.loadConversations(), groupId)
                                .value(flag.property).toBool();
        check(onOk && offOk,
              QStringLiteral("9. Colonne autorisée %1 acceptée et synchronisée.")
                  .arg(flag.column));
    }

    // 10. Refus des colonnes non autorisées.
    const QStringList forbiddenColumns = {
        QStringLiteral("role"),
        QStringLiteral("unread"),
        QStringLiteral(""),
        QStringLiteral("pinned; DROP TABLE ngoma_models_Conversation")
    };
    for (const QString &column : forbiddenColumns) {
        resetSignals();
        check(!messaging.setConvFlag(groupId, column, true) &&
                  !messaging.lastError().isEmpty() && convSignals == 0,
              QStringLiteral("10. Colonne refusée « %1 » sans signal.").arg(column));
    }

    // 11. onlyAdminsCanPost dans les deux configurations (canal existant).
    const int channelId = messaging.createChannel(
        QStringLiteral("Canal Test"), QStringLiteral("Test"), false);
    check(channelId > 0 && messaging.addConversationMember(channelId, bobId),
          "Canal existant créé avec Bob comme membre simple.");
    loginAs(bobId, QStringLiteral("bob@example.test"));
    resetSignals();
    check(!messaging.addMessage(channelId, bobId, QStringLiteral("Bob admin only"), 0) &&
              !messaging.lastError().isEmpty() && msgSignals == 0,
          "11a. onlyAdminsCanPost=true : membre simple refusé.");
    loginAs(aliceId, QStringLiteral("alice@example.test"));
    check(messaging.addMessage(channelId, aliceId, QStringLiteral("Alice admin only"), 0),
          "11b. onlyAdminsCanPost=true : propriétaire autorisé.");

    check(messaging.updateConversationInfo(channelId, QStringLiteral("Canal Test"),
                                           QStringLiteral("Test"), false),
          "onlyAdminsCanPost désactivé par le propriétaire.");
    loginAs(bobId, QStringLiteral("bob@example.test"));
    resetSignals();
    check(messaging.addMessage(channelId, bobId, QStringLiteral("Bob membre autorisé"), 0) &&
              msgSignals == 1 && convSignals == 1,
          "11c. onlyAdminsCanPost=false : membre autorisé ; signaux M3 émis.");

    loginAs(aliceId, QStringLiteral("alice@example.test"));
    check(messaging.updateConversationInfo(channelId, QStringLiteral("Canal Test"),
                                           QStringLiteral("Test"), true),
          "onlyAdminsCanPost réactivé par le propriétaire.");
    loginAs(bobId, QStringLiteral("bob@example.test"));
    resetSignals();
    check(!messaging.addMessage(channelId, bobId, QStringLiteral("Bob refusé à nouveau"), 0) &&
              !messaging.lastError().isEmpty() && msgSignals == 0,
          "11d. onlyAdminsCanPost=true à nouveau : membre simple refusé.");
    loginAs(aliceId, QStringLiteral("alice@example.test"));

    // 8. Échec d'une opération SQLite : répertoire de la base temporaire en lecture seule.
    //    SQLite ne peut plus créer son journal : chaque écriture échoue sans altérer les données.
    {
        const QString dbDirPath = temporaryDirectory.path();
        const QFileDevice::Permissions originalPermissions =
            QFile::permissions(dbDirPath);
        const bool readOnly = QFile::setPermissions(
            dbDirPath,
            QFileDevice::ReadOwner | QFileDevice::ExeOwner |
            QFileDevice::ReadGroup | QFileDevice::ExeGroup |
            QFileDevice::ReadOther | QFileDevice::ExeOther);
        check(readOnly, "8. Répertoire de la base temporaire passé en lecture seule.");

        resetSignals();
        const bool readFailed = !messaging.markRead(groupId) &&
                                !messaging.lastError().isEmpty();
        const bool flagFailed = !messaging.setConvFlag(groupId, QStringLiteral("pinned"), true) &&
                                !messaging.lastError().isEmpty();
        const bool unreadFailed = !messaging.markUnread(groupId) &&
                                  !messaging.lastError().isEmpty();
        const bool incFailed = !messaging.incrementUnread(groupId) &&
                               !messaging.lastError().isEmpty();
        const bool addFailed = !messaging.addMessage(
                                   groupId, aliceId, QStringLiteral("Échec attendu"), 0) &&
                               !messaging.lastError().isEmpty();
        const bool updateFailed = !messaging.updateConversationInfo(
                                      groupId, QStringLiteral("Échec"),
                                      QStringLiteral("Échec"), false) &&
                                  !messaging.lastError().isEmpty();
        const bool deleteFailed = !messaging.deleteConversation(groupId) &&
                                  !messaging.lastError().isEmpty();
        check(readFailed && flagFailed && unreadFailed && incFailed &&
                  addFailed && updateFailed && deleteFailed,
              "8a. Échecs SQLite : toutes les opérations retournent false avec lastError.");
        check(convSignals == 0 && msgSignals == 0,
              "8b. Aucun signal de réussite émis en cas d'échec SQLite.");
        check(conversationById(messaging.loadConversations(), groupId)
                    .value("title").toString() == QStringLiteral("Groupe Fiabilité") &&
                  messageIdByText(messaging.loadMessages(),
                                  QStringLiteral("Échec attendu")) == 0 &&
                  messageIdByText(messaging.loadMessages(),
                                  QStringLiteral("Message après départ")) > 0,
              "8c. Données déjà enregistrées préservées après les échecs.");
        check(!qmlCall(QStringLiteral("setPinned(%1, true)").arg(groupId)).toBool() &&
                  !qmlCall(QStringLiteral("lastError")).toString().isEmpty(),
              "8d. L'erreur est propagée jusqu'à AppBridge.lastError pour l'interface.");

        QFile::setPermissions(dbDirPath, originalPermissions);
    }

    resetSignals();
    check(messaging.markRead(groupId) && convSignals == 1 &&
              conversationById(messaging.loadConversations(), groupId)
                  .value("unread").toInt() == 0,
          "8e. Après restauration des droits, les opérations normales reprennent (signaux M3).");

    delete appBridge;

    qInfo().noquote() << "========== RESULTAT ==========";
    if (failures == 0) {
        qInfo().noquote() << "TOUS LES TESTS DE FIABILITE ONT REUSSI.";
        return 0;
    }
    qWarning().noquote() << failures << "TEST(S) EN ECHEC.";
    return 1;
}
