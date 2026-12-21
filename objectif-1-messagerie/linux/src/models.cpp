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
TM_MANAGER(Media)
TM_MANAGER(Profile)
TM_MANAGER(Conversation)
TM_MANAGER(ConversationMember)
TM_MANAGER(Message)


// ============================================================
// INITIALISATION DES INDEX ET MIGRATIONS SQLITE
// ============================================================

namespace {

bool createInteractionIndexes(
    const QString &dbPath,
    QString *errorMessage)
{
    const QString connectionName =
        QStringLiteral("ngoma-index-bootstrap");

    bool success = true;

    {
        QSqlDatabase database =
            QSqlDatabase::addDatabase("QSQLITE", connectionName);

        database.setDatabaseName(dbPath);

        if (!database.open()) {
            success = false;
            *errorMessage = database.lastError().text();
        } else {
            const QStringList statements = {
                R"(
                    CREATE UNIQUE INDEX IF NOT EXISTS ux_profile_user
                    ON ngoma_models_Profile(user);
                  )",
                R"(
                    CREATE UNIQUE INDEX IF NOT EXISTS ux_conversation_member_user
                    ON ngoma_models_ConversationMember(conversation, user);
                  )",
                R"(
                    CREATE UNIQUE INDEX IF NOT EXISTS
                    ux_postlike_post_user
                    ON ngoma_models_PostLike(post, user)
                )",
                R"(
                    CREATE UNIQUE INDEX IF NOT EXISTS
                    ux_commentlike_comment_user
                    ON ngoma_models_CommentLike(comment, user)
                )",
                R"(
                    CREATE UNIQUE INDEX IF NOT EXISTS
                    ux_reaction_message_author
                    ON ngoma_models_Reaction(message, author)
                )",
                R"(
                    CREATE UNIQUE INDEX IF NOT EXISTS
                    ux_user_email_nonempty
                    ON ngoma_models_User(LOWER(TRIM(email)))
                    WHERE email IS NOT NULL AND TRIM(email) <> ''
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

    QSqlDatabase::removeDatabase(connectionName);
    return success;
}


bool ensureMediaColumn(
    QSqlDatabase &database,
    const QString &tableName,
    const QString &columnName,
    QString *errorMessage)
{
    QSqlQuery tableCheck(database);

    tableCheck.prepare(
        "SELECT 1 FROM sqlite_master "
        "WHERE type = 'table' AND name = :name"
    );
    tableCheck.bindValue(":name", tableName);

    if (!tableCheck.exec()) {
        *errorMessage = tableCheck.lastError().text();
        return false;
    }

    // Une nouvelle installation créera directement les colonnes
    // à partir des modèles TModeler.
    if (!tableCheck.next()) {
        return true;
    }

    QSqlQuery columns(database);

    if (!columns.exec(
            QString("PRAGMA table_info(\"%1\")").arg(tableName))) {
        *errorMessage = columns.lastError().text();
        return false;
    }

    while (columns.next()) {
        if (columns.value(1).toString() == columnName) {
            return true;
        }
    }

    const QString sql = QString(
        "ALTER TABLE \"%1\" ADD COLUMN \"%2\" INTEGER"
    ).arg(tableName, columnName);

    QSqlQuery alter(database);

    if (!alter.exec(sql)) {
        *errorMessage = alter.lastError().text();
        return false;
    }

    qInfo().noquote()
        << "[NGoma] Colonne ajoutée :"
        << tableName + "." + columnName;

    return true;
}



bool ensureColumn(
    QSqlDatabase &database,
    const QString &tableName,
    const QString &columnName,
    const QString &sqlType,
    QString *errorMessage)
{
    QSqlQuery tableCheck(database);
    tableCheck.prepare(
        "SELECT 1 FROM sqlite_master "
        "WHERE type = 'table' AND name = :name"
    );
    tableCheck.bindValue(":name", tableName);

    if (!tableCheck.exec()) {
        *errorMessage = tableCheck.lastError().text();
        return false;
    }

    if (!tableCheck.next())
        return true;

    QSqlQuery columns(database);
    if (!columns.exec(QString("PRAGMA table_info(\"%1\")").arg(tableName))) {
        *errorMessage = columns.lastError().text();
        return false;
    }

    while (columns.next()) {
        if (columns.value(1).toString() == columnName)
            return true;
    }

    // sqlType provient uniquement des déclarations internes ci-dessous.
    const QString sql = QString(
        "ALTER TABLE \"%1\" ADD COLUMN \"%2\" %3"
    ).arg(tableName, columnName, sqlType);

    QSqlQuery alter(database);
    if (!alter.exec(sql)) {
        *errorMessage = alter.lastError().text();
        return false;
    }

    qInfo().noquote()
        << "[NGoma] Colonne ajoutée :"
        << tableName + "." + columnName;

    return true;
}

bool migrateConversationColumns(
    QSqlDatabase &database,
    QString *errorMessage)
{
    const struct Column {
        const char *table;
        const char *name;
        const char *type;
    } columns[] = {
        {"ngoma_models_Conversation", "type", "TEXT"},
        {"ngoma_models_Conversation", "description", "TEXT"},
        {"ngoma_models_Conversation", "createdBy", "INTEGER"},
        {"ngoma_models_Conversation", "inviteCode", "TEXT"},
        {"ngoma_models_Conversation", "isPublic", "INTEGER DEFAULT 0"},
        {"ngoma_models_Conversation", "onlyAdminsCanPost", "INTEGER DEFAULT 0"},
        {"ngoma_models_ConversationMember", "role", "TEXT DEFAULT 'member'"}
    };

    for (const auto &column : columns) {
        if (!ensureColumn(
                database,
                QString::fromLatin1(column.table),
                QString::fromLatin1(column.name),
                QString::fromLatin1(column.type),
                errorMessage)) {
            return false;
        }
    }

    return true;
}

bool migrateMediaRelationColumns(
    const QString &dbPath,
    QString *errorMessage)
{
    const QString connectionName =
        QStringLiteral("ngoma-media-migration");

    bool success = true;

    {
        QSqlDatabase database =
            QSqlDatabase::addDatabase("QSQLITE", connectionName);

        database.setDatabaseName(dbPath);

        if (!database.open()) {
            *errorMessage = database.lastError().text();
            success = false;
        } else {
            success = ensureMediaColumn(
                database,
                "ngoma_models_Profile",
                "avatarMedia",
                errorMessage
            );

            if (success) {
                success = ensureMediaColumn(
                    database,
                    "ngoma_models_Post",
                    "media",
                    errorMessage
                );
            }

            if (success) {
                success = migrateConversationColumns(
                    database,
                    errorMessage
                );
            }

            database.close();
        }
    }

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
    QString migrationError;

if (!migrateMediaRelationColumns(dbPath, &migrationError)) {
    qFatal(
        "[NGoma] Migration des relations Media impossible : %s",
        qPrintable(migrationError)
    );
}

qInfo() << "[NGoma] Migration des relations Media vérifiée.";
    QSemaphore schemaReady;

    TModeler::start()

        .dbReady([&schemaReady]() {

            // Module 1 : Utilisateurs et profils
            (void)User::tms.fieldsKeys();
            (void)Media::tms.fieldsKeys();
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
