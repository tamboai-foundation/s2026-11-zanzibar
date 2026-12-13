#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickStyle>

#include "viewmodels.hpp"
#include "MessagingBridge.hpp"

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);

    app.setOrganizationName("TAMBOai");
    app.setApplicationName("NGoma");

    app.setWindowIcon(QIcon(":/ngoma.png"));
    QQuickStyle::setStyle("Basic");

    // Initialisation de la base de données
    initTModeler();

    qmlRegisterType<NoteViewModel>("models", 1, 0, "NoteViewModel");
    qmlRegisterType<ConversationViewModel>("models", 1, 0, "ConversationViewModel");
    qmlRegisterType<MessageViewModel>("models", 1, 0, "MessageViewModel");
    qmlRegisterType<MessagingBridge>("models", 1, 0, "MessagingBridge");
    qmlRegisterType<UserViewModel>("models", 1, 0, "UserViewModel");
    qmlRegisterType<ProfileViewModel>("models", 1, 0, "ProfileViewModel");

    QQmlApplicationEngine engine;

    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &app,
        []() { QCoreApplication::exit(-1); },
        Qt::QueuedConnection);

    engine.loadFromModule("ai.tambo.foundation.ngoma", "Main");

    return app.exec();
}
