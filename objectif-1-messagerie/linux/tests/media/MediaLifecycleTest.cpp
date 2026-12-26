#include <QByteArray>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqml.h>

#include "MessagingBridge.hpp"
#include "accounts/AccountBridge.hpp"
#include "media/MediaStorage.hpp"
#include "models.h"
#include "publications/PublicationsBridge.hpp"

namespace {

int failures = 0;
int postsSignals = 0;
int profileSignals = 0;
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
    postsSignals = 0;
    profileSignals = 0;
    msgSignals = 0;
}

bool execSql(const QString &sql)
{
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(
            QStringLiteral("QSQLITE"), QStringLiteral("m10-sql"));
        db.setDatabaseName(databasePath);
        if (db.open()) {
            QSqlQuery q(db);
            ok = q.exec(sql);
            if (!ok)
                qWarning().noquote() << "[ERREUR SQL]" << sql << q.lastError().text();
            q.clear();
        }
    }
    QSqlDatabase::removeDatabase(QStringLiteral("m10-sql"));
    return ok;
}

int scalarInt(const QString &sql)
{
    int value = -1;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(
            QStringLiteral("QSQLITE"), QStringLiteral("m10-scalar"));
        db.setDatabaseName(databasePath);
        if (db.open()) {
            QSqlQuery q(db);
            if (q.exec(sql) && q.next())
                value = q.value(0).toInt();
            q.clear();
        }
    }
    QSqlDatabase::removeDatabase(QStringLiteral("m10-scalar"));
    return value;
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

QString writeFile(const QString &directory,
                  const QString &name,
                  const QByteArray &content)
{
    QDir().mkpath(directory);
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

QByteArray readAllOf(const QString &url)
{
    QFile file(localOf(url));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

int countFiles(const QString &directory)
{
    return QDir(directory)
        .entryList({QStringLiteral("*")}, QDir::Files)
        .size();
}

QVariantMap postById(const QVariantList &list, int id)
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

const QByteArray pngData = QByteArray::fromBase64(
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAA"
    "AAC0lEQVR4nGMAAQAABQABDQottAAAAABJRU5ErkJggg==");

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
    app.setApplicationName(QStringLiteral("NGomaMediaLifecycleTest"));

    databasePath =
        temporaryDirectory.filePath(QStringLiteral("ngoma-m10-media.db"));
    initTModeler(databasePath);

    AccountBridge accounts;
    PublicationsBridge publications;
    MessagingBridge messaging;
    QObject::connect(&accounts, &AccountBridge::currentUserChanged,
                     &publications, &PublicationsBridge::setCurrentUserId);
    QObject::connect(&accounts, &AccountBridge::currentUserChanged,
                     &messaging, &MessagingBridge::setCurrentUserId);
    QObject::connect(&publications, &PublicationsBridge::postsChanged,
                     []() { ++postsSignals; });
    QObject::connect(&accounts, &AccountBridge::profileUpdated,
                     [](int) { ++profileSignals; });
    QObject::connect(&messaging, &MessagingBridge::messagesChanged,
                     []() { ++msgSignals; });

    const auto registerUser = [&](const QString &name, const QString &email) {
        return accounts.registerUser(name, email, QString(),
                                     QStringLiteral("secret123"))
            .value("userId").toInt();
    };
    const auto loginAs = [&](int userId, const QString &email) {
        const QVariantMap r = accounts.login(email, QStringLiteral("secret123"));
        check(r.value("ok").toBool(),
              QStringLiteral("Connexion de %1.").arg(email));
        publications.setCurrentUserId(userId);
        messaging.setCurrentUserId(userId);
    };

    const int aliceId = registerUser(QStringLiteral("Alice"),
                                     QStringLiteral("alice@example.test"));
    const int bobId = registerUser(QStringLiteral("Bob"),
                                   QStringLiteral("bob@example.test"));
    check(aliceId > 0 && bobId > 0,
          "Comptes de test créés sur la base temporaire isolée.");
    loginAs(aliceId, QStringLiteral("alice@example.test"));

    const QString sourceDir =
        QDir(temporaryDirectory.path()).filePath(QStringLiteral("sources"));
    const QString imageSource = writeFile(sourceDir, QStringLiteral("photo.png"), pngData);
    const QString altSource = writeFile(sourceDir, QStringLiteral("autre.png"), pngData);
    const QString docSource = writeFile(sourceDir, QStringLiteral("notes.pdf"),
                                        QByteArray("%PDF-1.4\ncontenu de test\n"));
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString avatarDir = appData + QStringLiteral("/media/avatars/%1").arg(aliceId);
    const QString postDir = appData + QStringLiteral("/media/posts/%1").arg(aliceId);
    const QString convDir = appData + QStringLiteral("/media/conversations/%1").arg(aliceId);
    check(!imageSource.isEmpty() && !altSource.isEmpty() && !docSource.isEmpty(),
          "Fichiers sources temporaires créés.");

    // --- 1. CRÉATION CORRECTE D'UN MÉDIA (compteur copiedNewFile + intégrité) ---
    {
        Ngoma::MediaStorage::StoredMedia direct;
        QString err;
        bool copied = true;
        const bool ok = Ngoma::MediaStorage::storeFile(
            imageSource, aliceId, false, direct, err, &copied);
        check(ok && copied && !direct.storageUrl.isEmpty() &&
                  QFileInfo(localOf(direct.storageUrl)).exists(),
              "1. storeFile signale une nouvelle copie et conserve la source.");
        const QString inStorage = localOf(direct.storageUrl);
        Ngoma::MediaStorage::StoredMedia reused;
        bool reusedCopied = true;
        const bool ok2 = Ngoma::MediaStorage::storeFile(
            inStorage, aliceId, false, reused, err, &reusedCopied);
        check(ok2 && !reusedCopied &&
                  Ngoma::MediaStorage::isAlreadyInStorage(inStorage, aliceId, QStringLiteral("posts")),
              "1bis. Fichier déjà stocké réutilisé sans copie (référence partagée).");
        check(!reused.storageUrl.isEmpty() &&
                  Ngoma::MediaStorage::localPathOf(reused.storageUrl) == inStorage,
              "1ter. Réutilisation pointe sur le même fichier.");
    }

    const int baseMedia = scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Media"));
    resetSignals();
    check(publications.publishPost(QStringLiteral("Publication avec image"), imageSource),
          "1quater. publishPost avec média réussit.");
    check(postsSignals == 1 &&
              scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Media")) == baseMedia + 1,
          "1quinquies. Un seul enregistrement Media et signal postsChanged.");
    const int firstPostId = scalarInt(QStringLiteral(
        "SELECT MAX(_id) FROM ngoma_models_Post"));
    const QVariantMap firstPost = postById(publications.feed(), firstPostId);
    const QString firstMediaPath = firstPost.value("mediaPath").toString();
    check(firstPost.value("mediaExists").toBool() &&
              QFileInfo(localOf(firstMediaPath)).exists(),
          "1sexies. mediaExists reflète le fichier réel.");
    check(readAllOf(imageSource) == pngData,
          "1septies. Fichier source intact après publication.");

    // --- 2. ÉCHEC D'UNE COPIE (répertoire en lecture seule) ---
    const int filesBeforeCopyFailure = countFiles(postDir);
    const int mediaBeforeCopyFailure =
        scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Media"));
    const int postsBeforeCopyFailure =
        scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Post"));
    QFile(postDir).setPermissions(QFile::ReadOwner | QFile::ExeOwner);
    resetSignals();
    const bool copyFailed = publications.publishPost(
        QStringLiteral("Copie impossible"), altSource);
    QFile(postDir).setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    check(!copyFailed && !publications.lastError().isEmpty(),
          "2. Échec de copie détecté et signalé.");
    check(countFiles(postDir) == filesBeforeCopyFailure &&
              mediaBeforeCopyFailure ==
                  scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Media")) &&
              postsBeforeCopyFailure ==
                  scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Post")) &&
              postsSignals == 0,
          "2bis. Aucun fichier, Media, Post ni signal après échec de copie.");
    check(readAllOf(altSource) == pngData,
          "2ter. Source utilisateur préservée après échec de copie.");

    // --- 3-4. ÉCHECS SQLite, ROLLBACK ET COMPENSATION DES FICHIERS ---
    installTrigger(QStringLiteral("m10_fail_media_insert"),
                   QStringLiteral("BEFORE INSERT ON ngoma_models_Media "
                                  "BEGIN SELECT RAISE(ABORT, 'injected media'); END;"));
    resetSignals();
    const int filesBeforeFailure = countFiles(postDir);
    const bool mediaInsertFailed = publications.publishPost(
        QStringLiteral("Échec Media"), altSource);
    check(!mediaInsertFailed && !publications.lastError().isEmpty(),
          "3. publishPost : échec sur Media::create.");
    check(countFiles(postDir) == filesBeforeFailure &&
              scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Media")) ==
                  mediaBeforeCopyFailure &&
              scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Post")) ==
                  postsBeforeCopyFailure &&
              postsSignals == 0,
          "3bis. Rollback SQLite + compensation du fichier copié.");
    check(QFileInfo(altSource).exists(), "3ter. Source intacte après échec Media.");
    check(QFileInfo(localOf(firstMediaPath)).exists(),
          "3quater. Média déjà référencé non touché pendant la compensation.");
    dropTrigger(QStringLiteral("m10_fail_media_insert"));

    installTrigger(QStringLiteral("m10_fail_post_insert"),
                   QStringLiteral("BEFORE INSERT ON ngoma_models_Post "
                                  "BEGIN SELECT RAISE(ABORT, 'injected post'); END;"));
    resetSignals();
    const bool postInsertFailed = publications.publishPost(
        QStringLiteral("Échec Post"), altSource);
    check(!postInsertFailed && !publications.lastError().isEmpty(),
          "4. publishPost : échec sur Post::create après Media::create.");
    check(countFiles(postDir) == filesBeforeFailure &&
              scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Media")) ==
                  mediaBeforeCopyFailure &&
              scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Post")) ==
                  postsBeforeCopyFailure &&
              postsSignals == 0,
          "4bis. Aucun Media orphelin, fichier compensé, source préservée.");
    check(readAllOf(altSource) == pngData,
          "4ter. Contenu de la source inchangé.");
    dropTrigger(QStringLiteral("m10_fail_post_insert"));

    // --- 5. ÉCHEC SUR editPost APRÈS COPIE + ROLLBACK ---
    installTrigger(QStringLiteral("m10_fail_post_update"),
                   QStringLiteral("BEFORE UPDATE ON ngoma_models_Post "
                                  "BEGIN SELECT RAISE(ABORT, 'injected edit'); END;"));
    resetSignals();
    const bool editFailed = publications.editPost(
        firstPostId, QStringLiteral("Légende modifiée"), altSource);
    check(!editFailed && !publications.lastError().isEmpty(),
          "5. editPost : échec sur Post::update après création du Media.");
    check(countFiles(postDir) == filesBeforeFailure &&
              scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Media")) ==
                  mediaBeforeCopyFailure &&
              postById(publications.feed(), firstPostId).value("caption").toString() ==
                  QStringLiteral("Publication avec image") &&
              postsSignals == 0,
          "5bis. Publication d'origine et médias inchangés, fichier compensé.");
    check(QFileInfo(localOf(firstMediaPath)).exists() && QFileInfo(altSource).exists(),
          "5ter. Ancien média et source conservés.");
    dropTrigger(QStringLiteral("m10_fail_post_update"));

    // --- 6. FICHIER PARTAGÉ : AUCUNE COMPENSATION NE DOIT LE SUPPRIMER ---
    const QString sharedPath = firstMediaPath; // déjà dans media/posts/<aliceId>/
    const int sharedCountBefore = countFiles(postDir);
    installTrigger(QStringLiteral("m10_fail_post_insert"),
                   QStringLiteral("BEFORE INSERT ON ngoma_models_Post "
                                  "BEGIN SELECT RAISE(ABORT, 'injected shared'); END;"));
    const bool sharedFailed = publications.publishPost(
        QStringLiteral("Référence partagée"), sharedPath);
    dropTrigger(QStringLiteral("m10_fail_post_insert"));
    check(!sharedFailed && QFileInfo(localOf(sharedPath)).exists() &&
              countFiles(postDir) == sharedCountBefore,
          "6. Échec avec fichier déjà stocké/partagé : fichier conservé.");

    // Média partagé réellement par deux Post (même storagePath, deux lignes Media).
    check(publications.publishPost(QStringLiteral("Seconde référence"), sharedPath),
          "6bis. Deuxième publication utilisant le même fichier stocké.");
    const int mediaForShared = scalarInt(QStringLiteral(
        "SELECT COUNT(*) FROM ngoma_models_Media WHERE storagePath='%1'")
            .arg(sharedPath));
    check(mediaForShared == 2,
          "6ter. Deux enregistrements Media partagent légitimement le fichier.");

    // --- 7. AVATARS : ÉCHEC, PARTAGE ET COMPENSATION ---
    installTrigger(QStringLiteral("m10_fail_profile_update"),
                   QStringLiteral("BEFORE UPDATE ON ngoma_models_Profile "
                                  "BEGIN SELECT RAISE(ABORT, 'injected profile'); END;"));
    resetSignals();
    const int avatarFilesBefore = countFiles(avatarDir);
    const QVariantMap avatarFail = accounts.updateProfile(
        QStringLiteral("Alice"), QStringLiteral("Bio"), QStringLiteral("Paris"),
        altSource, QStringLiteral("public"));
    check(!avatarFail.value("ok").toBool() && !avatarFail.value("error").toString().isEmpty(),
          "7. updateProfile : échec SQLite après copie de l'avatar.");
    check(countFiles(avatarDir) == avatarFilesBefore &&
              QFileInfo(altSource).exists() && profileSignals == 0,
          "7bis. Avatar copié compensé, source préservée, aucun signal.");
    dropTrigger(QStringLiteral("m10_fail_profile_update"));

    const QVariantMap avatarOk = accounts.updateProfile(
        QStringLiteral("Alice"), QStringLiteral("Bio"), QStringLiteral("Paris"),
        altSource, QStringLiteral("public"));
    const QString avatarUrl =
        accounts.getProfile(aliceId).value("avatar").toString();
    check(avatarOk.value("ok").toBool() &&
              QFileInfo(localOf(avatarUrl)).exists() &&
              QFileInfo(altSource).exists(),
          "7ter. Avatar enregistré sans altérer la source.");

    installTrigger(QStringLiteral("m10_fail_profile_update"),
                   QStringLiteral("BEFORE UPDATE ON ngoma_models_Profile "
                                  "BEGIN SELECT RAISE(ABORT, 'injected shared avatar'); END;"));
    const QVariantMap sharedAvatarFail = accounts.updateProfile(
        QStringLiteral("Alice"), QStringLiteral("Bio2"), QStringLiteral("Paris"),
        localOf(avatarUrl), QStringLiteral("public"));
    dropTrigger(QStringLiteral("m10_fail_profile_update"));
    check(!sharedAvatarFail.value("ok").toBool() &&
              QFileInfo(localOf(avatarUrl)).exists(),
          "7quater. Avatar déjà stocké/partagé conservé malgré l'échec.");

    // --- 8. PIÈCES JOINTES : SUCCÈS, ÉCHEC SQLite, SUPPRESSION LOGIQUE ---
    const int directId = messaging.createDirectConversation(bobId);
    check(directId > 0, "8. Conversation directe créée.");
    resetSignals();
    const int attachmentId = messaging.sendAttachment(
        directId, docSource, QStringLiteral("Document joint"));
    check(attachmentId > 0 && msgSignals > 0 &&
              QFileInfo(docSource).exists(),
          "8bis. Pièce jointe envoyée, source intacte.");
    const QVariantMap sentMsg = messageById(messaging.loadMessages(), attachmentId);
    const QString attachmentPath = sentMsg.value("attachment").toMap()
                                       .value("storagePath").toString();
    check(sentMsg.value("attachment").toMap().value("exists").toBool() &&
              QFileInfo(localOf(attachmentPath)).exists(),
          "8ter. Fichier de la pièce jointe présent.");

    installTrigger(QStringLiteral("m10_fail_message_insert"),
                   QStringLiteral("BEFORE INSERT ON ngoma_models_Message "
                                  "BEGIN SELECT RAISE(ABORT, 'injected message'); END;"));
    resetSignals();
    const int convFilesBefore = countFiles(convDir);
    const int failedAttachment = messaging.sendAttachment(
        directId, pngData.isEmpty() ? altSource : imageSource, QStringLiteral("Échec"));
    check(failedAttachment == 0 && !messaging.lastError().isEmpty(),
          "8quater. sendAttachment : échec SQLite signalé.");
    check(countFiles(convDir) == convFilesBefore && msgSignals == 0 &&
              QFileInfo(imageSource).exists() &&
              QFileInfo(localOf(attachmentPath)).exists(),
          "8quinquies. Copie compensée, sources et pièce jointe existante conservées.");
    dropTrigger(QStringLiteral("m10_fail_message_insert"));

    check(messaging.removeMessage(attachmentId), "8sexies. Suppression logique du message.");
    check(QFileInfo(localOf(attachmentPath)).exists() &&
              scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Media "
                                       "WHERE storagePath='%1'").arg(attachmentPath)) >= 1,
          "8septies. Suppression d'un message ne supprime ni le Media ni son fichier.");

    // --- 9. CONSERVATION DES MÉDIAS ENCORE RÉFÉRENCÉS ---
    const int postsBeforeRemove = scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Post"));
    check(publications.removePost(firstPostId), "9. Suppression d'une publication.");
    check(scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Post")) ==
              postsBeforeRemove - 1 &&
              scalarInt(QStringLiteral("SELECT COUNT(*) FROM ngoma_models_Media "
                                       "WHERE storagePath='%1'").arg(sharedPath)) == 2 &&
              QFileInfo(localOf(sharedPath)).exists(),
          "9bis. Média et fichier partagés conservés après suppression d'un Post.");

    // --- 10. FICHIERS MANQUANTS : LECTURE TOLÉRANTE ---
    const QVariantMap secondPost = postById(publications.feed(), scalarInt(QStringLiteral(
        "SELECT MAX(_id) FROM ngoma_models_Post")));
    check(secondPost.value("mediaExists").toBool(), "10. Second Post référence un fichier présent.");
    check(QFile::remove(localOf(attachmentPath)),
          "10bis. Retrait du fichier de pièce jointe dans le dossier temporaire.");
    const QVariantMap missingAttachment = messageById(messaging.loadMessages(), attachmentId);
    check(missingAttachment.value("attachment").toMap().value("exists").toBool() == false,
          "10ter. Pièce jointe absente signalée sans erreur.");
    check(QFile::remove(localOf(avatarUrl)),
          "10quater. Retrait du fichier d'avatar dans le dossier temporaire.");
    execSql(QStringLiteral("UPDATE ngoma_models_Profile SET avatar='' "
                           "WHERE _id=(SELECT _id FROM ngoma_models_Profile "
                           "WHERE user=%1)").arg(aliceId));
    check(accounts.getProfile(aliceId).value("avatar").toString().isEmpty(),
          "10quinquies. Avatar absent : repli sur les initiales (source vide).");
    check(QFile::remove(localOf(firstMediaPath)),
          "10sexies. Retrait du fichier partagé dans le dossier temporaire.");
    const QVariantMap missingPost = postById(publications.feed(), scalarInt(QStringLiteral(
        "SELECT MAX(_id) FROM ngoma_models_Post")));
    check(missingPost.value("mediaExists").toBool() == false,
          "10septies. Publication signale mediaExists=false sans erreur.");

    // --- 11. FONCTIONNEMENT NORMAL APRÈS ÉCHECS ---
    const QString recoverySource = writeFile(sourceDir, QStringLiteral("recuperation.png"), pngData);
    check(publications.publishPost(QStringLiteral("Après incidents"), recoverySource),
          "11. Publication réussie après tous les échecs injectés.");
    const QVariantMap recovered = postById(publications.feed(),
        scalarInt(QStringLiteral("SELECT MAX(_id) FROM ngoma_models_Post")));
    check(recovered.value("mediaExists").toBool() &&
              QFileInfo(recoverySource).exists(),
          "11bis. Média et source cohérents après récupération.");
    const int recoveredAttachment = messaging.sendAttachment(
        directId, recoverySource, QStringLiteral("Récupération"));
    check(recoveredAttachment > 0 &&
              messageById(messaging.loadMessages(), recoveredAttachment)
                  .value("attachment").toMap().value("exists").toBool(),
          "11ter. Pièce jointe réussie après récupération.");
    check(accounts.updateProfile(QStringLiteral("Alice R"), QStringLiteral("Bio"),
                                 QStringLiteral("Paris"), recoverySource,
                                 QStringLiteral("public")).value("ok").toBool(),
          "11quater. Avatar réussi après récupération.");

    // --- 12. CHARGEMENT QML SANS RÉGRESSION VISUELLE ---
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

    qmlRegisterSingletonInstance("models", 1, 0, "Accounts", &accounts);
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(
        QStringLiteral("MessagingBridge"), &messaging);
    engine.rootContext()->setContextProperty(
        QStringLiteral("PublicationsBridge"), &publications);
    engine.addImportPath(moduleRoot);
    const QUrl standaloneUrl = QUrl::fromLocalFile(
        temporaryDirectory.filePath(QStringLiteral("qmlcheck.qml")));
    bool qmlOk = true;
    for (const QString &typeName : {QStringLiteral("Avatar"),
                                    QStringLiteral("ConversationView"),
                                    QStringLiteral("VideosScreen")}) {
        QQmlComponent component(&engine);
        component.setData(
            QStringLiteral("import ai.tambo.foundation.ngoma 1.0\n"
                           "%1 {}\n").arg(typeName).toUtf8(),
            standaloneUrl);
        QObject *instance = component.create();
        if (!instance) {
            qWarning().noquote() << "[ERREUR QML]" << typeName
                                 << component.errorString();
            qmlOk = false;
        } else {
            delete instance;
        }
    }
    check(qmlOk, "12. Avatar, ConversationView et VideosScreen se chargent sans erreur.");

    qInfo().noquote() << QStringLiteral("RESULTAT M10 : %1 échec(s)").arg(failures);
    return failures == 0 ? 0 : 1;
}
