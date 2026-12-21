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
    QString &error
);

}
