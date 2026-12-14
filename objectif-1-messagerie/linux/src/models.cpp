#include "models.h"
#include "publications/publications_models.hpp"

#include <QDir>
#include <QStandardPaths>
#include <QDebug>
#include <string>

TM_MANAGER(Note)
TM_MANAGER(User)
TM_MANAGER(Profile)
TM_MANAGER(Conversation)
TM_MANAGER(ConversationMember)
TM_MANAGER(Message)

void initTModeler()
{
    const QString dir =
        QStandardPaths::writableLocation(
            QStandardPaths::AppDataLocation
        ) + "/db";

    if (!QDir().mkpath(dir)) {
        qFatal("Impossible de créer le dossier de la base NGoma.");
    }

    TModeler::start()
        .dbReady([]() {
            // Module utilisateurs
            (void)User::tms.fieldsKeys();
            (void)Profile::tms.fieldsKeys();

            // Module conversations et messages
            (void)Conversation::tms.fieldsKeys();
            (void)ConversationMember::tms.fieldsKeys();
            (void)Message::tms.fieldsKeys();

            // Module publications et interactions
            (void)Post::tms.fieldsKeys();
            (void)Comment::tms.fieldsKeys();
            (void)PostLike::tms.fieldsKeys();
            (void)CommentLike::tms.fieldsKeys();
            (void)Reaction::tms.fieldsKeys();
        })
        .init(
            Tdb::Builder()
                .type(Tdb::Type::SQLITE)
                .dbDir(dir.toStdString())
                .dbName(
                    "ngoma-" +
                    std::to_string(NGOMA_DB_VERSION) +
                    ".db"
                )
                .accept("ngoma.models")
                .get()
        );
}
