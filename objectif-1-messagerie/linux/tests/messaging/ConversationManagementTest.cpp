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
#include <QSqlQuery>
#include <QTemporaryDir>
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
    if (expr.hasError()) {
        qWarning().noquote() << "[ERREUR QML]" << expression
                             << ":" << expr.error().toString();
    }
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

QString roleOf(const QVariantList &members, int userId)
{
    for (const QVariant &item : members) {
        const QVariantMap map = item.toMap();
        if (map.value("id").toInt() == userId)
            return map.value("role").toString();
    }
    return {};
}

bool containsId(const QVariantList &list, int id)
{
    return !conversationById(list, id).isEmpty();
}

int scalarInt(const QString &sql)
{
    int value = -1;
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                QStringLiteral("m7-scalar"));
    db.setDatabaseName(databasePath);
    if (db.open()) {
        {
            QSqlQuery q(db);
            if (q.exec(sql) && q.next())
                value = q.value(0).toInt();
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("m7-scalar"));
    return value;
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
    app.setApplicationName(QStringLiteral("NGomaConversationManagementTest"));

    databasePath =
        temporaryDirectory.filePath(QStringLiteral("ngoma-m7-conversations.db"));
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
    auto convs = [&]() { return c(QStringLiteral("conversations")).toList(); };
    auto members = [&](int id) {
        return c(QStringLiteral("groupMembers(%1)").arg(id)).toList();
    };

    const auto loginAs = [&](int userId, const QString &email) {
        accounts.login(email, QStringLiteral("secret123"));
        messaging.setCurrentUserId(userId);
        c(QStringLiteral("reload()"));
    };
    loginAs(aliceId, QStringLiteral("alice@example.test"));

    // 1. Création d'un groupe et affichage des membres / rôles.
    resetSignals();
    const int groupId = c(QStringLiteral(
        "createGroup('Projet', 'Description initiale', [%1, %2])")
            .arg(bobId).arg(carolId)).toInt();
    check(groupId > 0 && convSignals == 1,
          "1. Création du groupe : conversationsChanged émis une fois.");
    const QVariantList initialMembers = members(groupId);
    check(initialMembers.size() == 3 &&
              roleOf(initialMembers, aliceId) == QStringLiteral("owner") &&
              roleOf(initialMembers, bobId) == QStringLiteral("member") &&
              roleOf(initialMembers, carolId) == QStringLiteral("member"),
          "1bis. Membres et rôles affichés (owner + 2 members).");
    check(uniqueIds(initialMembers), "1ter. Aucun doublon dans la liste des membres.");

    // 2. Ajout et retrait d'un membre.
    resetSignals();
    check(c(QStringLiteral("addConversationMember(%1, %2)")
                .arg(groupId).arg(daveId)).toBool() && convSignals == 1,
          "2. Ajout d'un membre via la façade : conversationsChanged émis une fois.");
    check(members(groupId).size() == 4 &&
              roleOf(members(groupId), daveId) == QStringLiteral("member"),
          "2bis. Le membre ajouté apparaît avec le rôle member.");
    resetSignals();
    check(c(QStringLiteral("removeConversationMember(%1, %2)")
                .arg(groupId).arg(daveId)).toBool() && convSignals == 1,
          "2ter. Retrait d'un membre via la façade : conversationsChanged émis une fois.");
    check(members(groupId).size() == 3, "2quater. Le membre retiré a disparu.");

    // 3. Modification des rôles (owner uniquement, pas sur le propriétaire).
    resetSignals();
    check(c(QStringLiteral("setMemberRole(%1, %2, 'admin')")
                .arg(groupId).arg(bobId)).toBool() && convSignals == 1,
          "3. Promotion d'un membre en admin.");
    check(roleOf(members(groupId), bobId) == QStringLiteral("admin"),
          "3bis. Rôle admin reflété.");
    resetSignals();
    check(c(QStringLiteral("setMemberRole(%1, %2, 'member')")
                .arg(groupId).arg(bobId)).toBool() && convSignals == 1,
          "3ter. Rétrogradation en membre.");
    check(roleOf(members(groupId), bobId) == QStringLiteral("member"),
          "3quater. Rôle membre reflété.");
    check(!c(QStringLiteral("setMemberRole(%1, %2, 'member')")
                 .arg(groupId).arg(aliceId)).toBool() &&
              roleOf(members(groupId), aliceId) == QStringLiteral("owner"),
          "3quinquies. Refus de modifier le rôle du propriétaire.");

    // 4. Refus des actions non autorisées pour un membre simple.
    loginAs(bobId, QStringLiteral("bob@example.test"));
    resetSignals();
    check(!c(QStringLiteral("addConversationMember(%1, %2)")
                 .arg(groupId).arg(daveId)).toBool() &&
              !c(QStringLiteral("lastError")).toString().isEmpty() &&
              members(groupId).size() == 3 && convSignals == 0,
          "4. Membre simple : ajout de membre refusé, aucun signal.");
    check(!c(QStringLiteral("removeConversationMember(%1, %2)")
                 .arg(groupId).arg(carolId)).toBool() &&
              !c(QStringLiteral("setMemberRole(%1, %2, 'admin')")
                     .arg(groupId).arg(carolId)).toBool() &&
              !c(QStringLiteral("updateConversationInfo(%1, 'Interdit', '', false)")
                     .arg(groupId)).toBool() &&
              !c(QStringLiteral("transferOwnership(%1, %2)")
                     .arg(groupId).arg(bobId)).toBool() &&
              !c(QStringLiteral("deleteConversation(%1)").arg(groupId)).toBool(),
          "4bis. Membre simple : retrait, rôle, infos, transfert et suppression refusés.");
    resetSignals();
    check(c(QStringLiteral("leaveConversation(%1)").arg(groupId)).toBool() &&
              convSignals == 1 && msgSignals == 1 &&
              !containsId(convs(), groupId),
          "4ter. Un membre simple peut quitter le groupe.");
    loginAs(aliceId, QStringLiteral("alice@example.test"));
    check(c(QStringLiteral("addConversationMember(%1, %2)")
                .arg(groupId).arg(bobId)).toBool() && members(groupId).size() == 3,
          "4quater. Bob réintégré pour la suite du scénario.");

    // 5. Transfert de propriété (refus vers un non-membre, puis succès).
    check(!c(QStringLiteral("transferOwnership(%1, %2)")
                 .arg(groupId).arg(daveId)).toBool() &&
              !c(QStringLiteral("lastError")).toString().isEmpty() &&
              roleOf(members(groupId), aliceId) == QStringLiteral("owner"),
          "5. Transfert vers un utilisateur non membre refusé.");
    resetSignals();
    check(c(QStringLiteral("transferOwnership(%1, %2)")
                .arg(groupId).arg(bobId)).toBool() && convSignals == 1 &&
              roleOf(members(groupId), bobId) == QStringLiteral("owner") &&
              roleOf(members(groupId), aliceId) == QStringLiteral("admin"),
          "5bis. Transfert de propriété réussi : nouveau owner + ancien admin.");

    // 6. Départ de l'ancien propriétaire après transfert.
    resetSignals();
    const bool leftAfterTransfer =
        c(QStringLiteral("leaveConversation(%1)").arg(groupId)).toBool();
    check(leftAfterTransfer &&
              convSignals == 1 && msgSignals == 1 &&
              !containsId(convs(), groupId) &&
              members(groupId).isEmpty() &&
              scalarInt(QStringLiteral(
                  "SELECT COUNT(*) FROM ngoma_models_ConversationMember "
                  "WHERE conversation=%1").arg(groupId)) == 2,
          "6. L'ancien propriétaire peut quitter après transfert (et ne peut plus consulter les membres).");
    loginAs(bobId, QStringLiteral("bob@example.test"));
    check(roleOf(members(groupId), bobId) == QStringLiteral("owner") &&
              members(groupId).size() == 2,
          "6bis. Bob reste propriétaire du groupe après le départ d'Alice.");

    // 7. Impossibilité pour un propriétaire de quitter sans transfert.
    loginAs(bobId, QStringLiteral("bob@example.test"));
    resetSignals();
    check(!c(QStringLiteral("leaveConversation(%1)").arg(groupId)).toBool() &&
              !c(QStringLiteral("lastError")).toString().isEmpty() &&
              !c(QStringLiteral("removeConversationFromMyList(%1)")
                     .arg(groupId)).toBool() &&
              convSignals == 0 && members(groupId).size() == 2,
          "7. Propriétaire : quitter/refus de retrait personnel sans transfert, aucun signal.");

    // 8. Modification des informations du groupe.
    resetSignals();
    check(c(QStringLiteral("updateConversationInfo(%1, 'Projet 2', 'Description 2', true)")
                .arg(groupId)).toBool() && convSignals == 1,
          "8. Modification du nom, de la description et de la publication admin-only.");
    const QVariantMap updatedConv = conversationById(convs(), groupId);
    check(updatedConv.value("title").toString() == QStringLiteral("Projet 2") &&
              updatedConv.value("description").toString() ==
                  QStringLiteral("Description 2") &&
              updatedConv.value("onlyAdminsCanPost").toBool(),
          "8bis. Informations mises à jour dans AppBridge.conversations.");
    check(!c(QStringLiteral("updateConversationInfo(%1, '', '', false)")
                 .arg(groupId)).toBool(),
          "8ter. Refus d'un nom vide.");

    // 9. Code d'invitation : consultation (owner/admin) et utilisation.
    const QString inviteCode =
        conversationById(convs(), groupId).value("inviteCode").toString();
    check(!inviteCode.isEmpty(),
          "9. Code d'invitation visible pour le propriétaire.");
    loginAs(daveId, QStringLiteral("dave@example.test"));
    check(conversationById(convs(), groupId).value("inviteCode").toString().isEmpty(),
          "9bis. Code d'invitation non exposé à un non-membre.");
    resetSignals();
    check(c(QStringLiteral("joinByInvite('CODE-INVALIDE')")).toInt() == 0 &&
              convSignals == 0,
          "9ter. Code invalide refusé.");
    resetSignals();
    check(c(QStringLiteral("joinByInvite('%1')").arg(inviteCode)).toInt() ==
              groupId && convSignals == 1 && members(groupId).size() == 3 &&
              roleOf(members(groupId), daveId) == QStringLiteral("member"),
          "9quater. Adhésion via code d'invitation et rafraîchissement.");
    check(conversationById(convs(), groupId).value("inviteCode").toString().isEmpty(),
          "9quinquies. Code non exposé à un membre simple.");
    resetSignals();
    check(c(QStringLiteral("joinByInvite('%1')").arg(inviteCode)).toInt() ==
              groupId && members(groupId).size() == 3,
          "9sexies. Réutilisation du code sans doublon de membre.");

    // 10. Suppression personnelle (conversation privée) et suppression définitive.
    loginAs(aliceId, QStringLiteral("alice@example.test"));
    const int directId = c(QStringLiteral("createDirectConversation(%1)")
                               .arg(carolId)).toInt();
    check(directId > 0 && c(QStringLiteral("send(%1, 'Salut Carol', 0)")
                                .arg(directId)).toBool(),
          "10. Conversation privée créée avec un message.");
    resetSignals();
    check(c(QStringLiteral("removeConversationFromMyList(%1)").arg(directId))
              .toBool() && convSignals == 1 && msgSignals == 1 &&
              !containsId(convs(), directId),
          "10bis. Retrait personnel d'une conversation privée.");
    loginAs(carolId, QStringLiteral("carol@example.test"));
    check(containsId(convs(), directId),
          "10ter. La conversation privée reste visible pour l'autre participant.");
    check(members(directId).isEmpty(),
          "10quater. Une conversation privée n'est pas un groupe.");

    resetSignals();
    check(c(QStringLiteral("removeConversationFromMyList(%1)").arg(groupId))
              .toBool() && convSignals == 1 && msgSignals == 1 &&
              !containsId(convs(), groupId) && members(groupId).isEmpty() &&
              scalarInt(QStringLiteral(
                  "SELECT COUNT(*) FROM ngoma_models_ConversationMember "
                  "WHERE conversation=%1").arg(groupId)) == 2,
          "10quinquies. Retrait personnel d'un groupe = quitter sans détruire le groupe.");
    loginAs(bobId, QStringLiteral("bob@example.test"));
    resetSignals();
    check(c(QStringLiteral("deleteConversation(%1)").arg(groupId)).toBool() &&
              convSignals == 1 && msgSignals == 1 &&
              !containsId(convs(), groupId),
          "10sexies. Suppression définitive par le propriétaire.");
    check(scalarInt(QStringLiteral(
              "SELECT COUNT(*) FROM ngoma_models_Conversation WHERE _id=%1")
                  .arg(groupId)) == 0 &&
              scalarInt(QStringLiteral(
                  "SELECT COUNT(*) FROM ngoma_models_ConversationMember "
                  "WHERE conversation=%1").arg(groupId)) == 0 &&
              scalarInt(QStringLiteral(
                  "SELECT COUNT(*) FROM ngoma_models_Message "
                  "WHERE conversation=%1").arg(groupId)) == 0,
          "10septies. Conversation, membres et messages supprimés en base temporaire.");

    // 11. Actualisation de l'interface, absence de doublons et câblage QML.
    check(uniqueIds(convs()) && uniqueIds(c(QStringLiteral("messages")).toList()),
          "11. Aucun doublon dans les listes après toutes les opérations.");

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
          "11bis. Tous les écrans QML (dont HomeScreen et ConversationView) "
          "se chargent et s'instancient sans erreur.");

    // Instanciation de HomeScreen pour vérifier les dialogues de confirmation et d'invitation.
    const QUrl standaloneUrl = QUrl::fromLocalFile(
        temporaryDirectory.filePath(QStringLiteral("instantiate.qml")));
    QQmlComponent homeComponent(&engine);
    homeComponent.setData(
        "import ai.tambo.foundation.ngoma 1.0\n"
        "HomeScreen {}\n",
        standaloneUrl);
    QObject *homeScreen = homeComponent.create();
    check(homeScreen != nullptr,
          QStringLiteral("11ter. HomeScreen instancié avec ses dialogues : %1")
              .arg(homeScreen ? QStringLiteral("ok") : homeComponent.errorString()));
    QObject *homeConfirm = homeScreen
        ? homeScreen->findChild<QObject *>(QStringLiteral("conversationConfirmDialog"))
        : nullptr;
    QObject *joinDialog = homeScreen
        ? homeScreen->findChild<QObject *>(QStringLiteral("joinGroupDialog"))
        : nullptr;
    check(homeConfirm != nullptr && joinDialog != nullptr,
          "11quater. Dialogues de confirmation et de code d'invitation présents.");

    // ConversationView sur une conversation privée existante (Carol) + dialogues de groupe.
    QQmlComponent viewComponent(&engine);
    viewComponent.setData(
        QStringLiteral("import ai.tambo.foundation.ngoma 1.0\n"
                       "ConversationView { conversationId: %1 }\n").arg(directId)
            .toUtf8(),
        standaloneUrl);
    QObject *conversationView = viewComponent.create();
    check(conversationView != nullptr,
          QStringLiteral("11quinquies. ConversationView instancié sur une conversation réelle : %1")
              .arg(conversationView ? QStringLiteral("ok")
                                    : viewComponent.errorString()));
    QObject *viewConfirm = conversationView
        ? conversationView->findChild<QObject *>(QStringLiteral("viewConfirmDialog"))
        : nullptr;
    check(viewConfirm != nullptr,
          "11sexies. Dialogue de confirmation de ConversationView présent.");

    // Dialogues de membres et d'informations sur un groupe réel.
    loginAs(bobId, QStringLiteral("bob@example.test"));
    const int uiGroupId = c(QStringLiteral("createGroup('Interface UI', '', [%1])")
                                .arg(carolId)).toInt();
    QQmlComponent groupViewComponent(&engine);
    groupViewComponent.setData(
        QStringLiteral("import ai.tambo.foundation.ngoma 1.0\n"
                       "ConversationView { conversationId: %1 }\n").arg(uiGroupId)
            .toUtf8(),
        standaloneUrl);
    QObject *groupView = groupViewComponent.create();
    QObject *membersDialog = groupView
        ? groupView->findChild<QObject *>(QStringLiteral("membersDialog"))
        : nullptr;
    QObject *infoDialog = groupView
        ? groupView->findChild<QObject *>(QStringLiteral("groupInfoDialog"))
        : nullptr;
    check(groupView != nullptr && membersDialog != nullptr && infoDialog != nullptr,
          "11septies. Dialogues Membres et Informations du groupe présents dans ConversationView.");
    if (membersDialog) {
        call(&engine, membersDialog, QStringLiteral("refresh()"));
        const QVariantList shownMembers =
            membersDialog->property("memberList").toList();
        check(shownMembers.size() == 2 &&
                  roleOf(shownMembers, bobId) == QStringLiteral("owner") &&
                  roleOf(shownMembers, carolId) == QStringLiteral("member"),
              "11octies. Membres et rôles chargés dans le dialogue QML.");
    }

    // Câblage réel du dialogue de confirmation HomeScreen : retrait personnel via onAccepted.
    if (homeConfirm) {
        loginAs(carolId, QStringLiteral("carol@example.test"));
        resetSignals();
        homeConfirm->setProperty("conversationId", directId);
        homeConfirm->setProperty("action", QStringLiteral("remove"));
        homeConfirm->setProperty("message", QStringLiteral("Retirer cette conversation ?"));
        QMetaObject::invokeMethod(homeConfirm, "accepted");
        check(convSignals == 1 && !containsId(convs(), directId),
              "11novies. Confirmation QML déclenche removeConversationFromMyList "
              "et actualise l'interface une seule fois.");
    }

    // 12. Absence de régression sur les conversations privées.
    loginAs(aliceId, QStringLiteral("alice@example.test"));
    const int reopenedId = c(QStringLiteral("createDirectConversation(%1)")
                                 .arg(carolId)).toInt();
    check(reopenedId > 0 &&
              conversationById(convs(), reopenedId).value("type").toString() ==
                  QStringLiteral("direct") &&
              uniqueIds(convs()),
          "12. Conversation privée rouverte sans doublon.");
    check(!c(QStringLiteral("leaveConversation(%1)").arg(reopenedId)).toBool() &&
              !c(QStringLiteral("deleteConversation(%1)").arg(reopenedId)).toBool() &&
              !c(QStringLiteral("addConversationMember(%1, %2)")
                     .arg(reopenedId).arg(bobId)).toBool() &&
              members(reopenedId).isEmpty(),
          "12bis. Actions réservées aux groupes refusées sur une conversation privée.");
    resetSignals();
    check(c(QStringLiteral("send(%1, 'Message privé', 0)").arg(reopenedId)).toBool() &&
              msgSignals == 1 && convSignals == 1,
          "12ter. Envoi de message privé : signaux habituels conservés.");

    delete conversationView;
    delete homeScreen;
    delete appBridge;

    qInfo().noquote() << "========== RESULTAT ==========";
    if (failures == 0) {
        qInfo().noquote() << "TOUS LES TESTS DE GESTION DES CONVERSATIONS ONT REUSSI.";
        return 0;
    }
    qWarning().noquote() << failures << "TEST(S) EN ECHEC.";
    return 1;
}
