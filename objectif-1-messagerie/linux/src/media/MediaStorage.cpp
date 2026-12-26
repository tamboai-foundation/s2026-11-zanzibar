#include "MediaStorage.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QMimeType>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>

namespace Ngoma::MediaStorage {

namespace {

// Limite de taille pour une pièce jointe (50 Mo) afin d'éviter les copies excessives.
constexpr qint64 MAX_ATTACHMENT_BYTES = 50LL * 1024 * 1024;

QString sanitizeFileName(const QString &name)
{
    QString clean = name;
    clean.replace(QRegularExpression(QStringLiteral("[\\r\\n\\t/\\\\:*?\"<>|]")),
                  QStringLiteral("_"));
    clean.remove(QRegularExpression(QStringLiteral("[\\x00-\\x1F\\x7F]")));
    while (clean.startsWith(QChar('.')))
        clean.remove(0, 1);
    if (clean.size() > 120)
        clean = clean.left(120);
    return clean.isEmpty() ? QStringLiteral("piece-jointe") : clean;
}

QString sanitizeExtension(const QString &extension)
{
    QString clean = extension.toLower();
    clean.remove(QRegularExpression(QStringLiteral("[^a-z0-9]")));
    if (clean.isEmpty() || clean.size() > 10)
        return {};
    return clean;
}

bool alreadyInDirectory(const QString &source,
                        int ownerId,
                        const QString &category)
{
    if (ownerId <= 0 || source.trimmed().isEmpty())
        return false;

    const QUrl sourceUrl(source.trimmed());
    QString sourcePath;
    if (sourceUrl.isLocalFile())
        sourcePath = sourceUrl.toLocalFile();
    else if (sourceUrl.scheme().isEmpty())
        sourcePath = source.trimmed();
    else
        return false;

    const QString appData =
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString directory =
        QDir(appData).filePath(
            QString("media/%1/%2").arg(category).arg(ownerId));
    const QString canonicalDirectory = QDir(directory).canonicalPath();
    const QString canonicalSource = QFileInfo(sourcePath).canonicalFilePath();

    return !canonicalDirectory.isEmpty() &&
           !canonicalSource.isEmpty() &&
           canonicalSource.startsWith(canonicalDirectory + QDir::separator());
}

bool storeFileImpl(
    const QString &source,
    int ownerId,
    bool imageOnly,
    bool allowDocuments,
    const QString &category,
    StoredMedia &result,
    QString &error,
    bool *copiedNewFile)
{
    if (copiedNewFile)
        *copiedNewFile = false;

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
        if (!allowDocuments) {
            error = QStringLiteral("Format de média non autorisé.");
            return false;
        }
    }

    const QString mediaType =
        isImage ? QStringLiteral("IMAGE")
                : (isVideo ? QStringLiteral("VIDEO")
                           : QStringLiteral("DOCUMENT"));

    if (allowDocuments && sourceInfo.size() > MAX_ATTACHMENT_BYTES) {
        error = QStringLiteral("Le fichier dépasse la limite de 50 Mo.");
        return false;
    }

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

    // Évite de recopier un fichier déjà stocké dans le bon dossier :
    // aucun fichier nouveau n'est créé, ne jamais le compenser.
    if (alreadyInDirectory(source, ownerId, category)) {
        const QString canonicalSource = sourceInfo.canonicalFilePath();

        result.storageUrl =
            QUrl::fromLocalFile(canonicalSource).toString();
        result.fileName = allowDocuments
                              ? sanitizeFileName(sourceInfo.fileName())
                              : sourceInfo.fileName();
        result.mimeType = mimeName;
        result.mediaType = mediaType;
        result.sizeBytes = sourceInfo.size();

        return true;
    }

    const QString extension = allowDocuments
                                  ? sanitizeExtension(sourceInfo.suffix())
                                  : sourceInfo.suffix().toLower();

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

    if (copiedNewFile)
        *copiedNewFile = true;

    const QFileInfo destinationInfo(destination);

    result.storageUrl =
        QUrl::fromLocalFile(destinationInfo.absoluteFilePath()).toString();

    result.fileName = allowDocuments
                          ? sanitizeFileName(sourceInfo.fileName())
                          : sourceInfo.fileName();
    result.mimeType = mimeName;
    result.mediaType = mediaType;
    result.sizeBytes = destinationInfo.size();

    return true;
}

} // namespace

bool storeFile(
    const QString &source,
    int ownerId,
    bool imageOnly,
    StoredMedia &result,
    QString &error,
    bool *copiedNewFile)
{
    return storeFileImpl(source, ownerId, imageOnly, false,
                         imageOnly ? QStringLiteral("avatars")
                                   : QStringLiteral("posts"),
                         result, error, copiedNewFile);
}

bool storeAttachment(
    const QString &source,
    int ownerId,
    StoredMedia &result,
    QString &error,
    bool *copiedNewFile)
{
    return storeFileImpl(source, ownerId, false, true,
                         QStringLiteral("conversations"),
                         result, error, copiedNewFile);
}

bool isAlreadyInStorage(const QString &source,
                        int ownerId,
                        const QString &category)
{
    return alreadyInDirectory(source, ownerId, category);
}

QString localPathOf(const QString &storageUrl)
{
    const QUrl url(storageUrl);
    if (url.isLocalFile())
        return url.toLocalFile();
    if (url.scheme().isEmpty() && !storageUrl.trimmed().isEmpty())
        return storageUrl.trimmed();
    return {};
}

}