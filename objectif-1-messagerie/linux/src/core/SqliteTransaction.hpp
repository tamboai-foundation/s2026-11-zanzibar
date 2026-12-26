#pragma once

#include "modeler/TModeler.h"

#include <QString>

namespace ngoma {

// Gardien RAII de transaction SQLite sur la connexion TModeler "" (celle
// utilisée par les modèles NGoma). BEGIN au constructeur, ROLLBACK automatique
// au destructeur si commit() n'a pas réussi. Aucune écriture ne doit être
// considérée comme valide tant que commit() n'a pas renvoyé true.
class SqliteTransaction
{
public:
    explicit SqliteTransaction(QString *errorMessage)
        : m_errorMessage(errorMessage)
    {
        auto &db = ai::tambo::tmodeler::TModeler::getInstance().geTdb("");
        if (!db.executeSQL("BEGIN")) {
            setErrorMessage(QStringLiteral("Impossible de démarrer la transaction SQLite."));
            return;
        }
        m_active = true;
    }

    ~SqliteTransaction()
    {
        rollback();
    }

    SqliteTransaction(const SqliteTransaction &) = delete;
    SqliteTransaction &operator=(const SqliteTransaction &) = delete;

    bool isActive() const { return m_active; }

    bool commit()
    {
        if (!m_active)
            return false;

        auto &db = ai::tambo::tmodeler::TModeler::getInstance().geTdb("");
        if (!db.executeSQL("COMMIT")) {
            setErrorMessage(QStringLiteral("Impossible de valider la transaction SQLite."));
            rollback();
            return false;
        }
        m_active = false;
        return true;
    }

    void rollback()
    {
        if (!m_active)
            return;

        m_active = false;
        auto &db = ai::tambo::tmodeler::TModeler::getInstance().geTdb("");
        if (!db.executeSQL("ROLLBACK"))
            setErrorMessage(QStringLiteral("Impossible d'annuler la transaction SQLite."));
    }

private:
    void setErrorMessage(const QString &message)
    {
        if (m_errorMessage && m_errorMessage->isEmpty())
            *m_errorMessage = message;
    }

    QString *m_errorMessage = nullptr;
    bool m_active = false;
};

} // namespace ngoma
