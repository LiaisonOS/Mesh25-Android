//
// Mesh25 — Android station, main.cpp
// Author : Sylvain Deguire (VA2OPS)
//
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include "TileProvider.h"

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    app.setOrganizationName("LiaisonOS");
    app.setApplicationName("Mesh25");

    QQmlApplicationEngine engine;
    // Slippy-map tiles: "image://osm/<z>/<x>/<y>" (cache-first, online fallback).
    engine.addImageProvider(QStringLiteral("osm"), new TileProvider());
    engine.loadFromModule("Mesh25App", "Main");
    if (engine.rootObjects().isEmpty())
        return -1;
    return app.exec();
}
