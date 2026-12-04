#include "models.h"

#include <QDir>
#include <QStandardPaths>
#include <string>

// ============================================================
// TModeler managers
// ============================================================

TM_MANAGER(User)
TM_MANAGER(Conversation)
TM_MANAGER(ConversationParticipant)
TM_MANAGER(Message)
TM_MANAGER(MessageReaction)
TM_MANAGER(Publication)
TM_MANAGER(PublicationLike)
TM_MANAGER(Comment)
TM_MANAGER(CommentLike)

// ============================================================
// TModeler initialization
// ============================================================

void initTModeler()
{
    const QString dir =
        QStandardPaths::writableLocation(
            QStandardPaths::AppDataLocation
        ) + "/db";

    QDir().mkpath(dir);

    TModeler::start()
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
