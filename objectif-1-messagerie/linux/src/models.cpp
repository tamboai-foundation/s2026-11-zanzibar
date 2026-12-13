#include "models.h"
#include "publications/publications_models.hpp"

#include <QDir>
#include <QStandardPaths>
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

    QDir().mkpath(dir);

    TModeler::start()
        .dbReady([]() {
            (void)User::tms.fieldsKeys();
            (void)Profile::tms.fieldsKeys();

            (void)Conversation::tms.fieldsKeys();
            (void)ConversationMember::tms.fieldsKeys();
            (void)Message::tms.fieldsKeys();

            (void)Post::tms.fieldsKeys();
            (void)Comment::tms.fieldsKeys();
            (void)PostLike::tms.fieldsKeys();
            (void)CommentLike::tms.fieldsKeys();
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
