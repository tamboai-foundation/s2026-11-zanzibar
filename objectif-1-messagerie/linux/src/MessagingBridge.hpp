#ifndef MESSAGINGBRIDGE_HPP
#define MESSAGINGBRIDGE_HPP

#include <QDateTime>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QVariantList>
#include <QVariantMap>

class MessagingBridge : public QObject {
    Q_OBJECT
public:
    explicit MessagingBridge(QObject *parent = nullptr) : QObject(parent) {
        initDb();
    }

    Q_INVOKABLE QVariantList loadConversations() {
        QVariantList list;
        QSqlQuery q("SELECT id, title, unread, pinned, muted, archived FROM conversations ORDER BY id ASC");
        while (q.next()) {
            QVariantMap m;
            m["id"] = q.value(0).toInt();
            m["title"] = q.value(1).toString();
            m["unread"] = q.value(2).toInt();
            m["pinned"] = q.value(3).toInt() != 0;
            m["muted"] = q.value(4).toInt() != 0;
            m["archived"] = q.value(5).toInt() != 0;
            list.append(m);
        }
        return list;
    }

    Q_INVOKABLE QVariantList loadMessages() {
        QVariantList list;
        QSqlQuery q("SELECT id, conversation_id, author_id, text, time, edited, deleted, reply_to_id, reactions FROM messages ORDER BY time ASC, id ASC");
        while (q.next()) {
            QVariantMap m;
            m["id"] = q.value(0).toInt();
            m["conversationId"] = q.value(1).toInt();
            m["authorId"] = q.value(2).toInt();
            m["text"] = q.value(3).toString();
            m["time"] = q.value(4).toDouble();
            m["edited"] = q.value(5).toInt() != 0;
            m["deleted"] = q.value(6).toInt() != 0;
            m["replyToId"] = q.value(7).toInt();
            QJsonDocument doc = QJsonDocument::fromJson(q.value(8).toString().toUtf8());
            m["reactions"] = doc.isObject() ? doc.object().toVariantMap() : QVariantMap{};
            list.append(m);
        }
        return list;
    }

    Q_INVOKABLE int createConversation(const QString &title) {
        QString clean = title.trimmed();
        QSqlQuery check;
        check.prepare("SELECT id FROM conversations WHERE LOWER(title) = LOWER(:t) LIMIT 1");
        check.bindValue(":t", clean);
        if (check.exec() && check.next()) {
            return check.value(0).toInt();
        }
        QSqlQuery ins;
        ins.prepare("INSERT INTO conversations (title, unread, pinned, muted, archived) VALUES (:t, 0, 0, 0, 0)");
        ins.bindValue(":t", clean);
        ins.exec();
        return ins.lastInsertId().toInt();
    }

    Q_INVOKABLE void addMessage(int conversationId, int authorId, const QString &text, int replyToId) {
        QSqlQuery ins;
        ins.prepare("INSERT INTO messages (conversation_id, author_id, text, time, edited, deleted, reply_to_id, reactions) "
                    "VALUES (:cid, :aid, :txt, :tm, 0, 0, :rep, '{}')");
        ins.bindValue(":cid", conversationId);
        ins.bindValue(":aid", authorId);
        ins.bindValue(":txt", text);
        ins.bindValue(":tm", static_cast<double>(QDateTime::currentMSecsSinceEpoch()));
        ins.bindValue(":rep", replyToId);
        ins.exec();
    }

    Q_INVOKABLE void editMessage(int id, const QString &text) {
        QSqlQuery upd;
        upd.prepare("UPDATE messages SET text = :txt, edited = 1 WHERE id = :id");
        upd.bindValue(":txt", text);
        upd.bindValue(":id", id);
        upd.exec();
    }

    Q_INVOKABLE void removeMessage(int id) {
        QSqlQuery upd;
        upd.prepare("UPDATE messages SET text = '', deleted = 1 WHERE id = :id");
        upd.bindValue(":id", id);
        upd.exec();
    }

    Q_INVOKABLE void reactMessage(int id, const QString &emoji) {
        QSqlQuery sel;
        sel.prepare("SELECT reactions FROM messages WHERE id = :id");
        sel.bindValue(":id", id);
        QVariantMap rx;
        if (sel.exec() && sel.next()) {
            QJsonDocument doc = QJsonDocument::fromJson(sel.value(0).toString().toUtf8());
            if (doc.isObject()) rx = doc.object().toVariantMap();
        }
        rx[emoji] = rx.value(emoji, 0).toInt() + 1;
        QString jsonStr = QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(rx)).toJson(QJsonDocument::Compact));

        QSqlQuery upd;
        upd.prepare("UPDATE messages SET reactions = :rx WHERE id = :id");
        upd.bindValue(":rx", jsonStr);
        upd.bindValue(":id", id);
        upd.exec();
    }

    Q_INVOKABLE void markRead(int id) {
        QSqlQuery upd;
        upd.prepare("UPDATE conversations SET unread = 0 WHERE id = :id");
        upd.bindValue(":id", id);
        upd.exec();
    }

    Q_INVOKABLE void incrementUnread(int id) {
        QSqlQuery upd;
        upd.prepare("UPDATE conversations SET unread = unread + 1 WHERE id = :id");
        upd.bindValue(":id", id);
        upd.exec();
    }

    Q_INVOKABLE void setConvFlag(int id, const QString &column, bool value) {
        if (column != "pinned" && column != "muted" && column != "archived") return;
        QSqlQuery upd;
        upd.prepare(QString("UPDATE conversations SET %1 = :v WHERE id = :id").arg(column));
        upd.bindValue(":v", value ? 1 : 0);
        upd.bindValue(":id", id);
        upd.exec();
    }

private:
    void initDb() {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/db";
        QDir().mkpath(dir);

        QSqlDatabase db = QSqlDatabase::contains("ngoma_msg")
                              ? QSqlDatabase::database("ngoma_msg")
                              : QSqlDatabase::addDatabase("QSQLITE");
        db.setDatabaseName(dir + "/ngoma_messaging.db");
        if (!db.open()) return;

        QSqlQuery q;
        q.exec("PRAGMA foreign_keys = ON;");
        q.exec("CREATE TABLE IF NOT EXISTS conversations ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT, "
               "title TEXT NOT NULL, "
               "unread INTEGER DEFAULT 0, "
               "pinned INTEGER DEFAULT 0, "
               "muted INTEGER DEFAULT 0, "
               "archived INTEGER DEFAULT 0)");

        q.exec("CREATE TABLE IF NOT EXISTS messages ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT, "
               "conversation_id INTEGER NOT NULL, "
               "author_id INTEGER NOT NULL, "
               "text TEXT NOT NULL, "
               "time REAL NOT NULL, "
               "edited INTEGER DEFAULT 0, "
               "deleted INTEGER DEFAULT 0, "
               "reply_to_id INTEGER DEFAULT 0, "
               "reactions TEXT DEFAULT '{}', "
               "FOREIGN KEY(conversation_id) REFERENCES conversations(id) ON DELETE CASCADE)");

        QSqlQuery cnt("SELECT COUNT(*) FROM conversations");
        if (cnt.next() && cnt.value(0).toInt() == 0) {
            const double now = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
            q.exec("INSERT INTO conversations (title, unread, pinned, muted, archived) VALUES ('Awa Traoré', 2, 1, 0, 0)");
            q.exec("INSERT INTO conversations (title, unread, pinned, muted, archived) VALUES ('Équipe NGoma', 0, 0, 0, 0)");
            q.exec("INSERT INTO conversations (title, unread, pinned, muted, archived) VALUES ('Kofi Mensah', 1, 0, 0, 0)");
            q.exec("INSERT INTO conversations (title, unread, pinned, muted, archived) VALUES ('Fatou Diop', 0, 0, 1, 0)");

            QSqlQuery ins;
            ins.prepare("INSERT INTO messages (conversation_id, author_id, text, time, edited, deleted, reply_to_id, reactions) "
                        "VALUES (:cid, :aid, :txt, :tm, 0, 0, 0, '{}')");
            auto seed = [&](int cid, int aid, const QString &txt, double offset) {
                ins.bindValue(":cid", cid);
                ins.bindValue(":aid", aid);
                ins.bindValue(":txt", txt);
                ins.bindValue(":tm", now - offset);
                ins.exec();
            };
            seed(1, 2, "Salut ! Tu as vu le nouveau projet ?", 3600000);
            seed(1, 2, "On commence demain matin.", 3500000);
            seed(2, 3, "Bienvenue dans l'équipe NGoma.", 86400000);
            seed(2, 1, "Merci, content d'être là !", 86400000);
            seed(3, 4, "Tu peux m'envoyer le rapport ?", 7200000);
            seed(4, 5, "Bonne journée à tous.", 172800000);
        }
    }
};

#endif // MESSAGINGBRIDGE_HPP
