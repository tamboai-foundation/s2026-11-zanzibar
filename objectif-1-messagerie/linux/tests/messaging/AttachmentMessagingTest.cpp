#include <QByteArray>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMetaObject>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlExpression>
#include <QSettings>
#include <QSqlDatabase>
#include <QStandardPaths>
#include <QSqlError>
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
    if (expr.hasError())
        qWarning().noquote() << "[ERREUR QML]" << expression
                             << ":" << expr.error().toString();
    return value;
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

QVariantMap conversationById(const QVariantList &list, int id)
{
    for (const QVariant &item : list) {
        const QVariantMap map = item.toMap();
        if (map.value("id").toInt() == id)
            return map;
    }
    return {};
}

bool execOnTemporaryDb(const QString &sql)
{
    bool ok = false;
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                QStringLiteral("m9-sql"));
    db.setDatabaseName(databasePath);
    if (db.open()) {
        QSqlQuery q(db);
        ok = q.exec(sql);
        if (!ok)
            qWarning().noquote() << "[ERREUR SQL TEMPORAIRE]" << q.lastError().text();
        db.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("m9-sql"));
    return ok;
}

QString writeFile(const QString &directory,
                  const QString &name,
                  const QByteArray &content)
{
    const QString path = QDir(directory).filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return {};
    file.write(content);
    file.close();
    return path;
}

QString localOf(const QString &url)
{
    const QUrl parsed(url);
    return parsed.isLocalFile() ? parsed.toLocalFile() : url;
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
    app.setApplicationName(QStringLiteral("NGomaAttachmentTest"));

    databasePath =
        temporaryDirectory.filePath(QStringLiteral("ngoma-m9-attachments.db"));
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
    check(aliceId > 0 && bobId > 0 && carolId > 0,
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

    const int directId = c(QStringLiteral("createDirectConversation(%1)")
                               .arg(bobId)).toInt();
    const int groupId = c(QStringLiteral("createGroup('Équipe', '', [%1, %2])")
                              .arg(bobId).arg(carolId)).toInt();
    check(directId > 0 && groupId > 0,
          "Conversations privée et de groupe créées.");

    const QString fixtures = temporaryDirectory.filePath(QStringLiteral("fixtures"));
    QDir().mkpath(fixtures);

    // PNG 1x1 valide, en-tête MP4 avec marque isom, document texte.
    const QByteArray pngBytes = QByteArray::fromBase64(
        "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==");
    const QByteArray mp4Bytes =
        QByteArray("\x00\x00\x00\x18""ftypisom\x00\x00\x02\x00""isomiso2", 24)
        + QByteArray("\x00\x00\x00\x08""free", 12);
    const QByteArray textBytes = "Rapport de mission confidentiel\n";

    const QString imageSource = writeFile(fixtures, "photo.png", pngBytes);
    const QString videoSource = writeFile(fixtures, "clip.mp4", mp4Bytes);
    const QString docSource = writeFile(fixtures, "rapport.txt", textBytes);
    check(!imageSource.isEmpty() && !videoSource.isEmpty() && !docSource.isEmpty(),
          "Fichiers de test (image, vidéo, document) créés.");

    // --- ENVOI IMAGE EN CONVERSATION PRIVÉE ---
    resetSignals();
    const int imageMsgId = c(QStringLiteral(
        "sendAttachment(%1, '%2', 'Voici la photo')")
            .arg(directId).arg(imageSource)).toInt();
    QVariantMap imageMsg = messageById(
        c(QStringLiteral("messagesOf(%1)").arg(directId)).toList(), imageMsgId);
    const QVariantMap imageAtt = imageMsg.value("attachment").toMap();
    const QString imageStored = localOf(imageAtt.value("storagePath").toString());
    check(imageMsgId > 0 && msgSignals == 1 && convSignals == 1 &&
              imageMsg.value("authorId").toInt() == aliceId &&
              imageMsg.value("text").toString() == QStringLiteral("Voici la photo") &&
              imageAtt.value("mediaType").toString() == QStringLiteral("IMAGE") &&
              imageAtt.value("mimeType").toString() == QStringLiteral("image/png") &&
              imageAtt.value("fileName").toString() == QStringLiteral("photo.png") &&
              imageAtt.value("sizeBytes").toInt() == pngBytes.size() &&
              imageAtt.value("exists").toBool() &&
              QFileInfo(imageStored).exists() &&
              imageStored.contains(
                  QString("/media/conversations/%1/").arg(aliceId)),
          "1. Image envoyée en privé : auteur, légende, type, taille, chemin et existence.");
    check(c(QStringLiteral("lastError")).toString().isEmpty(),
          "1bis. Aucune erreur après un envoi réussi.");

    // La recherche M8 porte sur la légende et non sur le jeton interne.
    check(c(QStringLiteral("searchMessages('Voici la photo')")).toList().size() == 1 &&
              c(QStringLiteral("searchMessages('ngoma:attachment')")).toList().isEmpty(),
          "1ter. Recherche M8 : légende visible, jeton interne invisible.");

    // --- ENVOI VIDÉO EN GROUPE ---
    resetSignals();
    const int videoMsgId = c(QStringLiteral(
        "sendAttachment(%1, '%2', '')")
            .arg(groupId).arg(videoSource)).toInt();
    const QVariantMap videoMsg = messageById(
        c(QStringLiteral("messagesOf(%1)").arg(groupId)).toList(), videoMsgId);
    const QVariantMap videoAtt = videoMsg.value("attachment").toMap();
    check(videoMsgId > 0 && msgSignals == 1 && convSignals == 1 &&
              videoMsg.value("text").toString().isEmpty() &&
              videoAtt.value("mediaType").toString() == QStringLiteral("VIDEO") &&
              videoAtt.value("mimeType").toString().startsWith("video/") &&
              videoAtt.value("fileName").toString() == QStringLiteral("clip.mp4") &&
              videoAtt.value("exists").toBool() &&
              conversationById(c(QStringLiteral("conversations")).toList(), groupId)
                  .value("unread").toInt() == 0,
          "2. Vidéo envoyée en groupe : aperçu typé, compteur de l'auteur inchangé.");

    loginAs(bobId, QStringLiteral("bob@example.test"));
    check(conversationById(c(QStringLiteral("conversations")).toList(), groupId)
              .value("unread").toInt() == 1,
          "2bis. Le destinataire du groupe voit la pièce jointe comme non lue.");
    loginAs(aliceId, QStringLiteral("alice@example.test"));

    // --- ENVOI DOCUMENT AVEC NOM HOSTILE ---
    const QString hostileSource =
        writeFile(fixtures, "notes..pdf", textBytes);
    resetSignals();
    const int docMsgId = c(QStringLiteral(
        "sendAttachment(%1, '%2', 'Notes')")
            .arg(groupId).arg(hostileSource)).toInt();
    const QVariantMap docMsg = messageById(
        c(QStringLiteral("messagesOf(%1)").arg(groupId)).toList(), docMsgId);
    const QVariantMap docAtt = docMsg.value("attachment").toMap();
    check(docMsgId > 0 && msgSignals == 1 && convSignals == 1 &&
              docAtt.value("mediaType").toString() == QStringLiteral("DOCUMENT") &&
              docAtt.value("fileName").toString() == QStringLiteral("notes..pdf") &&
              docAtt.value("sizeBytes").toInt() == textBytes.size() &&
              docAtt.value("exists").toBool() &&
              docMsg.value("text").toString() == QStringLiteral("Notes"),
          "3. Document envoyé en groupe : nom, type, taille et légende.");

    // --- FICHIER INEXISTANT ET INACCESSIBLE ---
    resetSignals();
    const int messagesBeforeErrors =
        c(QStringLiteral("messagesOf(%1)").arg(directId)).toList().size();
    check(c(QStringLiteral("sendAttachment(%1, '%2', '')")
                .arg(directId)
                .arg(QDir(fixtures).filePath("absent.pdf"))).toInt() == 0 &&
              !c(QStringLiteral("lastError")).toString().isEmpty() &&
              msgSignals == 0 &&
              c(QStringLiteral("messagesOf(%1)").arg(directId)).toList().size() ==
                  messagesBeforeErrors,
          "4. Fichier inexistant refusé, erreur exposée, aucun message créé.");

    const QString unreadable = writeFile(fixtures, "secret.txt", textBytes);
    QFile::setPermissions(unreadable, QFileDevice::Permissions{});
    resetSignals();
    check(c(QStringLiteral("sendAttachment(%1, '%2', '')")
                .arg(directId).arg(unreadable)).toInt() == 0 &&
              !c(QStringLiteral("lastError")).toString().isEmpty() &&
              msgSignals == 0 &&
              c(QStringLiteral("messagesOf(%1)").arg(directId)).toList().size() ==
                  messagesBeforeErrors,
          "5. Fichier inaccessible refusé sans enregistrement.");

    // --- ERREUR DE COPIE ---
    const QString ownerStorage =
        QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
            .filePath(QString("media/conversations/%1").arg(aliceId));
    QFile::setPermissions(ownerStorage, QFileDevice::ReadOwner | QFileDevice::ExeOwner);
    resetSignals();
    check(c(QStringLiteral("sendAttachment(%1, '%2', '')")
                .arg(directId).arg(docSource)).toInt() == 0 &&
              !c(QStringLiteral("lastError")).toString().isEmpty() &&
              msgSignals == 0 &&
              c(QStringLiteral("messagesOf(%1)").arg(directId)).toList().size() ==
                  messagesBeforeErrors,
          "6. Erreur de copie : échec signalé, aucun message enregistré.");
    QFile::setPermissions(ownerStorage,
                          QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                              QFileDevice::ExeOwner);

    // --- ERREUR D'ENREGISTREMENT SQLITE + NETTOYAGE DU FICHIER COPIÉ ---
    const QStringList beforeCopy = QDir(ownerStorage).entryList(QDir::Files);
    check(execOnTemporaryDb(QStringLiteral(
              "CREATE TRIGGER m9_fail_media BEFORE INSERT ON ngoma_models_Media "
              "BEGIN SELECT RAISE(ABORT, 'insert media refuse'); END;")),
          "7. Trigger de panne SQLite installé sur la base temporaire isolée.");
    resetSignals();
    check(c(QStringLiteral("sendAttachment(%1, '%2', 'Echec SQL')")
                .arg(directId).arg(docSource)).toInt() == 0 &&
              !c(QStringLiteral("lastError")).toString().isEmpty() &&
              msgSignals == 0 &&
              c(QStringLiteral("messagesOf(%1)").arg(directId)).toList().size() ==
                  messagesBeforeErrors,
          "7bis. Échec d'enregistrement SQLite : aucun message, erreur propagée.");
    check(execOnTemporaryDb(
              QStringLiteral("DROP TRIGGER m9_fail_media;")),
          "7ter. Trigger de panne retiré.");
    check(QDir(ownerStorage).entryList(QDir::Files) == beforeCopy,
          "7quater. Aucun fichier orphelin laissé par l'envoi avorté.");

    // --- TEXTE SANS PIÈCE JOINTE : ABSENCE DE RÉGRESSION ---
    resetSignals();
    check(c(QStringLiteral("send(%1, 'Message texte simple', 0)")
                .arg(directId)).toBool(),
          "8. Message texte envoyé sans pièce jointe.");
    const int textMsgId = c(QStringLiteral(
        "searchMessages('Message texte simple')[0].id")).toInt();
    const QVariantMap textMsg = messageById(
        c(QStringLiteral("messagesOf(%1)").arg(directId)).toList(), textMsgId);
    check(textMsg.value("text").toString() == QStringLiteral("Message texte simple") &&
              textMsg.value("attachment").toMap().isEmpty(),
          "8bis. Message texte intact, sans pièce jointe.");

    const QString lookalike =
        QStringLiteral("[[ngoma:attachment:999999]] texte littéral");
    check(c(QStringLiteral("send(%1, \"%2\", 0)")
                .arg(directId).arg(lookalike)).toBool(),
          "8ter. Texte ressemblant à un jeton sans média correspondant envoyé.");
    const int lookalikeId =
        c(QStringLiteral("searchMessages('texte littéral')[0].id")).toInt();
    const QVariantMap lookalikeMsg = messageById(
        c(QStringLiteral("messagesOf(%1)").arg(directId)).toList(), lookalikeId);
    check(lookalikeMsg.value("text").toString() == lookalike &&
              lookalikeMsg.value("attachment").toMap().isEmpty(),
          "8quater. Référence SQLite invalide : texte conservé, aucune pièce jointe inventée.");

    const int docMediaBefore =
        docMsg.value("attachment").toMap().value("id").toInt();
    check(c(QStringLiteral("edit(%1, 'Notes mises à jour')")
                .arg(docMsgId)).toBool(),
          "8quinquies. Modification de la légende d'une pièce jointe.");
    const QVariantMap editedDoc = messageById(
        c(QStringLiteral("messagesOf(%1)").arg(groupId)).toList(), docMsgId);
    check(editedDoc.value("text").toString() == QStringLiteral("Notes mises à jour") &&
              editedDoc.value("edited").toBool() &&
              editedDoc.value("attachment").toMap().value("id").toInt() ==
                  docMediaBefore &&
              editedDoc.value("attachment").toMap().value("exists").toBool(),
          "8sexies. La modification conserve l'attachement et son fichier.");

    // --- SUPPRESSION ET CONSERVATION DES FICHIERS PARTAGÉS ---
    const QString storedImage = imageStored;
    check(c(QStringLiteral("remove(%1)").arg(imageMsgId)).toBool() &&
              messageById(c(QStringLiteral("messagesOf(%1)").arg(directId))
                              .toList(), imageMsgId).value("deleted").toBool() &&
              QFileInfo(storedImage).exists() &&
              QFileInfo(imageSource).exists(),
          "9. Suppression d'un message avec pièce jointe : fichier conservé.");

    const int secondImageMsgId = c(QStringLiteral(
        "sendAttachment(%1, '%2', 'Copie groupée')")
            .arg(groupId).arg(imageSource)).toInt();
    const QVariantMap secondImageAtt = messageById(
        c(QStringLiteral("messagesOf(%1)").arg(groupId)).toList(),
        secondImageMsgId).value("attachment").toMap();
    const QString secondStored =
        localOf(secondImageAtt.value("storagePath").toString());
    check(secondImageMsgId > 0 && !secondStored.isEmpty() &&
              secondStored != storedImage &&
              QFileInfo(secondStored).exists() &&
              QFileInfo(storedImage).exists(),
          "10. Deux envois du même fichier créent deux stockages indépendants.");

    // --- FICHIER DEVENU ABSENT APRÈS ENREGISTREMENT ---
    check(QFile::remove(storedImage),
          "11. Fichier stocké retiré de la base temporaire pour simuler une perte.");
    c(QStringLiteral("reload()"));
    const QVariantMap nowMissing = messageById(
        c(QStringLiteral("messagesOf(%1)").arg(directId)).toList(), imageMsgId);
    check(nowMissing.value("attachment").toMap().value("exists").toBool() == false,
          "11bis. Pièce jointe manquante signalée sans erreur de lecture.");

    // --- AFFICHAGE QML DES PIÈCES JOINTES ---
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

    const QUrl standaloneUrl = QUrl::fromLocalFile(
        temporaryDirectory.filePath(QStringLiteral("instantiate.qml")));

    // Instancier d'abord le singleton AppBridge du module, puis émettre un signal
    // C++ pour qu'il charge les données comme dans l'application réelle.
    QQmlComponent probeComponent(&engine);
    probeComponent.setData(
        "import QtQuick\nimport ai.tambo.foundation.ngoma 1.0\n"
        "Item { property int count: AppBridge.messages.length }\n",
        standaloneUrl);
    QObject *probe = probeComponent.create();
    check(probe != nullptr && probe->property("count").toInt() == 0,
          QStringLiteral("12. Singleton AppBridge du module instancié : %1")
              .arg(probe ? QStringLiteral("ok")
                         : probeComponent.errorString()));
    delete probe;
    check(c(QStringLiteral("send(%1, 'Rafraîchissement QML', 0)")
                .arg(directId)).toBool(),
          "12bis. Signal C++ déclenchant le chargement du singleton QML.");

    bool qmlOk = true;
    for (int conversationId : {directId, groupId}) {
        QQmlComponent viewComponent(&engine);
        viewComponent.setData(
            QStringLiteral("import ai.tambo.foundation.ngoma 1.0\n"
                           "ConversationView { conversationId: %1 }\n")
                .arg(conversationId).toUtf8(),
            standaloneUrl);
        QObject *view = viewComponent.create();
        if (!view) {
            qWarning().noquote() << "[ECHEC QML]" << viewComponent.errorString();
            qmlOk = false;
        } else {
            if (view->property("messages").toList().isEmpty())
                qmlOk = false;
            delete view;
        }
    }
    check(qmlOk,
          "12ter. ConversationView s'instancie avec image, vidéo, document et fichier absent.");

    QQmlComponent allScreensComponent(&engine);
    allScreensComponent.setData(
        "import QtQuick\nimport ai.tambo.foundation.ngoma 1.0\n"
        "Item { ConversationView { conversationId: 1; visible: false } "
        "HomeScreen { visible: false } }\n",
        standaloneUrl);
    QObject *screens = allScreensComponent.create();
    check(screens != nullptr,
          QStringLiteral("13. Écrans QML chargés après ajout du sélecteur : %1")
              .arg(screens ? QStringLiteral("ok")
                           : allScreensComponent.errorString()));
    delete screens;
    delete appBridge;

    qInfo().noquote() << "========== RESULTAT ==========";
    if (failures == 0) {
        qInfo().noquote() << "TOUS LES TESTS DE PIECES JOINTES ONT REUSSI.";
        return 0;
    }
    qWarning().noquote() << failures << "TEST(S) EN ECHEC.";
    return 1;
}
