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
#include <QtQml/qqml.h>

#include "MessagingBridge.hpp"
#include "accounts/AccountBridge.hpp"
#include "models.h"

namespace {

int failures = 0;

void check(bool condition, const QString &message)
{
    if (condition) {
        qInfo().noquote() << "[OK]" << message;
    } else {
        ++failures;
        qWarning().noquote() << "[ECHEC]" << message;
    }
}

int conversationCount(const QVariantList &conversations)
{
    return conversations.size();
}

int conversationIdForPeer(const QVariantList &conversations, int peerUserId)
{
    for (const QVariant &item : conversations) {
        const QVariantMap map = item.toMap();
        if (map.value("peerUserId").toInt() == peerUserId)
            return map.value("id").toInt();
    }
    return 0;
}

int rawConversationCount(const QString &databasePath)
{
    int count = -1;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(
            QStringLiteral("QSQLITE"), QStringLiteral("direct-test-readonly"));
        db.setDatabaseName(databasePath);
        if (db.open()) {
            QSqlQuery query(db);
            if (query.exec(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Conversation")) &&
                query.next()) {
                count = query.value(0).toInt();
            }
            query.clear();
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(QStringLiteral("direct-test-readonly"));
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

    // Isolation complète : HOME, médias, QSettings et base SQLite temporaire.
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
    app.setApplicationName(QStringLiteral("NGomaDirectConversationTest"));

    const QString databasePath =
        temporaryDirectory.filePath(QStringLiteral("ngoma-direct-test.db"));
    initTModeler(databasePath);

    AccountBridge accounts;
    MessagingBridge messaging;
    QObject::connect(&accounts, &AccountBridge::currentUserChanged,
                     &messaging, &MessagingBridge::setCurrentUserId);

    const auto registerUser = [&](const QString &name, const QString &email) {
        const QVariantMap result = accounts.registerUser(
            name, email, QString(), QStringLiteral("secret123"));
        return result.value("userId").toInt();
    };

    const int aliceId = registerUser(QStringLiteral("Alice"),
                                     QStringLiteral("alice@example.test"));
    const int bobId = registerUser(QStringLiteral("Melissa"),
                                   QStringLiteral("bob@example.test"));
    const int carolId = registerUser(QStringLiteral("Melissa"),
                                     QStringLiteral("carol@example.test"));
    const int daveId = registerUser(QStringLiteral("Dave"),
                                    QStringLiteral("dave@example.test"));
    const int inactiveId = registerUser(QStringLiteral("Inactive"),
                                        QStringLiteral("inactive@example.test"));

    check(aliceId > 0 && bobId > 0 && carolId > 0 && daveId > 0 && inactiveId > 0,
          "Les utilisateurs de test (dont deux homonymes Melissa) sont créés sur la base temporaire.");

    accounts.deactivateAccount();  // désactive "Inactive" et ferme sa session
    accounts.login(QStringLiteral("alice@example.test"), QStringLiteral("secret123"));
    messaging.setCurrentUserId(aliceId);

    check(accounts.currentUserId() == aliceId && messaging.currentUserId() == aliceId,
          "Alice est connectée et les bridges partagent son identifiant.");

    // 1. Ouverture d'une conversation avec un utilisateur existant.
    const int convAliceBob = messaging.createDirectConversation(bobId);
    check(convAliceBob > 0,
          "Création d'une conversation directe par identifiant (Alice -> Bob).");

    QVariantList aliceConversations = messaging.loadConversations();
    check(conversationIdForPeer(aliceConversations, bobId) == convAliceBob,
          "La conversation créée est identifiée par peerUserId = bobId.");

    // Historique : un message est envoyé puis conservé lors des réutilisations.
    check(messaging.addMessage(convAliceBob, aliceId, QStringLiteral("Bonjour Bob"), 0),
          "Envoi d'un message dans la conversation Alice/Bob.");
    check(messaging.loadMessages().size() == 1,
          "Le message est persisté dans la base temporaire.");

    // 3. Réutilisation d'une conversation existante, sans doublon.
    const int reusedAliceBob = messaging.createDirectConversation(bobId);
    check(reusedAliceBob == convAliceBob,
          "Réutilisation de la conversation existante pour le même couple d'identifiants.");
    check(aliceConversations.size() == 1 &&
              conversationCount(messaging.loadConversations()) == 1 &&
              rawConversationCount(databasePath) == 1,
          "Aucune conversation dupliquée en mémoire ni en SQLite.");
    check(messaging.loadMessages().size() == 1,
          "L'historique est conservé après réutilisation.");

    // 4. Deux utilisateurs portant le même nom ("Melissa") -> deux conversations distinctes.
    const int convAliceCarol = messaging.createDirectConversation(carolId);
    check(convAliceCarol > 0 && convAliceCarol != convAliceBob,
          "Les homonymes Melissa (bobId, carolId) donnent deux conversations distinctes.");
    aliceConversations = messaging.loadConversations();
    check(conversationIdForPeer(aliceConversations, bobId) == convAliceBob &&
              conversationIdForPeer(aliceConversations, carolId) == convAliceCarol,
          "Chaque conversation pointe vers le bon peerUserId.");
    check(aliceConversations.size() == 2 && rawConversationCount(databasePath) == 2,
          "Aucune conversation supplémentaire créée pour les homonymes.");

    // 2. Création avec un nouvel utilisateur, depuis l'autre côté de la relation.
    messaging.setCurrentUserId(bobId);
    const int convBobDave = messaging.createDirectConversation(daveId);
    check(convBobDave > 0,
          "Création d'une conversation avec un nouvel utilisateur (Bob -> Dave).");
    check(messaging.createDirectConversation(aliceId) == convAliceBob,
          "Réutilisation symétrique de la conversation Alice/Bob depuis Bob.");
    check(rawConversationCount(databasePath) == 3,
          "Trois conversations au total après création depuis Bob.");
    messaging.setCurrentUserId(aliceId);

    // 6. Identifiants invalides : aucune création, message d'erreur renseigné.
    const int beforeInvalid = rawConversationCount(databasePath);
    const int invalidIds[] = { 0, -5, aliceId, 999999, inactiveId };
    for (int invalidId : invalidIds) {
        const int result = messaging.createDirectConversation(invalidId);
        check(result == 0 && !messaging.lastError().isEmpty(),
              QStringLiteral("Identifiant invalide %1 refusé avec message d'erreur.")
                  .arg(invalidId));
    }
    check(rawConversationCount(databasePath) == beforeInvalid,
          "Aucune conversation créée pour des identifiants invalides.");

    // 5. L'ancien chemin par nom ne crée pas non plus de doublon.
    const int byName = messaging.createConversation(QStringLiteral("Melissa"));
    check(byName == convAliceBob || byName == convAliceCarol,
          "L'ancien chemin par nom réutilise une conversation existante sans doublon.");
    check(rawConversationCount(databasePath) == beforeInvalid,
          "Le nombre de conversations reste inchangé après résolution par nom.");

    // 7. Façade QML (AppBridge.qml) : validation de session et d'identifiant.
    qmlRegisterSingletonInstance("models", 1, 0, "Accounts", &accounts);
    const QUrl singletonUrl = QUrl::fromLocalFile(
        QStringLiteral(QML_APPBRIDGE_PATH));
    const int qmlTypeId = qmlRegisterSingletonType(
        singletonUrl, "ai.tambo.foundation.ngoma.test", 1, 0, "AppBridge");
    check(qmlTypeId > 0, "AppBridge.qml enregistré comme singleton QML de test.");

    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("MessagingBridge"), &messaging);
    const QByteArray harness =
        "import QtQuick\n"
        "import ai.tambo.foundation.ngoma.test 1.0\n"
        "QtObject {\n"
        "    function callCreate(uid) { return AppBridge.createDirectConversation(uid) }\n"
        "    function getError() { return AppBridge.lastError }\n"
        "    function count() { return AppBridge.conversations.length }\n"
        "    function doLogout() { AppBridge.logout() }\n"
        "    function doLogin(user, pass) { return !!AppBridge.login(user, pass) }\n"
        "}\n";
    QQmlComponent component(&engine);
    component.setData(harness, QUrl(QStringLiteral("qrc:/direct-conversation-harness.qml")));
    QObject *harnessObject = component.create();
    check(harnessObject != nullptr,
          QStringLiteral("Chargement du harnais QML : %1")
              .arg(component.isError() ? component.errorString()
                                       : QStringLiteral("ok")));

    if (harnessObject) {
        auto eval = [&](const QString &expression) {
            const QVariant value = QQmlExpression(
                engine.rootContext(), harnessObject, expression).evaluate();
            return value;
        };

        check(eval(QStringLiteral("callCreate(0)")).toInt() == 0,
              "La façade QML refuse un identifiant 0.");
        check(!eval(QStringLiteral("getError()")).toString().isEmpty(),
              "La façade QML renseigne lastError sur identifiant invalide.");

        check(eval(QStringLiteral("callCreate(%1)").arg(bobId)).toInt() == convAliceBob,
              "La façade QML réutilise la conversation Alice/Bob par identifiant.");
        check(eval(QStringLiteral("count()")).toInt() == 2,
              "La façade QML recharge les conversations sans doublon.");
        check(eval(QStringLiteral("callCreate(%1)").arg(carolId)).toInt() == convAliceCarol,
              "La façade QML ouvre la conversation de l'homonyme carolId.");
        check(eval(QStringLiteral("count()")).toInt() == 2,
              "Aucune conversation supplémentaire après ouverture via la façade QML.");

        eval(QStringLiteral("doLogout()"));
        check(eval(QStringLiteral("callCreate(%1)").arg(bobId)).toInt() == 0 &&
                  !eval(QStringLiteral("getError()")).toString().isEmpty(),
              "La façade QML refuse la création hors session.");
        check(eval(QStringLiteral("doLogin('alice@example.test', 'secret123')")).toBool(),
              "La façade QML restaure la session d'Alice.");
        check(eval(QStringLiteral("callCreate(%1)").arg(bobId)).toInt() == convAliceBob,
              "La façade QML réutilise la conversation après reconnexion.");

        delete harnessObject;
    }

    qInfo().noquote() << "========== RESULTAT ==========";
    if (failures == 0) {
        qInfo().noquote() << "TOUS LES TESTS DE CONVERSATION DIRECTE ONT REUSSI.";
        return 0;
    }
    qWarning().noquote() << failures << "TEST(S) EN ECHEC.";
    return 1;
}
