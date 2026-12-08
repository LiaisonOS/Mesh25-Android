//
// Author : Sylvain Deguire (VA2OPS)
//
#include "TileProvider.h"

#include <QQuickImageResponse>
#include <QQuickTextureFactory>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QStandardPaths>
#include <QImage>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUrl>

static const char *kUserAgent = "Mesh25-LiaisonOS/1.2 (+https://liaisonos.com)";

// One tile request. Resolves immediately from the cache, else fetches once.
class TileResponse : public QQuickImageResponse
{
public:
    TileResponse(int z, int x, int y, QNetworkAccessManager *nam, const QString &cacheDir)
        : m_path(QString("%1/%2/%3/%4.png").arg(cacheDir).arg(z).arg(x).arg(y))
    {
        // Cache hit → done (deferred: the engine connects to finished() only
        // AFTER requestImageResponse returns, so emitting here directly is lost).
        if (QFile::exists(m_path) && m_img.load(m_path) && !m_img.isNull()) {
            done();
            return;
        }
        // Reject obviously out-of-range tiles (never hit the network for them).
        const int n = 1 << z;
        if (z < 0 || z > 19 || x < 0 || y < 0 || x >= n || y >= n) {
            done();
            return;
        }
        // Miss → fetch from OSM (cache-first, online fallback, save).
        const QString url = QString("https://tile.openstreetmap.org/%1/%2/%3.png")
                                .arg(z).arg(x).arg(y);
        QNetworkRequest req((QUrl(url)));
        req.setHeader(QNetworkRequest::UserAgentHeader, QString::fromLatin1(kUserAgent));
        req.setRawHeader("Accept", "image/png,image/*;q=0.9");
        req.setTransferTimeout(8000);
        m_reply = nam->get(req);
        QObject::connect(m_reply, &QNetworkReply::finished, m_reply,
                         [this]{ onReply(); });
    }

    QQuickTextureFactory *textureFactory() const override
    {
        return QQuickTextureFactory::textureFactoryForImage(m_img);
    }

private:
    void done()   // emit finished() on the event loop (safe before/after connect)
    {
        QMetaObject::invokeMethod(this, [this]{ emit finished(); }, Qt::QueuedConnection);
    }
    void onReply()
    {
        const QByteArray data = m_reply->readAll();
        const bool ok = (m_reply->error() == QNetworkReply::NoError) && !data.isEmpty();
        m_reply->deleteLater();
        m_reply = nullptr;
        if (ok && m_img.loadFromData(data) && !m_img.isNull()) {
            // Save for next time (cache only grows; tiles never expire).
            QDir().mkpath(QFileInfo(m_path).absolutePath());
            QFile f(m_path);
            if (f.open(QIODevice::WriteOnly)) { f.write(data); f.close(); }
        } else {
            m_img = QImage();    // blank → the map keeps what the cache holds
        }
        emit finished();         // already on the event loop (reply callback)
    }

    QString        m_path;
    QImage         m_img;
    QNetworkReply *m_reply = nullptr;
};

TileProvider::TileProvider()
    : QQuickAsyncImageProvider()
{
    m_cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
                 + "/tiles/osm";
    QDir().mkpath(m_cacheDir);
}

QQuickImageResponse *TileProvider::requestImageResponse(const QString &id, const QSize &)
{
    // id = "z/x/y"
    const QStringList p = id.split('/');
    const int z = p.value(0).toInt();
    const int x = p.value(1).toInt();
    const int y = p.value(2).toInt();
    return new TileResponse(z, x, y, &m_nam, m_cacheDir);
}
