//
// Author  : Sylvain Deguire (VA2OPS)
// Purpose : Slippy-map tile provider for the Android map. A QML Image with
//           source "image://osm/<z>/<x>/<y>" is served cache-first: if the PNG
//           is on disk it is returned at once; otherwise it is fetched from
//           OpenStreetMap, written to the cache, and returned. Offline (or on
//           failure) the tile is blank and the map shows what the cache holds.
//           Cached tiles never expire — the provider only ADDS (same rule as
//           the desktop map's shared cache), and uses the same OSM URL +
//           User-Agent so a Linux-built cache can pre-seed the phone.
//
#pragma once

#include <QQuickAsyncImageProvider>
#include <QNetworkAccessManager>
#include <QString>

// Owned by the QQmlEngine (addImageProvider), so it is NOT a QObject with a
// parent — the engine deletes it.
class TileProvider : public QQuickAsyncImageProvider
{
public:
    TileProvider();
    QQuickImageResponse *requestImageResponse(const QString &id,
                                              const QSize &requestedSize) override;
private:
    QNetworkAccessManager m_nam;   // lives on the GUI thread; GETs are async
    QString               m_cacheDir;
};
