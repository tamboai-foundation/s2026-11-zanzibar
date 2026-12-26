#include <QByteArray>
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include "MessagingBridge.hpp"
#include "accounts/AccountBridge.hpp"
#include "models.h"
#include "publications/PublicationsBridge.hpp"

namespace {

int countMediaRowsForOwner(int ownerId)
{
    int count = 0;
    auto medias = Media::tms.all();
    for (auto &media : medias) {
        if (media.owner.ref() == ownerId) {
            ++count;
        }
    }
    return count;
}

bool writeSamplePng(const QString &path)
{
    // PNG 1x1 valide (détecté image/png par QMimeDatabase::MatchContent).
    static const char *kPngBase64 =
        "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+"
        "ip1sAAAAASUVORK5CYII=";
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    const QByteArray data = QByteArray::fromBase64(kPngBase64);
    return file.write(data) == data.size();
}

} // namespace

int main(int argc, char *argv[])
{
    QTemporaryDir temporaryDirectory;
    if (!temporaryDirectory.isValid()) {
        qCritical() << "[ERREUR] Impossible de créer le dossier temporaire.";
        return 1;
    }

    // Isoler complètement HOME, AppDataLocation (médias) et QSettings (session).
    qputenv("HOME", temporaryDirectory.path().toUtf8());
    qputenv("XDG_DATA_HOME",
            QDir(temporaryDirectory.path()).filePath("xdg-data").toUtf8());
    qputenv("XDG_CONFIG_HOME",
            QDir(temporaryDirectory.path()).filePath("xdg-config").toUtf8());

    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,
                       QSettings::UserScope,
                       QDir(temporaryDirectory.path()).filePath("settings"));

    QCoreApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("TAMBOai"));
    app.setApplicationName(QStringLiteral("NGomaAccountsTest"));

    const QString databasePath =
        temporaryDirectory.filePath(QStringLiteral("ngoma-accounts-test.db"));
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

    qInfo() << "\n========== TESTS FIABILITE COMPTES & PROFILS ==========";

    // --------------------------------------------------------
    // 1. Aucun compte créé automatiquement sur une base vierge
    // --------------------------------------------------------
    AccountBridge accounts;
    check(accounts.searchUsers(QString()).isEmpty(),
          "Aucun compte créé automatiquement sur une base vierge.");

    // --------------------------------------------------------
    // 2. Validations d'inscription et unicité email/téléphone
    // --------------------------------------------------------
    check(!accounts.registerUser("", "a@b.local", "", "secret123").value("ok").toBool(),
          "Inscription refusée sans nom.");
    check(!accounts.registerUser("Alice", "", "", "secret123").value("ok").toBool(),
          "Inscription refusée sans e-mail ni téléphone.");
    check(!accounts.registerUser("Alice", "alice@test.local", "", "12345").value("ok").toBool(),
          "Inscription refusée si mot de passe < 6 caractères.");

    const QVariantMap regAlice = accounts.registerUser(
        "Alice Test", "Alice@Test.local", "690000001", "secret123");
    const int aliceId = regAlice.value("userId").toInt();
    check(regAlice.value("ok").toBool() && aliceId > 0,
          "Inscription valide d'Alice réussie.");
    check(accounts.currentUserId() == aliceId,
          "Alice est connectée après inscription.");

    check(!accounts.registerUser("Alice 2", "alice@test.local", "", "secret123").value("ok").toBool(),
          "Doublon d'e-mail (insensible à la casse) refusé.");
    check(!accounts.registerUser("Alice 3", "other@test.local", "690000001", "secret123").value("ok").toBool(),
          "Doublon de téléphone refusé.");

    // Vérifier la persistance de session après inscription.
    {
        QSettings settings;
        check(settings.value("session/currentUserId").toInt() == aliceId,
              "Identifiant de session enregistré dans QSettings après inscription.");
    }

    // --------------------------------------------------------
    // 3. Inscription d'un second utilisateur et visibilité privée
    // --------------------------------------------------------
    const QVariantMap regBob = accounts.registerUser(
        "Bob Test", "bob@test.local", "690000002", "bobpass123");
    const int bobId = regBob.value("userId").toInt();
    check(regBob.value("ok").toBool() && bobId > 0 && bobId != aliceId,
          "Inscription valide de Bob avec un ID distinct.");

    // Bob modifie son profil en privé.
    int bobProfileUpdatedCount = 0;
    QObject::connect(&accounts, &AccountBridge::profileUpdated, [&](int id) {
        if (id == bobId) ++bobProfileUpdatedCount;
    });

    const QVariantMap bobUpd = accounts.updateProfile(
        "Bob Privé", "Bio secrète", "Douala", "", "private");
    check(bobUpd.value("ok").toBool() && bobProfileUpdatedCount == 1,
          "Modification du profil de Bob réussie et signal profileUpdated émis.");

    // Owner voit tout.
    const QVariantMap bobAsOwner = accounts.getProfile(bobId);
    check(bobAsOwner.value("isOwner").toBool() &&
              bobAsOwner.value("bio").toString() == "Bio secrète" &&
              bobAsOwner.value("location").toString() == "Douala" &&
              bobAsOwner.value("email").toString() == "bob@test.local",
          "Le propriétaire voit sa bio, sa localisation et son e-mail.");

    // Déconnexion + reconnexion d'Alice.
    accounts.logout();
    check(accounts.currentUserId() == 0,
          "Déconnexion remet currentUserId à 0.");
    {
        QSettings settings;
        check(!settings.contains("session/currentUserId"),
              "La déconnexion efface session/currentUserId.");
    }

    check(!accounts.login("alice@test.local", "mauvais").value("ok").toBool(),
          "Connexion refusée avec mauvais mot de passe.");
    check(!accounts.login("inconnu@test.local", "secret123").value("ok").toBool(),
          "Connexion refusée avec identifiant inconnu.");

    const QVariantMap loginAlice = accounts.login("ALICE@TEST.LOCAL", "secret123");
    check(loginAlice.value("ok").toBool() && accounts.currentUserId() == aliceId,
          "Connexion réussie avec e-mail en majuscules.");

    const QVariantMap bobAsAlice = accounts.getProfile(bobId);
    check(!bobAsAlice.value("isOwner").toBool() &&
              bobAsAlice.value("bio").toString().isEmpty() &&
              bobAsAlice.value("location").toString().isEmpty() &&
              !bobAsAlice.contains("email"),
          "Un profil privé masque bio, localisation et e-mail aux autres membres.");

    // --------------------------------------------------------
    // 4. Avatar : stockage, avatarMediaId, non-duplication et rollback sûr
    // --------------------------------------------------------
    const QString samplePng = temporaryDirectory.filePath("sample-avatar.png");
    check(writeSamplePng(samplePng),
          "Image PNG de test créée.");

    const QVariantMap updAvatar = accounts.updateProfile(
        "Alice Display", "Bio Alice", "Yaoundé",
        QUrl::fromLocalFile(samplePng).toString(), "public");
    check(updAvatar.value("ok").toBool(),
          "Sauvegarde du profil avec avatar réussie.");

    const QVariantMap aliceProfile = accounts.getProfile(aliceId);
    const int mediaId = aliceProfile.value("avatarMediaId").toInt();
    const QString storedAvatarUrl = aliceProfile.value("avatar").toString();
    const QString storedAvatarFile = QUrl(storedAvatarUrl).toLocalFile();

    check(mediaId > 0,
          "getProfile() retourne un avatarMediaId > 0.");
    check(!storedAvatarUrl.isEmpty() && QFileInfo::exists(storedAvatarFile),
          "Le fichier avatar stocké existe sur disque.");
    check(countMediaRowsForOwner(aliceId) == 1,
          "Une seule entrée Media créée pour l'avatar.");

    // Vérifier aussi dans searchUsers().
    bool foundInSearch = false;
    for (const QVariant &entry : accounts.searchUsers("Alice Display")) {
        const QVariantMap item = entry.toMap();
        if (item.value("id").toInt() == aliceId &&
            item.value("avatarMediaId").toInt() == mediaId &&
            item.value("avatar").toString() == storedAvatarUrl) {
            foundInSearch = true;
        }
    }
    check(foundInSearch,
          "searchUsers() expose le même avatarMediaId et la même URL avatar.");

    // Resauvegarder nom/bio sans changer l'avatar ne recrée pas de Media.
    const QVariantMap updBioOnly = accounts.updateProfile(
        "Alice Display 2", "Nouvelle bio", "Yaoundé", storedAvatarUrl, "public");
    check(updBioOnly.value("ok").toBool() &&
              countMediaRowsForOwner(aliceId) == 1 &&
              accounts.getProfile(aliceId).value("avatarMediaId").toInt() == mediaId,
          "Modifier le profil sans changer l'avatar conserve le même avatarMediaId sans doublon.");

    // Un avatar invalide échoue sans altérer le profil ni supprimer le fichier existant.
    const QVariantMap updBadAvatar = accounts.updateProfile(
        "Alice Display 2", "Bio cassée", "Yaoundé",
        "/chemin/inexistant/avatar.png", "public");
    check(!updBadAvatar.value("ok").toBool() &&
              QFileInfo::exists(storedAvatarFile) &&
              accounts.getProfile(aliceId).value("bio").toString() == "Nouvelle bio",
          "Un avatar invalide est rejeté sans écraser le profil ni supprimer l'ancien fichier.");

    // Une tentative invalide (nom vide) en repassant le fichier déjà stocké ne doit PAS le supprimer.
    const QVariantMap updEmptyName = accounts.updateProfile(
        "   ", "Bio", "Yaoundé", storedAvatarUrl, "public");
    check(!updEmptyName.value("ok").toBool() && QFileInfo::exists(storedAvatarFile),
          "Un nom vide est rejeté et laisse le fichier avatar existant intact.");

    // --------------------------------------------------------
    // 5. Restauration de session + synchro MessagingBridge / PublicationsBridge
    // --------------------------------------------------------
    {
        AccountBridge freshAccounts;
        MessagingBridge messaging;
        PublicationsBridge publications;

        QObject::connect(&freshAccounts, &AccountBridge::currentUserChanged,
                         &messaging, &MessagingBridge::setCurrentUserId);
        QObject::connect(&freshAccounts, &AccountBridge::currentUserChanged,
                         &publications, &PublicationsBridge::setCurrentUserId);

        messaging.setCurrentUserId(freshAccounts.currentUserId());
        publications.setCurrentUserId(freshAccounts.currentUserId());

        check(freshAccounts.currentUserId() == 0 &&
                  messaging.currentUserId() == 0 &&
                  publications.currentUserId() == 0,
              "Avant restoreSession(), les trois bridges sont déconnectés.");

        check(freshAccounts.restoreSession(),
              "restoreSession() restaure la session valide d'Alice.");
        check(freshAccounts.currentUserId() == aliceId &&
                  messaging.currentUserId() == aliceId &&
                  publications.currentUserId() == aliceId,
              "Après restoreSession(), les trois bridges partagent le même currentUserId.");
    }

    // --------------------------------------------------------
    // 6. Changement de mot de passe
    // --------------------------------------------------------
    check(!accounts.changePassword("faux", "newpass123").value("ok").toBool(),
          "changePassword() refuse un ancien mot de passe incorrect.");
    check(!accounts.changePassword("secret123", "123").value("ok").toBool(),
          "changePassword() refuse un nouveau mot de passe trop court.");
    check(accounts.changePassword("secret123", "newpass123").value("ok").toBool(),
          "changePassword() réussit avec des identifiants valides.");
    accounts.logout();
    check(!accounts.login("690000001", "secret123").value("ok").toBool(),
          "L'ancien mot de passe est refusé après changement.");
    check(accounts.login("690000001", "newpass123").value("ok").toBool(),
          "Le nouveau mot de passe permet de se reconnecter par téléphone.");

    // --------------------------------------------------------
    // 7. Désactivation de compte et purge de session invalide
    // --------------------------------------------------------
    const QVariantMap deactivated = accounts.deactivateAccount();
    check(deactivated.value("ok").toBool() && accounts.currentUserId() == 0,
          "deactivateAccount() désactive le compte et ferme la session.");
    check(!accounts.login("alice@test.local", "newpass123").value("ok").toBool(),
          "Un compte désactivé ne peut plus se connecter.");
    check(accounts.getProfile(aliceId).isEmpty(),
          "getProfile() retourne vide pour un compte désactivé.");
    check(QFileInfo::exists(storedAvatarFile),
          "deactivateAccount() ne supprime pas le fichier avatar existant.");

    // Simuler une session persistée pointant vers un compte désactivé ou inexistant.
    {
        QSettings settings;
        settings.setValue("session/currentUserId", aliceId);
    }
    {
        AccountBridge freshAccounts;
        check(!freshAccounts.restoreSession() && freshAccounts.currentUserId() == 0,
              "restoreSession() rejette un compte désactivé.");
        QSettings settings;
        check(!settings.contains("session/currentUserId"),
              "restoreSession() purge la session invalide.");
    }
    {
        QSettings settings;
        settings.setValue("session/currentUserId", 999999);
    }
    {
        AccountBridge freshAccounts;
        check(!freshAccounts.restoreSession() && freshAccounts.currentUserId() == 0,
              "restoreSession() rejette un utilisateur inexistant.");
        QSettings settings;
        check(!settings.contains("session/currentUserId"),
              "restoreSession() purge un ID utilisateur inexistant.");
    }

    qInfo() << "\n========== RESULTAT ==========";
    if (failures == 0) {
        qInfo() << "TOUS LES TESTS COMPTES & PROFILS ONT REUSSI.";
        return 0;
    }

    qCritical() << failures << "TEST(S) EN ECHEC.";
    return 1;
}
