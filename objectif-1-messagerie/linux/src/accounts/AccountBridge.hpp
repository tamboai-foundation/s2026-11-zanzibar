#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

// AccountBridge : pont entre les écrans QML (connexion, profil, recherche)
// et les modèles TModeler User et Profile.
// Même principe que PublicationsBridge : les règles (mot de passe haché,
// unicité, droits sur son propre profil) sont appliquées ici, pas dans l'écran.
class AccountBridge : public QObject
{
    Q_OBJECT

    Q_PROPERTY(int currentUserId READ currentUserId NOTIFY currentUserChanged)

public:
    explicit AccountBridge(QObject *parent = nullptr);

    int currentUserId() const;

    // Les fonctions qui peuvent échouer renvoient { ok, error } (et { userId }).
    Q_INVOKABLE QVariantMap registerUser(const QString &name, const QString &email,
                                         const QString &phone, const QString &password);
    Q_INVOKABLE QVariantMap login(const QString &identifier, const QString &password);
    Q_INVOKABLE bool restoreSession();
    Q_INVOKABLE void logout();

    Q_INVOKABLE QVariantMap getProfile(int userId);
    Q_INVOKABLE QVariantMap updateProfile(const QString &displayName, const QString &bio,
                                          const QString &location, const QString &avatar,
                                          const QString &visibility);
    Q_INVOKABLE QVariantList searchUsers(const QString &text);

    Q_INVOKABLE QVariantMap changePassword(const QString &oldPassword,
                                           const QString &newPassword);
    Q_INVOKABLE QVariantMap deactivateAccount();

signals:
    // Émis à la connexion (id > 0) et à la déconnexion (id = 0).
    // Relié à PublicationsBridge::setCurrentUserId dans main.cpp.
    void currentUserChanged(int userId);
    void profileUpdated(int userId);

private:
    int m_currentUserId = 0;  // 0 = personne n'est connecté

    void setCurrentUser(int userId);
};