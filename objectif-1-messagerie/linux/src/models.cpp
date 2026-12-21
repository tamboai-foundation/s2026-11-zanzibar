#include "models.h"
#include "publications/publications_models.hpp"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QDebug>
#include <QSemaphore>

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QStringList>

// ============================================================
// TMODELER MANAGERS
// ============================================================

TM_MANAGER(Note)
TM_MANAGER(User)
TM_MANAGER(Profile)
TM_MANAGER(Conversation)
TM_MANAGER(ConversationMember)
TM_MANAGER(Message)


// ============================================================
// INITIALISATION DES INDEX D'INTERACTIONS
// ============================================================

namespace {

bool createInteractionIndexes(
    const QString &dbPath,
    QString *errorMessage
)
{
    const QString connectionName =
        QStringLiteral("ngoma-index-bootstrap");

    bool success = true;

    {
        // Connexion à la même base SQLite que TModeler.
        QSqlDatabase database =
            QSqlDatabase::addDatabase("QSQLITE", connectionName);

        database.setDatabaseName(dbPath);

        if (!database.open()) {
            success = false;
            *errorMessage = database.lastError().text();
        }
        else {
            const QStringList statements = {

                // Un utilisateur ne peut liker une publication
                // qu'une seule fois.
                R"(
                    CREATE UNIQUE INDEX IF NOT EXISTS
                    ux_postlike_post_user
                    ON ngoma_models_PostLike(post, user)
                )",

                // Un utilisateur ne peut liker un commentaire
                // qu'une seule fois.
                R"(
                    CREATE UNIQUE INDEX IF NOT EXISTS
                    ux_commentlike_comment_user
                    ON ngoma_models_CommentLike(comment, user)
                )",

                // Un utilisateur ne peut avoir qu'une réaction
                // par message.
                R"(
                    CREATE UNIQUE INDEX IF NOT EXISTS
                    ux_reaction_message_author
                    ON ngoma_models_Reaction(message, author)
                )"
            };

            for (const QString &sql : statements) {

                QSqlQuery query(database);

                if (!query.exec(sql)) {
                    success = false;
                    *errorMessage = query.lastError().text();

                    qCritical().noquote()
                        << "[NGoma] Erreur création index :"
                        << *errorMessage;

                    break;
                }
            }

            database.close();
        }
    }

    // Les objets QSqlDatabase et QSqlQuery sont détruits
    // avant la suppression de la connexion nommée.
    QSqlDatabase::removeDatabase(connectionName);

    return success;
}

} // namespace


// ============================================================
// INITIALISATION PRINCIPALE TMODELER
// ============================================================

void initTModeler(const QString &databasePath)
{
    // --------------------------------------------------------
    // 1. Déterminer le chemin de la base.
    // Sans argument : base normale de NGoma.
    // Avec argument : base temporaire réservée aux tests.

    QString dbPath = databasePath.trimmed();

    if (dbPath.isEmpty()) {
        const QString dir =
            QStandardPaths::writableLocation(
                QStandardPaths::AppDataLocation
            ) + "/db";

        if (!QDir().mkpath(dir)) {
            qFatal("Impossible de créer le dossier de la base NGoma.");
        }

        dbPath = QDir(dir).filePath(
            QString("ngoma-%1.db").arg(NGOMA_DB_VERSION)
        );
    } else {
        const QFileInfo databaseFile(dbPath);

        if (!QDir().mkpath(databaseFile.absolutePath())) {
            qFatal("Impossible de créer le dossier de la base de test.");
        }

        dbPath = databaseFile.absoluteFilePath();
    }

    qInfo().noquote()
        << "[NGoma] Base TModeler :"
        << dbPath;

    // 3. Synchroniser l'initialisation du schéma
    // --------------------------------------------------------

    QSemaphore schemaReady;

    TModeler::start()

        .dbReady([&schemaReady]() {

            // Module 1 : Utilisateurs et profils
            (void)User::tms.fieldsKeys();
            (void)Profile::tms.fieldsKeys();

            // Module 2 : Conversations et messages
            (void)Conversation::tms.fieldsKeys();
            (void)ConversationMember::tms.fieldsKeys();
            (void)Message::tms.fieldsKeys();

            // Module 3 : Publications et interactions
            (void)Post::tms.fieldsKeys();
            (void)Comment::tms.fieldsKeys();
            (void)PostLike::tms.fieldsKeys();
            (void)CommentLike::tms.fieldsKeys();
            (void)Reaction::tms.fieldsKeys();

            // Signaler que toutes les tables sont prêtes.
            schemaReady.release();
        })

        .init(
            Tdb::Builder()
                .type(Tdb::Type::SQLITE)
                .dbName(dbPath.toStdString())
                .accept("ngoma.models")
                .get()
        );

    // Attendre la fin du callback dbReady.
    if (!schemaReady.tryAcquire(1, 30000)) {
        qFatal(
            "TModeler n'a pas terminé l'initialisation du schéma."
        );
    }

    qInfo() << "[NGoma] Schéma TModeler prêt.";


    // --------------------------------------------------------
    // 4. Créer les index uniques des interactions
    // --------------------------------------------------------

    QString indexError;

    if (!createInteractionIndexes(dbPath, &indexError)) {

        qFatal(
            "[NGoma] Impossible de créer les index d'interactions : %s",
            qPrintable(indexError)
        );
    }

    qInfo()
        << "[NGoma] Index uniques des interactions activés.";
}
