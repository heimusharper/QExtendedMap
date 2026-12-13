#pragma once
#include "extendedmap.h"
#include "tilesources.h"
#include <QNetworkAccessManager>
#include <QPointer>
#include <QTimer>

class DemoProvider : public qem::WmtsTileSource {
    Q_OBJECT
    Q_PROPERTY(QStringList publicNames READ publicNames CONSTANT)
    Q_PROPERTY(QString credit READ credit NOTIFY messageChanged)
    Q_PROPERTY(QString status READ status NOTIFY messageChanged)
    Q_PROPERTY(QString copyright READ attribution NOTIFY messageChanged)
public:
    explicit DemoProvider(QNetworkAccessManager *transport = nullptr);
    Q_INVOKABLE void select(int choice, qem::ExtendedMap *map);
    QUrl tileUrl(int z, int x, int y) const override;
    QStringList publicNames() const;
    QString credit() const;
    QString status() const { return message; }
    QString attribution() const { return copyright; }
signals:
    void messageChanged();
private:
    void report(QString value);
    void createSession();
    void viewport(bool alternate = false);
    QNetworkAccessManager *network;
    QPointer<qem::ExtendedMap> view;
    QTimer debounce, renewal;
    QMetaObject::Connection moved;
    QString key, session, copyright, message;
    int mode = 0;
    quint64 generation = 0;
    quint64 metadata = 0;
};
