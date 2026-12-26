#include <QCoreApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QDebug>

#include "MessagingBridge.hpp"
#include "publications/PublicationsBridge.hpp"
#include "accounts/AccountBridge.hpp"   // AJOUT
#include "models.h"

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);

    // Métadonnées de l'application : utilisées notamment par
    // QStandardPaths::AppDataLocation pour localiser la base SQLite.
    app.setOrganizationName(QStringLiteral("TAMBOai"));
    app.setApplicationName(QStringLiteral("NGoma"));

    app.setWindowIcon(QIcon(QStringLiteral(":/ngoma.png")));
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    // Initialise TModeler et la base ngoma-7.db avant de créer les bridges.
    initTModeler();

    // Type utilisé par AppBridge.qml pour la messagerie historique.


    // Bridge C++ de gestion des publications et interactions.
    // Il est exposé comme propriété de contexte pour être accessible en QML
    // sous le nom PublicationsBridge.
    PublicationsBridge publicationsBridge;

    // AJOUT : pont des comptes. Il est créé après initTModeler() car il lit et
    // écrit les modèles User et Profile.
    AccountBridge accountBridge;
    MessagingBridge messagingBridge;

    QObject::connect(&accountBridge,
                     &AccountBridge::currentUserChanged,
                     &messagingBridge,
                     &MessagingBridge::setCurrentUserId);

    messagingBridge.setCurrentUserId(accountBridge.currentUserId());

    // AJOUT : à la connexion ou à la déconnexion, le module Publications est
    // prévenu. C'est ce qui définit "l'utilisateur courant" des publications.
    QObject::connect(&accountBridge, &AccountBridge::currentUserChanged,
                     &publicationsBridge, &PublicationsBridge::setCurrentUserId);

    publicationsBridge.setCurrentUserId(accountBridge.currentUserId());

    // AJOUT : exposé à QML sous le nom "Accounts" (import models 1.0).
    qmlRegisterSingletonInstance("models", 1, 0, "Accounts", &accountBridge);

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(
        QStringLiteral("PublicationsBridge"),
        &publicationsBridge);

    engine.rootContext()->setContextProperty(
        QStringLiteral("MessagingBridge"),
        &messagingBridge);

    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &app,
        []() {
            qCritical() << "Échec du chargement de l'interface QML NGoma.";
            QCoreApplication::exit(-1);
        },
        Qt::QueuedConnection);

    engine.loadFromModule(
        "ai.tambo.foundation.ngoma",
        "Main");

    // Évite de lancer la boucle événementielle si le composant QML principal
    // n'a pas pu être créé.
    if (engine.rootObjects().isEmpty()) {
        qCritical() << "Aucune fenêtre QML n'a été créée.";
        return -1;
    }
    return app.exec();
}
