#include <QDebug>
#include <QEventLoop>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTimer>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlExpression>
#include <QSettings>
#include <QSet>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqml.h>

#include "MessagingBridge.hpp"
#include "accounts/AccountBridge.hpp"
#include "publications/PublicationsBridge.hpp"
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

bool uniqueIds(const QVariantList &list)
{
    QSet<int> ids;
    for (const QVariant &item : list) {
        const int id = item.toMap().value("id").toInt();
        if (ids.contains(id))
            return false;
        ids.insert(id);
    }
    return true;
}

} // namespace

int main(int argc, char *argv[])
{
    QTemporaryDir temporaryDirectory;
    if (!temporaryDirectory.isValid()) {
        qCritical() << "[ERREUR] Impossible de créer le dossier temporaire.";
        return 1;
    }

    // Isolation complète : HOME, QSettings et base SQLite temporaire.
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
    app.setApplicationName(QStringLiteral("NGomaSignalsTest"));

    initTModeler(temporaryDirectory.filePath(QStringLiteral("ngoma-signals-test.db")));

    AccountBridge accounts;
    MessagingBridge messaging(
       nullptr,
       temporaryDirectory.filePath(QStringLiteral("ngoma-signals-test.db")));
    PublicationsBridge publications;
    QObject::connect(&accounts, &AccountBridge::currentUserChanged,
                     &messaging, &MessagingBridge::setCurrentUserId);
    QObject::connect(&accounts, &AccountBridge::currentUserChanged,
                     &publications, &PublicationsBridge::setCurrentUserId);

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

    accounts.login(QStringLiteral("alice@example.test"), QStringLiteral("secret123"));
    messaging.setCurrentUserId(aliceId);
    publications.setCurrentUserId(aliceId);

    // Enregistrement du singleton QML AppBridge.qml (module compilé) + Accounts.
    qmlRegisterSingletonInstance("models", 1, 0, "Accounts", &accounts);
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("MessagingBridge"), &messaging);
    engine.rootContext()->setContextProperty(QStringLiteral("PublicationsBridge"), &publications);

    QQmlComponent appBridgeComponent(
        &engine, QUrl::fromLocalFile(QStringLiteral(QML_APPBRIDGE_PATH)));
    QObject *appBridge = appBridgeComponent.create();
    check(appBridge != nullptr,
          QStringLiteral("AppBridge.qml chargé : %1")
              .arg(appBridgeComponent.isError() ? appBridgeComponent.errorString()
                                                : QStringLiteral("ok")));
    if (!appBridge) {
        qWarning() << appBridgeComponent.errorString();
        return 1;
    }

    auto call = [&](const QString &expression) {
        QQmlExpression expr(engine.rootContext(), appBridge, expression);
        const QVariant value = expr.evaluate();
        if (expr.hasError()) {
            qWarning().noquote() << "[ERREUR QML]" << expression
                                 << ":" << expr.error().toString();
        }
        return value;
    };
    const auto convs = [&]() { return call(QStringLiteral("conversations")).toList(); };
    const auto msgs = [&]() { return call(QStringLiteral("messages")).toList(); };

    int convSignals = 0;
    int msgSignals = 0;
    QObject::connect(&messaging, &MessagingBridge::conversationsChanged,
                     [&]() { ++convSignals; });
    QObject::connect(&messaging, &MessagingBridge::messagesChanged,
                     [&]() { ++msgSignals; });

    // 7. Création d'une conversation et signal associé (une seule actualisation).
    const int convId = messaging.createDirectConversation(bobId);
    check(convId > 0 && convSignals == 1 && msgSignals == 0,
          "Création d'une conversation : conversationsChanged émis une fois, aucun messagesChanged.");
    check(convs().size() == 1,
          "AppBridge reflète la conversation créée via le signal (sans reload manuel).");

    // 1. Envoi d'un message et actualisation de la conversation.
    convSignals = 0;
    msgSignals = 0;
    check(call(QStringLiteral("send(%1, 'Bonjour Bob', 0)").arg(convId)).toBool(),
          "Envoi d'un message via AppBridge.send.");
    check(msgSignals == 1 && convSignals == 1,
          "Envoi : messagesChanged et conversationsChanged émis une fois chacun.");
    const QVariantList afterSend = msgs();
    check(afterSend.size() == 1 &&
              messageById(afterSend, afterSend.at(0).toMap().value("id").toInt())
                  .value("text").toString() == QStringLiteral("Bonjour Bob"),
          "Le message envoyé apparaît dans AppBridge.messages.");
    const int messageId = afterSend.at(0).toMap().value("id").toInt();

    // 2. Modification d'un message.
    msgSignals = 0;
    convSignals = 0;
    check(call(QStringLiteral("edit(%1, 'Bonjour Bob modifié')").arg(messageId)).toBool(),
          "Modification d'un message via AppBridge.edit.");
    check(msgSignals == 1 && convSignals == 0,
          "Modification : messagesChanged émis une fois, aucun conversationsChanged.");
    check(messageById(msgs(), messageId).value("text").toString() ==
              QStringLiteral("Bonjour Bob modifié") &&
              messageById(msgs(), messageId).value("edited").toBool(),
          "Le texte modifié et le drapeau edited sont reflétés dans AppBridge.");

    // 4. Ajout, remplacement et retrait d'une réaction.
    msgSignals = 0;
    check(call(QStringLiteral("react(%1, '👍')").arg(messageId)).toBool(),
          "Ajout d'une réaction via AppBridge.react.");
    check(msgSignals == 1,
          "Ajout de réaction : messagesChanged émis une fois.");
    check(messageById(msgs(), messageId).value("reactions").toMap().value("👍").toInt() == 1,
          "Le compteur de réaction est reflété dans AppBridge.messages.");

    msgSignals = 0;
    check(call(QStringLiteral("react(%1, '❤️')").arg(messageId)).toBool(),
          "Remplacement de la réaction.");
    check(msgSignals == 1,
          "Remplacement de réaction : messagesChanged émis une fois.");
    check(messageById(msgs(), messageId).value("reactions").toMap().value("❤️").toInt() == 1,
          "La réaction remplacée est reflétée.");

    msgSignals = 0;
    check(call(QStringLiteral("react(%1, '❤️')").arg(messageId)).toBool(),
          "Retrait de la réaction.");
    check(msgSignals == 1,
          "Retrait de réaction : messagesChanged émis une fois.");
    check(messageById(msgs(), messageId).value("reactions").toMap().isEmpty(),
          "La réaction retirée disparaît d'AppBridge.messages.");

    // 5. Marquage comme lu et non lu.
    convSignals = 0;
    call(QStringLiteral("markUnread(%1)").arg(convId));
    check(convSignals == 1 && conversationById(convs(), convId).value("unread").toInt() == 1,
          "markUnread : conversationsChanged émis et unread reflété.");
    convSignals = 0;
    call(QStringLiteral("markRead(%1)").arg(convId));
    check(convSignals == 1 && conversationById(convs(), convId).value("unread").toInt() == 0,
          "markRead : conversationsChanged émis et unread remis à 0.");

    // 6. Épinglage, archivage et mise en sourdine.
    const QList<QPair<QString, QString>> flags = {
        {QStringLiteral("setPinned"), QStringLiteral("pinned")},
        {QStringLiteral("setArchived"), QStringLiteral("archived")},
        {QStringLiteral("setMuted"), QStringLiteral("muted")}
    };
    for (const auto &flag : flags) {
        convSignals = 0;
        call(QStringLiteral("%1(%2, true)").arg(flag.first).arg(convId));
        const bool on = convSignals == 1 &&
                        conversationById(convs(), convId).value(flag.second).toBool();
        convSignals = 0;
        call(QStringLiteral("%1(%2, false)").arg(flag.first).arg(convId));
        const bool off = convSignals == 1 &&
                         !conversationById(convs(), convId).value(flag.second).toBool();
        check(on && off,
              QStringLiteral("%1 : conversationsChanged émis et drapeau %2 synchronisé.")
                  .arg(flag.first, flag.second));
    }

    // 3. Suppression d'un message.
    msgSignals = 0;
    check(call(QStringLiteral("remove(%1)").arg(messageId)).toBool(),
          "Suppression d'un message via AppBridge.remove.");
    check(msgSignals == 1 &&
              messageById(msgs(), messageId).value("deleted").toBool(),
          "Suppression : messagesChanged émis et message marqué supprimé.");

    // 7bis. Création de groupe, modification des informations et membres.
    convSignals = 0;
    const int groupId = messaging.createGroup(
        QStringLiteral("Équipe"), QStringLiteral("Test"), {bobId});
    check(groupId > 0 && convSignals == 1,
          "Création d'un groupe : conversationsChanged émis une fois.");
    convSignals = 0;
    check(messaging.updateConversationInfo(groupId, QStringLiteral("Équipe 2"),
                                           QStringLiteral("Modifié"), false) &&
              convSignals == 1 &&
              conversationById(convs(), groupId).value("title").toString() ==
                  QStringLiteral("Équipe 2"),
          "Modification d'une conversation : conversationsChanged émis et titre à jour.");
    convSignals = 0;
    check(messaging.addConversationMember(groupId, carolId) && convSignals == 1,
          "Ajout d'un membre : conversationsChanged émis.");
    check(messaging.groupMembers(groupId).size() == 3,
          "Le nouveau membre apparaît dans groupMembers.");
    convSignals = 0;
    check(messaging.removeConversationMember(groupId, carolId) && convSignals == 1,
          "Retrait d'un membre : conversationsChanged émis.");
    check(messaging.groupMembers(groupId).size() == 2,
          "Le membre retiré disparaît de groupMembers.");

    // 8. Absence de doublons après plusieurs actualisations.
    const int conversationsBefore = convs().size();
    const int messagesBefore = msgs().size();
    for (int i = 0; i < 4; ++i) {
        call(QStringLiteral("reload()"));
        call(QStringLiteral("refreshConversation(%1)").arg(convId));
    }
    check(convs().size() == conversationsBefore && uniqueIds(convs()),
          "Aucun doublon de conversation après plusieurs rechargements.");
    check(msgs().size() == messagesBefore && uniqueIds(msgs()),
          "Aucun doublon de message après plusieurs rechargements.");

    // 9. Conservation de l'historique après rechargement.
    check(messageById(msgs(), messageId).value("text").toString() ==
              QStringLiteral("Bonjour Bob modifié") &&
              messageById(msgs(), messageId).value("deleted").toBool(),
          "L'historique (texte modifié et suppression logique) est conservé après rechargement.");

    // 10. Fonctionnement de tous les écrans utilisant AppBridge.qml.
    // Module QML temporaire calqué sur qml/ : singletons Theme et AppBridge.
    const QString qmlSourceDir = QStringLiteral(QML_SOURCE_DIR);
    const QString moduleRoot =
        QDir(temporaryDirectory.path()).filePath(QStringLiteral("qmlmodule"));
    const QString moduleDir =
        QDir(moduleRoot).filePath(QStringLiteral("ai/tambo/foundation/ngoma"));
    QDir().mkpath(moduleDir);

    QStringList qmlFiles = QDir(qmlSourceDir).entryList({QStringLiteral("*.qml")},
                                                         QDir::Files);
    qmlFiles.sort();
    const QStringList instantiable = {
        QStringLiteral("Main.qml"),
        QStringLiteral("AppShell.qml"),
        QStringLiteral("HomeScreen.qml"),
        QStringLiteral("ConversationView.qml"),
        QStringLiteral("AuthScreen.qml"),
        QStringLiteral("PeopleScreen.qml"),
        QStringLiteral("ProfileScreen.qml"),
        QStringLiteral("VideosScreen.qml")
    };

    QString qmldir = QStringLiteral("module ai.tambo.foundation.ngoma\n");
    for (const QString &file : qmlFiles) {
        const QString typeName = file.left(file.lastIndexOf(QChar('.')));
        QFile::copy(QDir(qmlSourceDir).filePath(file), QDir(moduleDir).filePath(file));
        const bool isSingleton = (typeName == QStringLiteral("Theme") ||
                                  typeName == QStringLiteral("AppBridge"));
        qmldir += QStringLiteral("%1%2 1.0 %3\n")
                      .arg(isSingleton ? QStringLiteral("singleton ") : QString(),
                           typeName, file);
    }
    QFile qmldirFile(QDir(moduleDir).filePath(QStringLiteral("qmldir")));
    if (qmldirFile.open(QIODevice::WriteOnly | QIODevice::Text))
        qmldirFile.write(qmldir.toUtf8());
    qmldirFile.close();

    engine.addImportPath(moduleRoot);
    bool allScreensOk = true;
    for (const QString &file : qmlFiles) {
        const QString typeName = file.left(file.lastIndexOf(QChar('.')));
        if (typeName == QStringLiteral("Theme") ||
            typeName == QStringLiteral("AppBridge"))
            continue;  // Singletons : vérifiés via le module ci-dessous.

        QFile source(QDir(qmlSourceDir).filePath(file));
        if (!source.open(QIODevice::ReadOnly)) {
            allScreensOk = false;
            continue;
        }
        const QByteArray content =
            QByteArray("import ai.tambo.foundation.ngoma 1.0\n") + source.readAll();
        const QUrl baseUrl = QUrl::fromLocalFile(QDir(qmlSourceDir).filePath(file));
        QQmlComponent component(&engine);
        component.setData(content, baseUrl);
        const bool loaded = !component.isError();
        if (!loaded) {
            qWarning().noquote() << "[ECHEC QML]" << file << component.errorString();
            allScreensOk = false;
        }
        if (instantiable.contains(file) && loaded) {
            QObject *screen = component.create();
            if (!screen) {
                qWarning().noquote() << "[ECHEC INSTANCIATION]" << file
                                     << component.errorString();
                allScreensOk = false;
            } else {
                delete screen;
            }
        }
    }

    // Vérification des singletons Theme et AppBridge exposés par le module.
    QQmlComponent singletonCheck(&engine);
    singletonCheck.setData(
        "import QtQuick\n"
        "import ai.tambo.foundation.ngoma 1.0\n"
        "QtObject { property color brand: Theme.brand; property int me: AppBridge.me }\n",
        QUrl(QStringLiteral("qrc:/singleton-check.qml")));
    QObject *singletonObject = singletonCheck.create();
    if (!singletonObject) {
        qWarning().noquote() << "[ECHEC SINGLETONS]" << singletonCheck.errorString();
        allScreensOk = false;
    } else {
        delete singletonObject;
    }
    check(allScreensOk,
          "Tous les écrans QML utilisant AppBridge.qml se chargent et s'instancient sans erreur.");

    // Une seconde connexion SQLite simule une autre instance de NGoma.
    const int conversationsBeforeExternalWrite = convSignals;
    const int messagesBeforeExternalWrite = msgSignals;

    const QString externalConnectionName =
        QStringLiteral("ngoma-external-writer-test");

    {
        QSqlDatabase externalDatabase =
            QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                      externalConnectionName);
        externalDatabase.setDatabaseName(
            temporaryDirectory.filePath(QStringLiteral("ngoma-signals-test.db")));

        bool externalWriteOk = externalDatabase.open();
        if (externalWriteOk) {
            QSqlQuery externalQuery(externalDatabase);
            externalWriteOk = externalQuery.exec(
                QStringLiteral("CREATE TABLE IF NOT EXISTS watcher_probe "
                               "(id INTEGER PRIMARY KEY)"));

            if (externalWriteOk) {
                externalWriteOk = externalQuery.exec(
                    QStringLiteral("INSERT INTO watcher_probe DEFAULT VALUES"));
            }
        }

        check(externalWriteOk,
              "Une seconde connexion SQLite peut écrire dans la base temporaire.");

        externalDatabase.close();
    }
    QSqlDatabase::removeDatabase(externalConnectionName);

    // Laisser au surveillant le temps de détecter le commit externe.
    QEventLoop watcherWait;
    QTimer::singleShot(1200, &watcherWait, &QEventLoop::quit);
    watcherWait.exec();

    check(convSignals > conversationsBeforeExternalWrite &&
              msgSignals > messagesBeforeExternalWrite,
          "Un commit provenant d'une autre connexion déclenche le rafraîchissement.");

    delete appBridge;

    qInfo().noquote() << "========== RESULTAT ==========";
    if (failures == 0) {
        qInfo().noquote() << "TOUS LES TESTS DE SIGNAUX ET DE RAFRAÎCHISSEMENT ONT REUSSI.";
        return 0;
    }
    qWarning().noquote() << failures << "TEST(S) EN ECHEC.";
    return 1;
}
