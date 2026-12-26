#pragma once

#include <QString>

namespace Ngoma::MediaStorage {

struct StoredMedia {
    QString storageUrl;
    QString fileName;
    QString mimeType;
    QString mediaType;
    qint64 sizeBytes = 0;
};

bool storeFile(
    const QString &source,
    int ownerId,
    bool imageOnly,
    StoredMedia &result,
    QString &error,
    bool *copiedNewFile = nullptr
);

// Pièces jointes de conversation : images, vidéos et documents, stockées
// dans media/conversations/<ownerId> sans modifier le schéma SQLite.
bool storeAttachment(
    const QString &source,
    int ownerId,
    StoredMedia &result,
    QString &error,
    bool *copiedNewFile = nullptr
);

// Vrai si le fichier source se trouve déjà dans le dossier de stockage
// correspondant (aucune copie ne sera créée, fichier potentiellement partagé).
bool isAlreadyInStorage(
    const QString &source,
    int ownerId,
    const QString &category
);

// Chemin local d'une URL file:// renvoyée par storeAttachment (vide si invalide).
QString localPathOf(const QString &storageUrl);

}