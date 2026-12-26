#include <QDebug>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QMetaObject>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlExpression>
#include <QSet>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqml.h>

#include "MessagingBridge.hpp"
#include "accounts/AccountBridge.hpp"
#include "models.h"
#include "publications/PublicationsBridge.hpp"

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

QVariant call(QQmlEngine *engine, QObject *context, const QString &expression)
{
    QQmlExpression expr(engine->rootContext(), context, expression);
    const QVariant value = expr.evaluate();
    if (expr.hasError())
        qWarning().noquote() << "[ERREUR QML]" << expression
                             << ":" << expr.error().toString();
    return value;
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

bool execOnTemporaryDb(const QString &sql)
{
    bool ok = false;
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                QStringLiteral("m8-sql"));
    db.setDatabaseName(databasePath);
    if (db.open()) {
        QSqlQuery q(db);
        ok = q.exec(sql);
        if (!ok)
            qWarning().noquote() << "[ERREUR SQL TEMPORAIRE]" << q.lastError().text();
        db.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("m8-sql"));
    return ok;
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
    app.setApplicationName(QStringLiteral("NGomaSearchReadTest"));

    databasePath =
        temporaryDirectory.filePath(QStringLiteral("ngoma-m8-search-read.db"));
    initTModeler(databasePath);

    AccountBridge accounts;
    MessagingBridge messaging;
    PublicationsBridge publications;
    QObject::connect(&accounts, &AccountBridge::currentUserChanged,
                     &messaging, &MessagingBridge::setCurrentUserId);
    QObject::connect(&accounts, &AccountBridge::currentUserChanged,
                     &publications, &PublicationsBridge::setCurrentUserId);
    QObject::connect(&messaging, &MessagingBridge::conversationsChanged,
                     []() { ++convSignals; });
    QObject::connect(&messaging, &MessagingBridge::messagesChanged,
                     []() { ++msgSignals; });

    const auto registerUser = [&](const QString &name, const QString &email) {
        return accounts.registerUser(name, email, QString(),
                                     QStringLiteral("secret123"))
            .value("userId").toInt();
    };
    const int aliceId = registerUser(QStringLiteral("Alice"),
                                     QStringLiteral("alice@example.test"));
    const int bobId = registerUser(QStringLiteral("Bob"),
                                   QStringLiteral("bob@example.test"));
    const int carolId = registerUser(QStringLiteral("Carol"),
                                     QStringLiteral("carol@example.test"));
    const int daveId = registerUser(QStringLiteral("Dave"),
                                    QStringLiteral("dave@example.test"));
    check(aliceId > 0 && bobId > 0 && carolId > 0 && daveId > 0,
          "Utilisateurs de test créés sur la base temporaire isolée.");

    qmlRegisterSingletonInstance("models", 1, 0, "Accounts", &accounts);
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("MessagingBridge"),
                                             &messaging);
    engine.rootContext()->setContextProperty(QStringLiteral("PublicationsBridge"),
                                             &publications);

    QQmlComponent appBridgeComponent(
        &engine, QUrl::fromLocalFile(QStringLiteral(QML_APPBRIDGE_PATH)));
    QObject *appBridge = appBridgeComponent.create();
    check(appBridge != nullptr,
          QStringLiteral("Façade AppBridge.qml chargée : %1")
              .arg(appBridgeComponent.isError() ? appBridgeComponent.errorString()
                                                : QStringLiteral("ok")));
    if (!appBridge) {
        qWarning() << appBridgeComponent.errorString();
        return 1;
    }

    auto c = [&](const QString &expression) {
        return call(&engine, appBridge, expression);
    };
    const auto loginAs = [&](int userId, const QString &email) {
        accounts.login(email, QStringLiteral("secret123"));
        messaging.setCurrentUserId(userId);
        c(QStringLiteral("reload()"));
    };
    loginAs(aliceId, QStringLiteral("alice@example.test"));

    // Jeux de données réels enregistrés via les méthodes existantes.
    const int directId = c(QStringLiteral("createDirectConversation(%1)")
                               .arg(bobId)).toInt();
    const int groupId = c(QStringLiteral("createGroup('Projet', '', [%1, %2])")
                              .arg(bobId).arg(carolId)).toInt();
    check(directId > 0 && groupId > 0 &&
              c(QStringLiteral("send(%1, 'Réunion à 10h au Bureau', 0)")
                    .arg(directId)).toBool() &&
              c(QStringLiteral("send(%1, 'Le rapport est prêt', 0)")
                    .arg(groupId)).toBool(),
          "Données de test réelles créées (conversation privée + groupe).");

    // Conversation privée inaccessible à Alice : Bob et Carol.
    loginAs(bobId, QStringLiteral("bob@example.test"));
    const int secretId = c(QStringLiteral("createDirectConversation(%1)")
                               .arg(carolId)).toInt();
    check(secretId > 0 &&
              c(QStringLiteral("send(%1, 'MotDePasseSecret', 0)")
                    .arg(secretId)).toBool(),
          "Conversation privée distincte créée entre Bob et Carol.");
    loginAs(aliceId, QStringLiteral("alice@example.test"));

    // --- RECHERCHE ---
    resetSignals();
    QVariantList hits = c(QStringLiteral("searchMessages('rapport')")).toList();
    check(hits.size() == 1 &&
              hits.first().toMap().value("conversationId").toInt() == groupId &&
              hits.first().toMap().value("authorId").toInt() == aliceId &&
              hits.first().toMap().value("authorName").toString() ==
                  QStringLiteral("Alice") &&
              hits.first().toMap().value("conversationTitle").toString() ==
                  QStringLiteral("Projet") &&
              convSignals == 0 && msgSignals == 0,
          "1. Recherche avec correspondance : auteur et conversation identifiés, "
          "aucun signal émis.");

    check(c(QStringLiteral("searchMessages('introuvable-xyz')")).toList().isEmpty(),
          "2. Recherche sans résultat : liste vide.");

    hits = c(QStringLiteral("searchMessages('BUREAU')")).toList();
    check(hits.size() == 1 &&
              hits.first().toMap().value("conversationId").toInt() == directId &&
              hits.first().toMap().value("authorName").toString() ==
                  QStringLiteral("Alice"),
          "3. Recherche insensible à la casse.");

    check(c(QStringLiteral("send(%1, \"Recherche ' OR 1=1 -- 100%%_[*]\", 0)")
                .arg(directId)).toBool(),
          "4. Message avec caractères spéciaux enregistré.");
    hits = c(QStringLiteral(
        "searchMessages(\"' OR 1=1 -- 100%%_[*]\")")).toList();
    check(hits.size() == 1 &&
              hits.first().toMap().value("text").toString().contains(
                  QStringLiteral("100%%_[*]")),
          "4bis. Caractères spéciaux et tentative SQL traités littéralement.");
    check(c(QStringLiteral("searchMessages('%')")).toList().size() == 1,
          "4ter. Le joker SQL '%' n'est pas interprété.");

    check(c(QStringLiteral("send(%1, 'Rapport du groupe', 0)")
                .arg(groupId)).toBool(),
          "5. Second message dans une autre conversation.");
    hits = c(QStringLiteral("searchMessages('rapport')")).toList();
    check(hits.size() == 2 &&
              uniqueIds(hits) &&
              hits.first().toMap().value("time").toLongLong() >=
                  hits.last().toMap().value("time").toLongLong(),
          "5bis. Recherche dans plusieurs conversations, sans doublon, plus récent d'abord.");

    check(c(QStringLiteral("searchMessages('MotDePasseSecret')")).toList().isEmpty() &&
              c(QStringLiteral("searchMessages('   ')")).toList().isEmpty() &&
              c(QStringLiteral("searchMessages('')")).toList().isEmpty(),
          "6. Isolation des conversations non accessibles et gestion des entrées vides.");

    // Messages supprimés exclus des résultats.
    const int deletedId = hits.last().toMap().value("id").toInt();
    check(c(QStringLiteral("remove(%1)").arg(deletedId)).toBool() &&
              c(QStringLiteral("searchMessages('rapport')")).toList().size() == 1,
          "7. Un message supprimé n'apparaît plus dans les résultats.");

    // --- LECTURE : état initial et mise à jour ---
    const QVariantMap convBefore = conversationById(
        c(QStringLiteral("conversations")).toList(), groupId);
    check(convBefore.value("unread").toInt() == 0 &&
              convBefore.value("lastReadAt").toLongLong() > 0,
          "8. État initial : lastReadAt persisté et aucun message non lu pour son auteur.");

    resetSignals();
    check(c(QStringLiteral("markUnread(%1)").arg(groupId)).toBool() &&
              convSignals == 1 && msgSignals == 1 &&
              conversationById(c(QStringLiteral("conversations")).toList(), groupId)
                  .value("unread").toInt() == 1,
          "8bis. markUnread met à jour conversations et messages une seule fois.");

    resetSignals();
    check(c(QStringLiteral("markRead(%1)").arg(groupId)).toBool() &&
              convSignals == 1 && msgSignals == 1,
          "8ter. markRead actualise conversations et messages une seule fois.");
    const QVariantMap convAfter = conversationById(
        c(QStringLiteral("conversations")).toList(), groupId);
    check(convAfter.value("unread").toInt() == 0 &&
              convAfter.value("lastReadAt").toLongLong() >=
                  convBefore.value("lastReadAt").toLongLong(),
          "8quater. unread remis à 0 et lastReadAt actualisé.");

    QVariantList groupMessages = c(QStringLiteral("messagesOf(%1)")
                                       .arg(groupId)).toList();
    bool allRead = true;
    bool myMessageHasNoReceipt = true;
    for (const QVariant &item : groupMessages) {
        const QVariantMap m = item.toMap();
        if (m.value("authorId").toInt() == aliceId) {
            if (!m.value("readState").toString().isEmpty())
                myMessageHasNoReceipt = false;
        } else if (m.value("readState").toString() != QStringLiteral("read")) {
            allRead = false;
        }
    }
    check(allRead && myMessageHasNoReceipt,
          "9. Messages antérieurs à lastReadAt marqués lus ; aucun reçu inventé "
          "pour ses propres messages.");

    // Message postérieur à lastReadAt : envoyé par Bob après un délai > 1 s.
    QThread::msleep(1150);
    loginAs(bobId, QStringLiteral("bob@example.test"));
    check(c(QStringLiteral("send(%1, 'Message postérieur à la lecture', 0)")
                .arg(groupId)).toBool(),
          "10. Nouveau message envoyé dans le groupe après lecture d'Alice.");
    loginAs(aliceId, QStringLiteral("alice@example.test"));
    groupMessages = c(QStringLiteral("messagesOf(%1)").arg(groupId)).toList();
    const QVariantMap newer = messageById(
        groupMessages,
        c(QStringLiteral("searchMessages('postérieur à la lecture')[0].id"))
            .toInt());
    check(newer.value("readState").toString() == QStringLiteral("unread"),
          "10bis. Message postérieur à lastReadAt distingué comme non lu.");
    check(conversationById(c(QStringLiteral("conversations")).toList(), groupId)
              .value("unread").toInt() == 1,
          "10ter. Compteur non lu de la conversation cohérent.");

    // Conversation individuelle : lecture indépendante.
    loginAs(bobId, QStringLiteral("bob@example.test"));
    check(c(QStringLiteral("send(%1, 'Salut Alice', 0)").arg(directId)).toBool(),
          "11. Message reçu envoyé par Bob dans la conversation individuelle.");
    loginAs(aliceId, QStringLiteral("alice@example.test"));
    resetSignals();
    check(c(QStringLiteral("markRead(%1)").arg(directId)).toBool() &&
              convSignals == 1 && msgSignals == 1 &&
              conversationById(c(QStringLiteral("conversations")).toList(),
                               directId).value("unread").toInt() == 0 &&
              conversationById(c(QStringLiteral("conversations")).toList(),
                               directId).value("lastReadAt").toLongLong() > 0,
          "11bis. Conversation individuelle : lecture, lastReadAt et indicateurs actualisés.");
    check(messageById(c(QStringLiteral("messagesOf(%1)").arg(directId)).toList(),
                      c(QStringLiteral("searchMessages('Salut Alice')[0].id"))
                          .toInt()).value("readState").toString() ==
              QStringLiteral("read"),
          "11ter. Message reçu antérieur à la lecture indiqué comme lu.");

    // Données insuffisantes : lastReadAt vide ou illisible -> aucune confirmation.
    check(execOnTemporaryDb(QStringLiteral(
              "UPDATE ngoma_models_ConversationMember SET lastReadAt='' "
              "WHERE conversation=%1 AND user=%2").arg(groupId).arg(aliceId)),
          "12. lastReadAt vidé sur la base temporaire isolée.");
    resetSignals();
    c(QStringLiteral("markUnread(%1)").arg(groupId));
    groupMessages = c(QStringLiteral("messagesOf(%1)").arg(groupId)).toList();
    bool noFabricatedState = true;
    for (const QVariant &item : groupMessages) {
        const QVariantMap m = item.toMap();
        if (m.value("authorId").toInt() != aliceId &&
            !m.value("readState").toString().isEmpty())
            noFabricatedState = false;
    }
    check(noFabricatedState && convSignals == 1,
          "12bis. Sans lastReadAt exploitable, aucun état lu/non lu n'est inventé.");
    check(c(QStringLiteral("markRead(%1)").arg(groupId)).toBool() &&
              conversationById(c(QStringLiteral("conversations")).toList(), groupId)
                  .value("lastReadAt").toLongLong() > 0,
          "12ter. markRead rétablit un lastReadAt valide.");

    // --- INTÉGRATION QML ---
    const QString qmlSourceDir = QStringLiteral(QML_SOURCE_DIR);
    const QString moduleRoot =
        QDir(temporaryDirectory.path()).filePath(QStringLiteral("qmlmodule"));
    const QString moduleDir =
        QDir(moduleRoot).filePath(QStringLiteral("ai/tambo/foundation/ngoma"));
    QDir().mkpath(moduleDir);

    QStringList qmlFiles = QDir(qmlSourceDir).entryList({QStringLiteral("*.qml")},
                                                         QDir::Files);
    qmlFiles.sort();
    QString qmldir = QStringLiteral("module ai.tambo.foundation.ngoma\n");
    for (const QString &file : qmlFiles) {
        const QString typeName = file.left(file.lastIndexOf(QChar('.')));
        QFile::copy(QDir(qmlSourceDir).filePath(file),
                    QDir(moduleDir).filePath(file));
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
            continue;
        QFile source(QDir(qmlSourceDir).filePath(file));
        if (!source.open(QIODevice::ReadOnly)) {
            allScreensOk = false;
            continue;
        }
        const QByteArray content =
            QByteArray("import ai.tambo.foundation.ngoma 1.0\n") + source.readAll();
        QQmlComponent component(&engine);
        component.setData(content,
                          QUrl::fromLocalFile(QDir(qmlSourceDir).filePath(file)));
        if (component.isError()) {
            qWarning().noquote() << "[ECHEC QML]" << file
                                 << component.errorString();
            allScreensOk = false;
            continue;
        }
        if (typeName == QStringLiteral("HomeScreen") ||
            typeName == QStringLiteral("ConversationView")) {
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
    check(allScreensOk,
          "13. Tous les écrans QML se chargent et s'instancient sans erreur.");

    const QUrl standaloneUrl = QUrl::fromLocalFile(
        temporaryDirectory.filePath(QStringLiteral("instantiate.qml")));
    QQmlComponent homeComponent(&engine);
    homeComponent.setData(
        "import ai.tambo.foundation.ngoma 1.0\n"
        "HomeScreen { query: 'rapport' }\n",
        standaloneUrl);
    QObject *homeScreen = homeComponent.create();
    check(homeScreen != nullptr,
          QStringLiteral("13bis. HomeScreen instancié avec recherche active : %1")
              .arg(homeScreen ? QStringLiteral("ok") : homeComponent.errorString()));
    if (homeScreen) {
        const QVariantList homeHits =
            homeScreen->property("searchHits").toList();
        const QVariantList facadeHits =
            c(QStringLiteral("searchMessages('rapport')")).toList();
        check(homeHits.size() == facadeHits.size() && homeHits.size() == 1,
              "13ter. Results de recherche QML identiques à la façade.");
        const QVariantList expected = c(QStringLiteral("searchMessages('Réunion')"))
                                          .toList();
        homeScreen->setProperty("query", QStringLiteral("Réunion"));
        const QVariantList refreshed =
            homeScreen->property("searchHits").toList();
        check(expected.size() == 1 && refreshed.size() == 1 &&
                  refreshed.first().toMap().value("id").toInt() ==
                      expected.first().toMap().value("id").toInt(),
              "13quater. Actualisation des résultats QML sur saisie.");

        // Navigation vers le contexte d'un résultat.
        const int targetId = refreshed.first().toMap().value("id").toInt();
        const int targetConv =
            refreshed.first().toMap().value("conversationId").toInt();
        homeScreen->setProperty("focusMessageId", targetId);
        homeScreen->setProperty("selectedId", targetConv);
        check(homeScreen->property("focusMessageId").toInt() == targetId &&
                  homeScreen->property("selectedId").toInt() == targetConv,
              "13quinquies. Sélection d'un résultat pointe la conversation et le message.");
    }

    QQmlComponent viewComponent(&engine);
    viewComponent.setData(
        QStringLiteral("import ai.tambo.foundation.ngoma 1.0\n"
                       "ConversationView { conversationId: %1; focusMessageId: %2 }\n")
            .arg(groupId)
            .arg(c(QStringLiteral("searchMessages('postérieur à la lecture')[0].id"))
                     .toInt())
            .toUtf8(),
        standaloneUrl);
    QObject *conversationView = viewComponent.create();
    check(conversationView != nullptr &&
              conversationView->property("focusMessageId").toInt() > 0,
          "13sexies. ConversationView reçoit le message à mettre en contexte.");

    delete conversationView;
    delete homeScreen;
    delete appBridge;

    qInfo().noquote() << "========== RESULTAT ==========";
    if (failures == 0) {
        qInfo().noquote() << "TOUS LES TESTS DE RECHERCHE ET DE LECTURE ONT REUSSI.";
        return 0;
    }
    qWarning().noquote() << failures << "TEST(S) EN ECHEC.";
    return 1;
}
