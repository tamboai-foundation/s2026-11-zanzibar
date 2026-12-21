#include "MediaStorage.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QMimeType>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>

namespace Ngoma::MediaStorage {

bool storeFile(
    const QString &source,
    int ownerId,
    bool imageOnly,
    StoredMedia &result,
    QString &error)
{
    if (ownerId <= 0 || source.trimmed().isEmpty()) {
        error = QStringLiteral("Fichier ou propriétaire invalide.");
        return false;
    }

    const QUrl sourceUrl(source.trimmed());

    QString sourcePath;

    if (sourceUrl.isLocalFile()) {
        sourcePath = sourceUrl.toLocalFile();
    } else if (sourceUrl.scheme().isEmpty()) {
        sourcePath = source.trimmed();
    } else {
        error = QStringLiteral("Seuls les fichiers locaux sont acceptés.");
        return false;
    }

    const QFileInfo sourceInfo(sourcePath);

    if (!sourceInfo.exists() ||
        !sourceInfo.isFile() ||
        !sourceInfo.isReadable()) {
        error = QStringLiteral("Fichier introuvable ou illisible.");
        return false;
    }

    QMimeDatabase mimeDatabase;
    const QMimeType mime =
        mimeDatabase.mimeTypeForFile(sourceInfo, QMimeDatabase::MatchContent);

    const QString mimeName = mime.name();

    const bool isImage = mimeName.startsWith("image/");
    const bool isVideo = mimeName.startsWith("video/");

    if (!isImage && (imageOnly || !isVideo)) {
        error = QStringLiteral("Format de média non autorisé.");
        return false;
    }

    const QString mediaType =
        isImage ? QStringLiteral("IMAGE") : QStringLiteral("VIDEO");

    const QString category =
        imageOnly ? QStringLiteral("avatars") : QStringLiteral("posts");

    const QString appData =
        QStandardPaths::writableLocation(
            QStandardPaths::AppDataLocation);

    const QString directory =
        QDir(appData).filePath(
            QString("media/%1/%2").arg(category).arg(ownerId));

    if (!QDir().mkpath(directory)) {
        error = QStringLiteral("Impossible de créer le stockage média.");
        return false;
    }

    // Évite de recopier un fichier déjà stocké dans le bon dossier.
    const QString canonicalDirectory = QDir(directory).canonicalPath();
    const QString canonicalSource = sourceInfo.canonicalFilePath();

    if (!canonicalDirectory.isEmpty() &&
        canonicalSource.startsWith(
            canonicalDirectory + QDir::separator())) {

        result.storageUrl =
            QUrl::fromLocalFile(canonicalSource).toString();
        result.fileName = sourceInfo.fileName();
        result.mimeType = mimeName;
        result.mediaType = mediaType;
        result.sizeBytes = sourceInfo.size();

        return true;
    }

    QString extension = sourceInfo.suffix().toLower();

    QString fileName =
        QUuid::createUuid().toString(QUuid::WithoutBraces);

    if (!extension.isEmpty()) {
        fileName += "." + extension;
    }

    const QString destination =
        QDir(directory).filePath(fileName);

    if (!QFile::copy(sourcePath, destination)) {
        error = QStringLiteral("Impossible de copier le fichier média.");
        return false;
    }

    const QFileInfo destinationInfo(destination);

    result.storageUrl =
        QUrl::fromLocalFile(destinationInfo.absoluteFilePath()).toString();

    result.fileName = sourceInfo.fileName();
    result.mimeType = mimeName;
    result.mediaType = mediaType;
    result.sizeBytes = destinationInfo.size();

    return true;
}

}

